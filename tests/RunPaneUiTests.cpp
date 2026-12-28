/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <3rd_party/doctest/tracktion_doctest.hpp>
#include <wfg/client/ui/FootPanelComponent.h>
#include <wfg/client/ui/InspectorComponent.h>
#include <wfg/client/ui/KeyNames.h>
#include <wfg/client/ui/ListTabsComponent.h>
#include <wfg/client/ui/MenuHold.h>
#include <wfg/client/ui/EqPanelComponent.h>
#include <wfg/client/ui/ChannelsPanelComponent.h>
#include <wfg/client/ui/DynPanelComponent.h>
#include <wfg/client/ui/FxPanelComponent.h>
#include <wfg/client/ui/PicturePanelComponent.h>
#include <wfg/client/ui/TakePanelComponent.h>
#include <wfg/client/ui/PluginEditors.h>
#include <wfg/client/ui/SendMixerComponent.h>
#include <wfg/client/ui/FadeMixerComponent.h>
#include <wfg/client/ui/CurveLaneComponent.h>
#include <wfg/client/ui/OscMessagesComponent.h>
#include <wfg/client/ui/PatchCanvasComponent.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/process/PatchText.h>
#include <wfg/client/ui/RangeTableComponent.h>
#include <wfg/client/ui/WaveformEditorComponent.h>
#include <wfg/client/ui/WarpEditorPanel.h>
#include <wfg/client/ui/RunPaneComponent.h>
#include <wfg/client/ui/Shell.h>
#include <wfg/client/ui/ShowKeys.h>
#include <wfg/client/ui/SurfacePanelComponent.h>
#include <wfg/client/ui/CartPadsComponent.h>
#include <wfg/client/ui/TransportComponent.h>
#include <wfg/client/model/Problems.h>
#include <wfg/client/ui/NewCueBarComponent.h>
#include <wfg/client/ui/NewCueMenu.h>
#include <wfg/client/ui/Look.h>
#include <wfg/client/ui/NetworkMonitorWindow.h>
#include <wfg/client/ui/OscGridWindow.h>
#include <wfg/client/ui/ImportWindow.h>
#include <wfg/client/ui/FadeShapeDrawing.h>
#include <wfg/engine/cue/FadeShape.h>
#include <wfg/client/model/NewCue.h>
#include <wfg/client/model/NewCueMenus.h>

#include <wfg/client/model/Fader.h>
#include <wfg/client/model/Icons.h>
#include <wfg/client/model/Inspector.h>
#include <wfg/client/model/KeyTriggers.h>
#include <wfg/client/model/Readiness.h>
#include <wfg/client/model/Flags.h>
#include <wfg/client/model/RunModel.h>
#include <wfg/client/model/ShowModel.h>
#include <wfg/client/model/Surfaces.h>
#include <wfg/client/model/Timecode.h>
#include <wfg/client/model/TimeText.h>
#include <wfg/client/ui/CueListComponent.h>

#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/audio/Timbre.h>
#include <wfg/engine/video/Strip.h>
#include <wfg/engine/document/LevelLane.h>
#include <wfg/engine/command/Event.h>
#include <wfg/engine/osc/OscCodec.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/plugin/EditorHost.h>
#include <wfg/engine/tree/TreeSnapshot.h>
#include <wfg/engine/cue/Run.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/tree/ParameterTree.h>
#include <wfg/engine/document/ShowDocument.h>
#include <wfg/engine/Engine.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <functional>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <tuple>
#include <utility>
#include <type_traits>
#include <vector>

using namespace wfg::client;

namespace
{
    /*  EVERY BUTTON UNDER A COMPONENT, however deep. The table's rows live
        inside a viewport inside the panel, so a test that only looked at the
        direct children would find nothing and pass by accident. */
    void gatherButtons (juce::Component& from, std::vector<juce::Button*>& into)
    {
        for (auto* child : from.getChildren())
        {
            if (auto* button = dynamic_cast<juce::Button*> (child))
                into.push_back (button);

            gatherButtons (*child, into);
        }
    }

    std::vector<juce::Button*> buttonsUnder (juce::Component& from)
    {
        std::vector<juce::Button*> found;
        gatherButtons (from, found);
        return found;
    }

    juce::Button* buttonTipped (juce::Component& from, const juce::String& startsWith)
    {
        for (auto* button : buttonsUnder (from))
            if (auto* tips = dynamic_cast<juce::SettableTooltipClient*> (button))
                if (tips->getTooltip().startsWith (startsWith))
                    return button;

        return nullptr;
    }
}


TEST_CASE ("foot panel: it opens on one subject, draws a file, and a drag writes the range")
{
    /*  THE HOST AND ONE EDITOR, which is the author's shape for this panel
        (2026-09-21): it opens on a named subject rather than on a tab bar. A
        component test is where a construction fault shows as a stack rather
        than as a window that is not there. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::FootPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value)
    { written.emplace_back (address, value); };

    auto closed = false;
    actions.close = [&] { closed = true; };

    auto grown = 0;
    actions.resizeBy = [&] (int pixels) { grown += pixels; };

    ui::FootPanelComponent panel (model::Theme {}, actions);
    panel.setSize (900, 220);

    //  Shut to begin with, and nothing drawn.
    CHECK_FALSE (panel.subject().isOpen());

    panel.open ({ model::Subject::Kind::waveform, "CUE00001" });
    CHECK (panel.subject().isOpen());
    CHECK (panel.subject().objectId == "CUE00001");

    /*  A FILE WITH SOMETHING IN IT, built by hand: one loud frame a quarter of
        the way through a ten-second file, so the bar has a shape and the
        column picking has something to pick. */
    auto pyramid = std::make_shared<wfg::audio::TimbrePyramid>();
    pyramid->sampleRate = 48000;
    pyramid->samples = 48000ull * 10ull;

    for (const auto count : { 512, 256, 128, 64 })
    {
        std::vector<wfg::audio::timbre::Frame> level;

        for (auto at = 0; at < count; ++at)
        {
            wfg::audio::timbre::Frame frame;
            frame.peak = static_cast<std::uint8_t> (at == count / 4 ? 255 : 30);
            frame.saturation = 180;
            frame.lightness = 120;
            level.push_back (frame);
        }

        pyramid->levels.push_back (std::move (level));
    }

    auto table = std::make_shared<wfg::audio::MediaRecords>();
    wfg::audio::MediaRecord record;
    record.seconds = 10.0;
    record.contentHash = "hash";
    record.pyramid = pyramid;
    table->emplace ("bed.wav", record);

    model::FootReading reading;
    reading.subject = panel.subject();
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;
    reading.ranges = { { "RNG00001", "verse", 1.0, 4.0, 1, 0 },
                       { "RNG00002", "chorus", 4.0, 8.0, 2, 1 } };
    reading.running = true;
    reading.position = 2.5;

    //  Twice, because a second pass with the same reading is the ordinary case.
    panel.show (reading, table);
    panel.show (reading, table);

    /*  IT DRAWS. An editor that threw or read past an end would take the
        window down rather than fail a check, so this is a crash test as much
        as a drawing one. */
    juce::Image canvas (juce::Image::ARGB, 900, 220, true);
    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, true);
    }

    /*  The close button is the host's, and so are Copy and Paste of the part
        the panel shows (namespace draft §38) - the waveform's is its time and
        loops. Found by what they say, not by where they sit. */
    juce::Button* shut = nullptr;
    juce::Button* copy = nullptr;
    juce::Button* paste = nullptr;

    for (auto* child : panel.getChildren())
        if (auto* button = dynamic_cast<juce::Button*> (child))
        {
            if (button->getTooltip() == "Close the panel")
                shut = button;
            else if (button->getButtonText() == "Copy")
                copy = button;
            else if (button->getButtonText() == "Paste")
                paste = button;
        }

    REQUIRE (copy != nullptr);
    REQUIRE (paste != nullptr);
    CHECK (copy->isVisible());
    CHECK (paste->isVisible());
    CHECK_FALSE (paste->isEnabled());     // nothing copied yet

    REQUIRE (shut != nullptr);
    shut->onClick();
    CHECK (closed);

    /*  AND SHUTTING IT IS THE SHELL'S TO DO, not the panel's: the action was
        called, and the panel is still on its subject until somebody tells it
        otherwise. One place decides what the panel is showing. */
    CHECK (panel.subject().isOpen());

    panel.open ({});
    CHECK_FALSE (panel.subject().isOpen());
}


TEST_CASE ("cue list: how ready each cue is, a mark in a cell of its own beside the kind, and missing said in a word")
{
    /*  Namespace draft §48, AAM and AAS. A sound ready, a still missing, a memo
        with nothing to get ready. With WFG_SNAPSHOT_DIR set, cue-list-readiness.png. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto sound = document.createCue (list.id, 0, "media", "Thunder").id;
    const auto still = document.createCue (list.id, 1, "video", "Logo").id;
    REQUIRE (document.createCue (list.id, 2, "memo", "Note").ok);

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

    const model::Theme theme;
    ui::CueListComponent cues (theme, {});
    cues.setSize (900, 200);
    cues.show (show, {}, {});

    const auto paint = [&cues]
    {
        juce::Image canvas (juce::Image::ARGB, 900, 200, true, juce::SoftwareImageType());
        juce::Graphics g (canvas);
        cues.paintEntireComponent (g, false);
        return canvas;
    };

    const auto before = paint();

    cues.setReadiness ({ { sound, model::readinessMark ("armed", {}, "media") },
                         { still, model::readinessMark ("partial", "media-missing", "video") } });

    const auto after = paint();

    /*  WHERE THE CELL IS: the cue list's own carving - the three times and the
        kind from the right, the readiness cell just left of them. */
    const auto unit = juce::roundToInt (theme.type * 7.0);
    const auto kindLeft = 900 - unit / 2 - (3 * 6 + 8) * unit;
    const auto cellLeft = kindLeft - 2 * unit - 3 * unit;     // past the flag's cell (namespace draft 63)

    int changedInCell = 0, changedRightOfIt = 0, changedLeftOfIt = 0;

    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 900; ++x)
            if (before.getPixelAt (x, y) != after.getPixelAt (x, y))
            {
                if (x >= kindLeft)          ++changedRightOfIt;
                else if (x >= cellLeft)     ++changedInCell;
                else                        ++changedLeftOfIt;
            }

    CHECK (changedInCell > 0);
    CHECK (changedRightOfIt == 0);      // the kind and the times are as they were
    CHECK (changedLeftOfIt > 0);        // "missing", after the still's name

    //  And what each mark means, said in words.
    CHECK (model::readinessMark ("armed", {}, "media").meaning.rfind ("Ready", 0) == 0);
    CHECK (model::readinessMark ("partial", "media-missing", "video").text == "missing");
    CHECK (model::readinessMark ("idle", {}, "media").icon == model::Icon::none);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const juce::File file { juce::File (dir).getChildFile ("cue-list-readiness.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());
        CHECK (juce::PNGImageFormat().writeImageToStream (after, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("cue list: the pointer column - a wider gutter with its own ground, a heading glyph that says what it is, and a hint while the standby is clear (§97)")
{
    /*  Namespace draft §97: a friend of the author's did not find the standby
        pointer. The gutter is three units of a ground of its own and a unit of
        the row's before the number (the author, 2026-10-20: "the grey C
        isn't stuck to the grey background"), its heading is the standby's ▶
        with the words on a hover, the heading says "no standby" while nothing
        is parked, and a click on the grey parks while one past it picks. With WFG_SNAPSHOT_DIR set,
        cue-list-pointer.png (clear) and cue-list-pointer-parked.png. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto first = document.createCue (list.id, 0, "memo", "Doors").id;
    REQUIRE (document.createCue (list.id, 1, "memo", "Preshow").ok);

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
    CHECK_FALSE (show.isCart());

    int firstRow = -1;

    for (std::size_t at = 0; at < show.rows().size(); ++at)
        if (show.rows()[at].id == first && show.rows()[at].rowKind == model::RowKind::cue)
            firstRow = static_cast<int> (at);

    REQUIRE (firstRow >= 0);

    std::string parked, picked;
    ui::CueListComponent::Actions actions;
    actions.park = [&] (const std::string& id) { parked = id; };
    actions.pick = [&] (const std::string& id, bool, bool) { picked = id; };

    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 200);
    cues.show (show, {}, {});

    const auto paint = [&cues]
    {
        juce::Image canvas (juce::Image::ARGB, 900, 200, true, juce::SoftwareImageType());
        juce::Graphics g (canvas);
        cues.paintEntireComponent (g, false);
        return canvas;
    };

    const auto unit = juce::roundToInt (theme.type * 7.0);
    const auto pad = unit / 2;
    const auto rowHeight = juce::roundToInt (theme.row * theme.type);
    const auto headingHeight = juce::roundToInt (rowHeight * 0.7);
    const auto gutter = juce::Rectangle<int> (pad, 0, 3 * unit, 200);     // the grey; a unit of air follows
    const auto kindLeft = 900 - pad - (3 * 6 + 8) * unit;
    const auto nameLeft = pad + 4 * unit + 6 * unit;
    const auto nameHeading = juce::Rectangle<int> (nameLeft, 0, kindLeft - nameLeft, headingHeight);
    const auto firstTop = headingHeight + firstRow * rowHeight;

    const auto amber = [] (juce::Colour c)
    {
        return c.getRed() > 150 && c.getGreen() > 100 && c.getBlue() < 120 && c.getRed() - c.getBlue() > 80;
    };

    const auto amberIn = [&amber] (const juce::Image& image, juce::Rectangle<int> area)
    {
        int count = 0;

        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (amber (image.getPixelAt (x, y)))
                    ++count;

        return count;
    };

    const auto save = [] (const juce::Image& image, const char* name)
    {
        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        {
            const juce::File file { juce::File (dir).getChildFile (name) };
            file.getParentDirectory().createDirectory();
            file.deleteFile();

            juce::FileOutputStream out { file };
            REQUIRE (out.openedOk());
            CHECK (juce::PNGImageFormat().writeImageToStream (image, out));
            MESSAGE ("wrote " << file.getFullPathName().toStdString());
        }
    };

    //  NOTHING PARKED: the glyph heads the gutter, and the heading says so.
    const auto clear = paint();
    save (clear, "cue-list-pointer.png");

    CHECK (amberIn (clear, gutter.withHeight (headingHeight)) > 0);
    CHECK (amberIn (clear, nameHeading) > 0);
    CHECK (amberIn (clear, gutter.withY (firstTop).withHeight (rowHeight)) == 0);

    /*  THE GUTTER'S OWN GROUND, the three units, on a row with nothing in its
        gutter - and the unit after it the row's own, so the number stands clear. */
    const auto y = firstTop + 3;
    CHECK (clear.getPixelAt (pad + 1, y) == ui::Look::colour (theme, "gutter"));
    CHECK (clear.getPixelAt (pad + 3 * unit - 1, y) == ui::Look::colour (theme, "gutter"));
    CHECK (clear.getPixelAt (pad + 3 * unit, y) == ui::Look::colour (theme, "panel-cue"));
    CHECK (clear.getPixelAt (pad + 4 * unit - 1, y) == ui::Look::colour (theme, "panel-cue"));
    CHECK (clear.getPixelAt (898, y) == ui::Look::colour (theme, "panel-cue"));

    //  And in the heading: the air between the ▶'s cell and "CUE" is the heading's grey, not the column's.
    CHECK (clear.getPixelAt (pad + 3 * unit + 1, 2) == ui::Look::colour (theme, "panel-high"));
    CHECK (ui::Look::colour (theme, "gutter") != ui::Look::colour (theme, "panel-cue"));

    //  THE HEADING'S WORDS AND PLACE.
    auto& heading = cues.pointerHeadingForTest();
    CHECK (heading.getX() == pad);
    CHECK (heading.getWidth() == 3 * unit);
    auto* tip = dynamic_cast<juce::TooltipClient*> (&heading);
    REQUIRE (tip != nullptr);
    CHECK (tip->getTooltip() == ui::CueListComponent::pointerWords());
    CHECK (tip->getTooltip().contains ("GO fires next"));
    CHECK (tip->getTooltip().contains ("Click in this column"));
    CHECK (ui::CueListComponent::noStandbyWords().startsWith ("no standby"));

    //  PARKED: the glyph on the row, and the hint gone.
    cues.show (show, first, {});
    const auto parkedImage = paint();
    save (parkedImage, "cue-list-pointer-parked.png");

    CHECK (amberIn (parkedImage, gutter.withY (firstTop).withHeight (rowHeight)) > 0);
    CHECK (amberIn (parkedImage, nameHeading) == 0);

    /*  THE CLICK SPLIT, at the new width: three units in parks, one unit past
        the gutter picks. */
    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    auto* rows = box->getListBoxModel();
    REQUIRE (rows != nullptr);

    //  Through the list's model, as the row's own mouse-up would: x is the row's.
    const auto click = [rows, box, firstRow] (float x)
    {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> at { x, 4.0f };
        const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
        const juce::MouseEvent event (source, at, left, juce::MouseInputSource::defaultPressure,
                                      0.0f, 0.0f, 0.0f, 0.0f, box, box, now, at, now, 1, false);
        rows->listBoxItemClicked (firstRow, event);
    };

    click (static_cast<float> (pad + 2 * unit));            // on the grey
    CHECK (parked == first);
    CHECK (picked.empty());

    parked.clear();
    click (static_cast<float> (pad + 3 * unit + unit / 2));  // in the air before the number
    CHECK (parked.empty());
    CHECK (picked == first);

    picked.clear();
    click (static_cast<float> (pad + 5 * unit));
    CHECK (parked.empty());
    CHECK (picked == first);

    //  A CART HAS NO STANDBY, and its heading never asks for one.
    REQUIRE (document.setAttribute ("/godot/list/" + list.id + "/kind", "cart").ok);
    parameters.markStale();
    state.documentRevision = document.revision();       // what the engine publishes, which the model keys on
    const auto cartSnapshot = parameters.publish (1, state);
    REQUIRE (cartSnapshot != nullptr);
    REQUIRE (show.refresh (*cartSnapshot, list.id));
    CHECK (show.isCart());

    cues.show (show, {}, {});
    CHECK (amberIn (paint(), nameHeading) == 0);
}

TEST_CASE ("cue list: a standby that moves onto a group brings the group into view, from its title when it is taller than the window")
{
    /*  The author, 2026-10-21: "if a group is selected next we only see the
        title and not the contents of it". Twenty memos, a group of four, a
        group of thirty, in a list nine or so rows high. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);

    std::vector<std::string> memos;

    for (int at = 0; at < 20; ++at)
        memos.push_back (document.createCue (list.id, at, "memo",
                                             "Memo " + std::to_string (at)).id);

    const auto smallGroup = document.createCue (list.id, 20, "group", "Small").id;
    REQUIRE (! smallGroup.empty());

    for (int at = 0; at < 4; ++at)
        REQUIRE (document.createCue (smallGroup, at, "memo", "In small").ok);

    const auto largeGroup = document.createCue (list.id, 21, "group", "Large").id;
    REQUIRE (! largeGroup.empty());

    for (int at = 0; at < 30; ++at)
        REQUIRE (document.createCue (largeGroup, at, "memo", "In large").ok);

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

    const auto indexOf = [&show] (const std::string& id)
    {
        for (std::size_t at = 0; at < show.rows().size(); ++at)
            if (show.rows()[at].id == id && show.rows()[at].rowKind == model::RowKind::cue)
                return static_cast<int> (at);

        return -1;
    };

    //  A group's extent: its title and every row deeper than it after it.
    const auto lastOf = [&show] (int title)
    {
        auto last = title;
        const auto& rows = show.rows();

        while (last + 1 < static_cast<int> (rows.size())
                 && rows[static_cast<std::size_t> (last + 1)].depth > rows[static_cast<std::size_t> (title)].depth)
            ++last;

        return last;
    };

    const auto smallRow = indexOf (smallGroup);
    const auto largeRow = indexOf (largeGroup);
    REQUIRE (smallRow >= 0);
    REQUIRE (lastOf (smallRow) >= smallRow + 4);
    REQUIRE (lastOf (largeRow) >= largeRow + 30);

    const model::Theme theme;
    ui::CueListComponent cues (theme, {});
    cues.setSize (900, 300);
    cues.show (show, memos.front(), {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    auto* view = box->getViewport();
    REQUIRE (view != nullptr);

    const auto height = box->getRowHeight();
    const auto shown = view->getMaximumVisibleHeight();
    REQUIRE (shown / height > 6);
    REQUIRE (shown / height < 30);

    const auto onScreen = [&] (int row)
    {
        const auto top = view->getViewPositionY();
        return row * height >= top && (row + 1) * height <= top + shown;
    };

    //  THE LAST MEMO, then the small group: the title AND its four members show.
    cues.show (show, memos.back(), {});
    CHECK (onScreen (indexOf (memos.back())));

    cues.show (show, smallGroup, {});
    CHECK (onScreen (smallRow));
    CHECK (onScreen (lastOf (smallRow)));

    //  THE LARGE GROUP: taller than the window, so shown from its title, at the top.
    cues.show (show, largeGroup, {});
    CHECK (view->getViewPositionY() == largeRow * height);
    CHECK (onScreen (largeRow + 1));

    //  AND BACK UP onto the small group, above: the whole of it again.
    cues.show (show, smallGroup, {});
    CHECK (onScreen (smallRow));
    CHECK (onScreen (lastOf (smallRow)));

    //  A memo is still only itself: no scroll when it is already on screen.
    const auto before = view->getViewPositionY();
    cues.show (show, memos.back(), {});
    CHECK (onScreen (indexOf (memos.back())));
    CHECK (view->getViewPositionY() <= before);
}

TEST_CASE ("cue list: open for editing an edit leaves the list where it is; under the lock it brings the standby back, and locking does once")
{
    /*  The author, 2026-10-24: "In editing mode when a cue is modified the
        view jumps to the standby play head which leads to a lot of scrolling
        back to the place where editing. Could we limit the jumping to the
        show mode?" Forty memos in a list a few rows high, parked on the first. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);

    std::vector<std::string> memos;

    for (int at = 0; at < 40; ++at)
        memos.push_back (document.createCue (list.id, at, "memo", "Memo " + std::to_string (at)).id);

    wfg::Engine engine;
    wfg::cue::RunTable runs;
    wfg::tree::MountTable mounts;
    wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
    wfg::tree::EngineState state;
    std::int64_t tick = 0;

    model::ShowModel show;

    const auto edit = [&] (const std::string& name)
    {
        REQUIRE (document.setAttribute ("/godot/cue/" + memos[30] + "/name", name).ok);
        parameters.markStale();
        state.documentRevision = document.revision();
        const auto snapshot = parameters.publish (++tick, state);
        REQUIRE (snapshot != nullptr);
        REQUIRE (show.refresh (*snapshot, list.id));
    };

    edit ("Memo 30");

    const model::Theme theme;
    ui::CueListComponent cues (theme, {});
    cues.setSize (900, 300);
    cues.show (show, memos.front(), {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    auto* view = box->getViewport();
    REQUIRE (view != nullptr);
    REQUIRE (view->getViewPositionY() == 0);

    //  Scrolled down to where the hand is working, and the memo there renamed: the list stays.
    const auto working = 25 * box->getRowHeight();
    view->setViewPosition (0, working);
    REQUIRE (view->getViewPositionY() == working);

    const auto rebuilds = show.rebuilds();
    edit ("Renamed");
    REQUIRE (show.rebuilds() != rebuilds);
    cues.show (show, memos.front(), {});
    CHECK (view->getViewPositionY() == working);

    //  The pointer moving still brings it into view, open for editing too.
    cues.show (show, memos[1], {});
    CHECK (view->getViewPositionY() <= box->getRowHeight() * 2);

    //  Locked: the standby is brought back once, the moment the lock comes on.
    view->setViewPosition (0, working);
    cues.setEditable (false);
    CHECK (view->getViewPositionY() <= box->getRowHeight() * 2);

    //  And under the lock a rebuild brings it back, as it always has.
    view->setViewPosition (0, working);
    edit ("Renamed again");
    cues.show (show, memos[1], {});
    CHECK (view->getViewPositionY() <= box->getRowHeight() * 2);
}

TEST_CASE ("cue list: after a click that picks, the arrows step the pick; after one in the gutter, or under the lock, they move the standby")
{
    /*  The author, 2026-10-24: "When the last selection with the mouse
        pointer is a cue for editing ... if the user uses the up and down
        arrow, change the selected cue ... in editing mode if the last mouse
        action is a standby playhead position, then the arrows jump to the
        previous or next standby position." */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto first = document.createCue (list.id, 0, "memo", "Doors").id;
    REQUIRE (document.createCue (list.id, 1, "memo", "Preshow").ok);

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

    int firstRow = -1;

    for (std::size_t at = 0; at < show.rows().size(); ++at)
        if (show.rows()[at].id == first && show.rows()[at].rowKind == model::RowKind::cue)
            firstRow = static_cast<int> (at);

    REQUIRE (firstRow >= 0);

    std::vector<std::string> heard;
    ui::CueListComponent::Actions actions;
    actions.park = [&] (const std::string&) { heard.push_back ("park"); };
    actions.pick = [&] (const std::string&, bool, bool) { heard.push_back ("pick"); };
    actions.standbyNext = [&] { heard.push_back ("standby next"); };
    actions.standbyPrevious = [&] { heard.push_back ("standby previous"); };
    actions.pickStep = [&] (int direction) { heard.push_back (direction > 0 ? "pick next" : "pick previous"); };

    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 200);
    cues.show (show, {}, {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    auto* rows = box->getListBoxModel();
    REQUIRE (rows != nullptr);

    const auto unit = juce::roundToInt (theme.type * 7.0);
    const auto pad = unit / 2;

    const auto click = [rows, box] (int row, float x)
    {
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const auto now = juce::Time::getCurrentTime();
        const juce::Point<float> at { x, 4.0f };
        const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
        const juce::MouseEvent event (source, at, left, juce::MouseInputSource::defaultPressure,
                                      0.0f, 0.0f, 0.0f, 0.0f, box, box, now, at, now, 1, false);
        rows->listBoxItemClicked (row, event);
    };

    const auto down = juce::KeyPress (juce::KeyPress::downKey);
    const auto up = juce::KeyPress (juce::KeyPress::upKey);

    //  Before any click: the standby, as ever.
    CHECK (cues.keyPressed (down));
    CHECK (heard == std::vector<std::string> { "standby next" });

    //  A click on the row picks, and the arrows step the pick.
    heard.clear();
    click (firstRow, static_cast<float> (pad + 8 * unit));
    CHECK (cues.keyPressed (down));
    CHECK (cues.keyPressed (up));
    CHECK (heard == std::vector<std::string> { "pick", "pick next", "pick previous" });

    //  A click in the gutter parks, and gives the arrows back to the standby.
    heard.clear();
    click (firstRow, static_cast<float> (pad + 2 * unit));
    CHECK (cues.keyPressed (up));
    CHECK (heard == std::vector<std::string> { "park", "standby previous" });

    //  Picked again - the next row, so it is not a double-click - then locked: the arrows are the standby's.
    heard.clear();
    click (firstRow + 1, static_cast<float> (pad + 8 * unit));
    cues.setEditable (false);
    CHECK (cues.keyPressed (down));
    CHECK (heard == std::vector<std::string> { "pick", "standby next" });

    //  Unlocked, the pick still holds them.
    heard.clear();
    cues.setEditable (true);
    CHECK (cues.keyPressed (down));
    CHECK (heard == std::vector<std::string> { "pick next" });
}

TEST_CASE ("cue list: a group's first place is under its header's empty band and over its first member, and a drop there makes the cue its first")
{
    /*  The author, 2026-10-24: "When dragging an item to be the first item of
        a group, the green target line appears briefly and then the header
        opens and the target to place as the first item disappears." A group
        of two with no header, a cue before it and one after. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    REQUIRE (document.createCue (list.id, 0, "memo", "Before").ok);
    const auto group = document.createCue (list.id, 1, "group", "Scene").id;
    REQUIRE (! group.empty());
    const auto one = document.createCue (group, 0, "memo", "One").id;
    REQUIRE (document.createCue (group, 1, "memo", "Two").ok);
    const auto after = document.createCue (list.id, 2, "memo", "After").id;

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

    int title = -1;

    for (std::size_t at = 0; at < show.rows().size(); ++at)
        if (show.rows()[at].id == group && show.rows()[at].rowKind == model::RowKind::cue)
            title = static_cast<int> (at);

    REQUIRE (title >= 0);
    REQUIRE (show.rows()[static_cast<std::size_t> (title + 1)].id == one);

    std::string said;
    std::vector<std::string> moved;
    ui::CueListComponent::Actions actions;
    actions.say = [&] (const juce::String& words) { if (words.isNotEmpty()) said = words.toStdString(); };
    actions.move = [&] (const std::string& id, const std::string& parent, int index)
                   { moved.push_back (id + " " + parent + " " + std::to_string (index)); };

    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 600);
    cues.show (show, {}, {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    auto& target = static_cast<juce::DragAndDropTarget&> (cues);
    const auto h = box->getRowHeight();

    const auto at = [&] (int row, double fraction)
    {
        return juce::DragAndDropTarget::SourceDetails (juce::var (juce::String (after)), nullptr,
                                                       juce::Point<int> (300, box->getY() + row * h
                                                                                + juce::roundToInt (fraction * h)));
    };

    //  On the title: the header's empty band grows under it, and its middle is the header.
    target.itemDragEnter (at (title, 0.5));
    target.itemDragMove (at (title + 1, 0.5));
    CHECK (said == "into Scene's header");

    //  Its lower part: the group's first place.
    target.itemDragMove (at (title + 1, 0.85));
    CHECK (said == "first in Scene");

    //  And the top of the first member, one row further down under the band: the same place.
    target.itemDragMove (at (title + 2, 0.5));
    CHECK (said == "after One");
    target.itemDragMove (at (title + 2, 0.1));
    CHECK (said == "first in Scene");

    target.itemDropped (at (title + 2, 0.1));
    CHECK (moved == std::vector<std::string> { after + " " + group + " 0" });

    //  From the band's lower part too.
    moved.clear();
    target.itemDragEnter (at (title, 0.5));
    target.itemDropped (at (title + 1, 0.85));
    CHECK (moved == std::vector<std::string> { after + " " + group + " 0" });
}

TEST_CASE ("cue list: a locked show lifts no row, and a drag already in the air finds nowhere to land")
{
    /*  The author, 2026-12-17: "a locked show would still allow moving cues in
        the cue list." The engine and the client both refused the move, but
        only at the drop; until then the row lifted and the landing line said
        where it would go. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto first = document.createCue (list.id, 0, "memo", "Doors").id;
    REQUIRE (document.createCue (list.id, 1, "memo", "Preshow").ok);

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

    int firstRow = -1;

    for (std::size_t at = 0; at < show.rows().size(); ++at)
        if (show.rows()[at].id == first && show.rows()[at].rowKind == model::RowKind::cue)
            firstRow = static_cast<int> (at);

    REQUIRE (firstRow >= 0);

    std::vector<std::string> moved;
    ui::CueListComponent::Actions actions;
    actions.move = [&] (const std::string& id, const std::string&, int) { moved.push_back (id); };

    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 300);
    cues.show (show, {}, {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    auto* rows = box->getListBoxModel();
    REQUIRE (rows != nullptr);
    auto& target = static_cast<juce::DragAndDropTarget&> (cues);

    juce::SparseSet<int> picked;
    picked.addRange ({ firstRow, firstRow + 1 });
    const juce::DragAndDropTarget::SourceDetails carried (juce::var (juce::String (first)), nullptr,
                                                         juce::Point<int> (300, box->getY() + 4));

    //  Open: the row lifts, and the list will take it.
    CHECK (rows->getDragSourceDescription (picked).toString() == juce::String (first));
    CHECK (target.isInterestedInDragSource (carried));

    //  Locked: nothing lifts, and a drag lifted before the lock lands nowhere.
    cues.setEditable (false);
    CHECK (rows->getDragSourceDescription (picked).isVoid());
    CHECK_FALSE (target.isInterestedInDragSource (carried));
    CHECK (moved.empty());

    //  Unlocked, it lifts again.
    cues.setEditable (true);
    CHECK (rows->getDragSourceDescription (picked).toString() == juce::String (first));
    CHECK (target.isInterestedInDragSource (carried));
}

TEST_CASE ("cue list: a drag anywhere inside a group keeps its footer's band to drop on, and its title shows the header's too")
{
    /*  The author, 2026-10-17: the footer "disappears if you move away from
        the top of the group. It should appear when hovering inside the bounds
        of the group not just the top line." A group of three with no header
        or footer, and a cue after it, dragged over. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto group = document.createCue (list.id, 0, "group", "Scene").id;
    REQUIRE (! group.empty());
    REQUIRE (document.createCue (group, 0, "memo", "One").ok);
    REQUIRE (document.createCue (group, 1, "memo", "Two").ok);
    const auto last = document.createCue (group, 2, "memo", "Three").id;
    const auto after = document.createCue (list.id, 1, "memo", "After").id;
    REQUIRE (! after.empty());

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

    const auto indexOf = [&show] (const std::string& id)
    {
        for (std::size_t at = 0; at < show.rows().size(); ++at)
            if (show.rows()[at].id == id)
                return static_cast<int> (at);

        return -1;
    };

    const auto title = indexOf (group);
    const auto lastMember = indexOf (last);
    const auto afterRow = indexOf (after);
    REQUIRE (title >= 0);
    REQUIRE (lastMember == title + 3);
    REQUIRE (afterRow > lastMember);

    const model::Theme theme;
    ui::CueListComponent cues (theme, {});
    cues.setSize (900, 600);
    cues.show (show, {}, {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    REQUIRE (box->getListBoxModel() != nullptr);

    auto& drawn = *box->getListBoxModel();
    auto& target = static_cast<juce::DragAndDropTarget&> (cues);
    const auto plain = drawn.getNumRows();

    const auto over = [&] (int row)
    {
        return juce::DragAndDropTarget::SourceDetails (juce::var (juce::String (after)), nullptr,
                                                       juce::Point<int> (300, box->getY() + row * box->getRowHeight()
                                                                                + box->getRowHeight() / 2));
    };

    /*  On the title: its header's band under it, its footer's after the
        three - and the empty line at the end of the list, there for the whole
        drag (§92). */
    target.itemDragEnter (over (title));
    CHECK (drawn.getNumRows() == plain + 3);

    //  Down to the last member - one row further, under the header's band - and onto the footer's: both stay.
    target.itemDragMove (over (lastMember + 1));
    CHECK (drawn.getNumRows() == plain + 3);
    target.itemDragMove (over (lastMember + 2));
    CHECK (drawn.getNumRows() == plain + 3);

    //  Out of the group, onto the cue after it: they go, the line at the end stays.
    target.itemDragMove (over (afterRow + 2));
    CHECK (drawn.getNumRows() == plain + 1);
    target.itemDragExit (over (afterRow));
    CHECK (drawn.getNumRows() == plain);

    //  A group entered on a member grows its footer alone, below the hand; its title then adds the header.
    target.itemDragEnter (over (lastMember));
    CHECK (drawn.getNumRows() == plain + 2);
    target.itemDragMove (over (title));
    CHECK (drawn.getNumRows() == plain + 3);

    target.itemDragExit (over (title));
    CHECK (drawn.getNumRows() == plain);
}

TEST_CASE ("cue list: a drag inside a nested group shows the footers of the groups around it too, and one dropped on an outer footer goes there (§84)")
{
    /*  The author, 2026-10-18: "Moving a cue over a nested group should show
        the outer groups' footers too. Sometimes it is hard to reach the footer
        of an outer group when the last item is itself a group." An act whose
        last member is a scene, and a cue after both. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto act = document.createCue (list.id, 0, "group", "Act").id;
    REQUIRE (document.createCue (act, 0, "memo", "One").ok);
    const auto scene = document.createCue (act, 1, "group", "Scene").id;
    REQUIRE (document.createCue (scene, 0, "memo", "Two").ok);
    const auto last = document.createCue (scene, 1, "memo", "Three").id;
    const auto after = document.createCue (list.id, 1, "memo", "After").id;
    REQUIRE (! after.empty());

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

    const auto indexOf = [&show] (const std::string& id)
    {
        for (std::size_t at = 0; at < show.rows().size(); ++at)
            if (show.rows()[at].id == id)
                return static_cast<int> (at);

        return -1;
    };

    const auto lastRow = indexOf (last);
    const auto afterRow = indexOf (after);
    REQUIRE (lastRow > 0);
    REQUIRE (afterRow == lastRow + 1);

    std::string footerCue, footerGroup;
    ui::CueListComponent::Actions actions;
    actions.moveToFooter = [&] (const std::string& cueId, const std::string& group) { footerCue = cueId; footerGroup = group; };

    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 600);
    cues.show (show, {}, {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    REQUIRE (box->getListBoxModel() != nullptr);

    auto& drawn = *box->getListBoxModel();
    auto& target = static_cast<juce::DragAndDropTarget&> (cues);
    const auto plain = drawn.getNumRows();

    const auto over = [&] (int row)
    {
        return juce::DragAndDropTarget::SourceDetails (juce::var (juce::String (after)), nullptr,
                                                       juce::Point<int> (300, box->getY() + row * box->getRowHeight()
                                                                                + box->getRowHeight() / 2));
    };

    //  On the scene's last cue: the scene's footer and the act's, after it - two lines, below the hand - and the end's (§92).
    target.itemDragEnter (over (lastRow));
    CHECK (drawn.getNumRows() == plain + 3);

    //  Down past the scene's footer onto the act's: both stay - the hand is still inside the act.
    target.itemDragMove (over (lastRow + 1));
    CHECK (drawn.getNumRows() == plain + 3);
    target.itemDragMove (over (lastRow + 2));
    CHECK (drawn.getNumRows() == plain + 3);

    //  And let go there: into the ACT's footer.
    target.itemDropped (over (lastRow + 2));
    CHECK (footerCue == after);
    CHECK (footerGroup == act);
    CHECK (drawn.getNumRows() == plain);
}

TEST_CASE ("cue list: a drag opens an empty line at each end of the list, and a cue dropped on one goes first or last (§92)")
{
    /*  The author, 2026-10-19: "show an empty line at the top or bottom when
        at the end of the list so it's easier to drag a cue in the first or
        last position." Three cues; the last dragged to the top, the first to
        the end. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto one = document.createCue (list.id, 0, "memo", "One").id;
    REQUIRE (document.createCue (list.id, 1, "memo", "Two").ok);
    const auto three = document.createCue (list.id, 2, "memo", "Three").id;
    REQUIRE (! three.empty());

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

    //  The persistent band first, drawn even empty, then the three.
    REQUIRE (show.rows().size() == 4);
    REQUIRE (show.rows()[0].rowKind == model::RowKind::band);

    std::string movedCue, movedInto;
    int movedTo = -2;
    ui::CueListComponent::Actions actions;
    actions.move = [&] (const std::string& cueId, const std::string& parent, int index)
    {
        movedCue = cueId;
        movedInto = parent;
        movedTo = index;
    };

    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 600);
    cues.show (show, {}, {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);

    auto& drawn = *box->getListBoxModel();
    auto& target = static_cast<juce::DragAndDropTarget&> (cues);
    const auto plain = drawn.getNumRows();

    const auto holding = [&] (const std::string& id, int row)
    {
        return juce::DragAndDropTarget::SourceDetails (juce::var (juce::String (id)), nullptr,
                                                       juce::Point<int> (300, box->getY() + row * box->getRowHeight()
                                                                                + box->getRowHeight() / 2));
    };

    //  Picked up over the middle: only the line at the end, which moves nothing.
    target.itemDragEnter (holding (three, 2));
    CHECK (drawn.getNumRows() == plain + 1);

    //  Over the first cue's own row: nothing opens there - the row stays under the hand.
    target.itemDragMove (holding (three, 1));
    CHECK (drawn.getNumRows() == plain + 1);

    //  Up onto the persistent band: the line opens under it.
    target.itemDragMove (holding (three, 0));
    CHECK (drawn.getNumRows() == plain + 2);

    //  Down onto the line, which stays, and let go: first in the list.
    target.itemDragMove (holding (three, 1));
    CHECK (drawn.getNumRows() == plain + 2);
    target.itemDropped (holding (three, 1));
    CHECK (movedCue == three);
    CHECK (movedInto == list.id);
    CHECK (movedTo == 0);
    CHECK (drawn.getNumRows() == plain);

    //  The first cue held on the line at the end - the row after the last - and let go: last in the list.
    movedTo = -2;
    target.itemDragEnter (holding (one, 1));
    target.itemDragMove (holding (one, plain));
    target.itemDropped (holding (one, plain));
    CHECK (movedCue == one);
    CHECK (movedInto == list.id);
    CHECK (movedTo == -1);
    CHECK (drawn.getNumRows() == plain);

    //  And the hand moving off the band and the line shuts the first one again.
    target.itemDragEnter (holding (three, 0));
    CHECK (drawn.getNumRows() == plain + 2);
    target.itemDragMove (holding (three, 3));
    CHECK (drawn.getNumRows() == plain + 1);
    target.itemDragExit (holding (three, 3));
    CHECK (drawn.getNumRows() == plain);
}

TEST_CASE ("cue list: a cue that needs something missing wears the warning in the readiness cell, and its word after the name (§64)")
{
    /*  The author, 2026-10-15: "when a cue is missing something ... mark the
        cues in the cue list". The problem takes the cell a readiness mark
        would - "ready" is untrue of a cue whose screen is missing - and its
        word follows the name, as "missing" does. With WFG_SNAPSHOT_DIR set,
        cue-list-problems.png. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto sound = document.createCue (list.id, 0, "media", "Thunder").id;
    const auto picture = document.createCue (list.id, 1, "video", "Logo").id;
    REQUIRE (document.createCue (list.id, 2, "memo", "Note").ok);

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

    const model::Theme theme;
    ui::CueListComponent cues (theme, {});
    cues.setSize (900, 200);
    cues.show (show, {}, {});

    const auto paint = [&cues]
    {
        juce::Image canvas (juce::Image::ARGB, 900, 200, true, juce::SoftwareImageType());
        juce::Graphics g (canvas);
        cues.paintEntireComponent (g, false);
        return canvas;
    };

    const std::map<std::string, model::Mark> readiness { { sound, model::readinessMark ("armed", {}, "media") },
                                                         { picture, model::readinessMark ("armed", {}, "video") } };
    cues.setReadiness (readiness);
    const auto ready = paint();

    const std::map<std::string, model::Mark> problems {
        { sound, { model::Icon::warning, "no audio", "No audio interface is running - Show settings, Audio interface." } },
        { picture, { model::Icon::warning, "no screen", "Output Front: no such display - Show settings, Video." } } };
    cues.setReadiness (model::withProblems (readiness, problems));
    const auto marked = paint();

    const auto unit = juce::roundToInt (theme.type * 7.0);
    const auto kindLeft = 900 - unit / 2 - (3 * 6 + 8) * unit;
    const auto cellLeft = kindLeft - 2 * unit - 3 * unit;     // past the flag's cell (namespace draft 63)

    int changedInCell = 0, changedRightOfIt = 0, changedLeftOfIt = 0;

    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 900; ++x)
            if (ready.getPixelAt (x, y) != marked.getPixelAt (x, y))
            {
                if (x >= kindLeft)          ++changedRightOfIt;
                else if (x >= cellLeft)     ++changedInCell;
                else                        ++changedLeftOfIt;
            }

    CHECK (changedInCell > 0);          // the warning shape where "ready" was
    CHECK (changedRightOfIt == 0);      // the kind and the times are as they were
    CHECK (changedLeftOfIt > 0);        // "no audio" and "no screen" after the names

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const juce::File file { juce::File (dir).getChildFile ("cue-list-problems.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());
        CHECK (juce::PNGImageFormat().writeImageToStream (marked, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("cue list: with Load to Time's steps under the aimed cue, the standby mark is on the standby cue's own row (audit 2026-12-02, B6)")
{
    /*  The standby's row was the model's index, which knows nothing of the
        step rows spliced in under the aimed cue: the mark was drawn as many
        rows too high as there were steps - on a step line, while the
        transport named the cue below. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto aimed = document.createCue (list.id, 0, "memo", "Aimed").id;
    const auto next = document.createCue (list.id, 1, "memo", "Next").id;
    REQUIRE (document.createCue (list.id, 2, "memo", "After").ok);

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

    const model::Theme theme;
    ui::CueListComponent cues (theme, {});
    cues.setSize (900, 300);

    std::vector<model::Row> steps (4);

    for (auto& step : steps)
        step.rowKind = model::RowKind::step;

    cues.setSteps (aimed, steps);
    cues.show (show, next, {});

    int aimedRow = -1;

    for (int row = 0; row < 20 && aimedRow < 0; ++row)
        if (cues.idAtRow (row) == aimed)
            aimedRow = row;

    REQUIRE (aimedRow >= 0);
    CHECK (cues.standbyRowShown() == aimedRow + 5);   // the aimed cue, its four steps, then the standby
    CHECK (cues.idAtRow (cues.standbyRowShown()) == next);

    //  And with the steps taken away, right under the aimed cue.
    cues.setSteps (aimed, {});
    cues.show (show, next, {});
    CHECK (cues.standbyRowShown() == aimedRow + 1);
    CHECK (cues.idAtRow (cues.standbyRowShown()) == next);
}

TEST_CASE ("waveform: a file's length that arrives after the panel opened is taken up, and the bar can zoom (audit 2026-12-02, A13)")
{
    /*  The rebuild had become the `else` of the picked-point test, so with no
        point picked it never ran: a sound imported this session showed a
        blank bar and a dead zoom until somebody double-clicked it. */
    ui::WaveformEditorComponent editor (model::Theme {}, {});
    editor.setSize (900, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "Just imported";
    reading.cueKind = "media";
    reading.file = "new.wav";
    reading.fileLength = 0.0;

    editor.show (reading, nullptr);
    CHECK (editor.shownView().length == doctest::Approx (0.0));

    reading.fileLength = 12.0;
    editor.show (reading, nullptr);

    CHECK (editor.shownView().length == doctest::Approx (12.0));
    CHECK (editor.shownView().to == doctest::Approx (12.0));

    /*  AND A WINDOW SOMEBODY ZOOMED IS KEPT when the length moves again
        (proofread 2026-12-02): a cue being edited reads the length its
        sections play, which changes with every trimmed edge, and the rebuild
        threw the zoom back to the whole file each time. */
    const auto bar = editor.barBounds();
    const auto middle = bar.getCentre().toFloat();
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent over (source, middle, juce::ModifierKeys(), juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, middle, now, 1, false);
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = 0.5f;
    editor.mouseWheelMove (over, wheel);
    editor.mouseWheelMove (over, wheel);

    const auto zoomed = editor.shownView();
    REQUIRE_FALSE (zoomed.isWholeThing());

    reading.fileLength = 11.0;
    editor.show (reading, nullptr);

    CHECK (editor.shownView().length == doctest::Approx (11.0));
    CHECK (editor.shownView().from == doctest::Approx (zoomed.from));
    CHECK (editor.shownView().to == doctest::Approx (zoomed.to));

    //  A window past the new end is pulled back inside, its width kept.
    reading.fileLength = 6.0;
    editor.show (reading, nullptr);

    CHECK (editor.shownView().length == doctest::Approx (6.0));
    CHECK (editor.shownView().to <= doctest::Approx (6.0));
    CHECK (editor.shownView().span() == doctest::Approx (std::min (zoomed.span(), 6.0)));
}

TEST_CASE ("waveform: the head row carries the cue's speed and mode beside the clock")
{
    /*  Namespace draft §22.7. The clock counts the file's seconds, so the row
        says when they are not the room's. With WFG_SNAPSHOT_DIR set,
        waveform-speed.png as well. */
    ui::WaveformEditorComponent editor (model::Theme {}, {});
    editor.setSize (900, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;
    reading.rate = 0.5;
    reading.rateMode = "timestretch";
    reading.running = true;
    reading.position = 4.0;

    editor.show (reading, nullptr);

    juce::Image canvas (juce::Image::ARGB, 900, 220, true);
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, false);
    }

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto snapshot = editor.createComponentSnapshot (editor.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("waveform-speed.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (snapshot, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("waveform: a level lane is drawn over the file, and one gesture is one write")
{
    /*  Namespace draft §20.5. The arithmetic of every gesture is `model/Lane`'s
        and tested there; what is asked here is the wiring - which press finds
        a point, that a drag writes ONCE and on release, that a double click
        on the line adds and on a point removes, and that the lock stops all
        of it - through the component's own mouse handlers. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::WaveformEditorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value)
    { written.emplace_back (address, value); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (900, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;

    editor.show (reading, nullptr);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();

    const auto mouse = [&] (juce::Point<float> at, int clicks, bool dragged, juce::ModifierKeys mods)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, mods, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now,
                                 clicks, dragged);
    };

    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };

    const auto lastLane = [&]
    {
        REQUIRE_FALSE (written.empty());
        CHECK (written.back().first == "/godot/cue/CUE00001/levelLane");
        return written.back().second;
    };

    //  A DOUBLE CLICK ON THE UNITY LINE of a lane nobody has drawn: the first point, at nought.
    const auto onLine = editor.pointPosition ({ 3.0, 0.0 });
    editor.mouseDoubleClick (mouse (onLine, 2, false, left));

    REQUIRE (written.size() == 1u);

    auto parsed = wfg::doc::readLevelLane (lastLane());
    REQUIRE (parsed.problem.empty());
    REQUIRE (parsed.points.size() == 1u);
    CHECK (parsed.points[0].seconds == doctest::Approx (3.0).epsilon (0.02));
    CHECK (parsed.points[0].levelDb == doctest::Approx (0.0));

    //  THE ENGINE ANSWERS, and the reading carries the point.
    reading.lane = { { parsed.points[0].seconds, 0.0 } };
    editor.show (reading, nullptr);

    /*  A DRAG MOVES IT AND WRITES NOTHING UNTIL IT LETS GO: one gesture, one
        write, one step of undo. */
    const auto from = editor.pointPosition (reading.lane[0]);
    const auto to = editor.pointPosition ({ reading.lane[0].seconds, -12.0 });

    editor.mouseDown (mouse (from, 1, false, left));
    editor.mouseDrag (mouse (from.translated (0.0f, (to.y - from.y) * 0.5f), 1, true, left));
    editor.mouseDrag (mouse (to, 1, true, left));

    CHECK (written.size() == 1u);

    editor.mouseUp (mouse (to, 1, true, left));

    REQUIRE (written.size() == 2u);

    parsed = wfg::doc::readLevelLane (lastLane());
    REQUIRE (parsed.points.size() == 1u);
    CHECK (parsed.points[0].levelDb == doctest::Approx (-12.0).epsilon (0.05));

    //  A PRESS THAT ONLY PICKS a point has decided nothing, and writes nothing.
    reading.lane = { { parsed.points[0].seconds, parsed.points[0].levelDb } };
    editor.show (reading, nullptr);

    const auto picked = editor.pointPosition (reading.lane[0]);
    editor.mouseDown (mouse (picked, 1, false, left));
    editor.mouseUp (mouse (picked, 1, false, left));

    CHECK (written.size() == 2u);

    //  A DOUBLE CLICK ON THE POINT takes it away, and the last one gone is no lane.
    editor.mouseDoubleClick (mouse (picked, 2, false, left));

    REQUIRE (written.size() == 3u);
    CHECK (lastLane().empty());

    /*  THE ENGINE ANSWERS WITH NO LANE, and the editor lets go of the copy
        it drew while the write came round - drawn from the reading again. */
    reading.lane.clear();
    editor.show (reading, nullptr);

    //  UNDER THE LOCK nothing is grabbed, added or taken away.
    reading.lane = { { 3.0, -12.0 } };
    reading.locked = true;
    editor.show (reading, nullptr);

    const auto locked = editor.pointPosition (reading.lane[0]);
    editor.mouseDown (mouse (locked, 1, false, left));
    editor.mouseDrag (mouse (locked.translated (0.0f, 20.0f), 1, true, left));
    editor.mouseUp (mouse (locked.translated (0.0f, 20.0f), 1, true, left));
    editor.mouseDoubleClick (mouse (locked, 2, false, left));
    editor.mouseDoubleClick (mouse (editor.pointPosition ({ 7.0, -12.0 }), 2, false, left));

    CHECK (written.size() == 3u);

    /*  AND IT DRAWS, over a file with a shape, with a dip, a picked point and
        a cue sounding - the picture the author judges the law and the look
        from (decision DD), written out when WFG_SNAPSHOT_DIR asks for it. */
    auto pyramid = std::make_shared<wfg::audio::TimbrePyramid>();
    pyramid->sampleRate = 48000;
    pyramid->samples = 48000ull * 10ull;

    for (const auto count : { 512, 256, 128, 64 })
    {
        std::vector<wfg::audio::timbre::Frame> level;

        for (auto at = 0; at < count; ++at)
        {
            wfg::audio::timbre::Frame frame;
            frame.peak = static_cast<std::uint8_t> (120 + static_cast<int> (100.0 * std::abs (std::sin (at * 0.07))));
            frame.saturation = 160;
            frame.lightness = 110;
            level.push_back (frame);
        }

        pyramid->levels.push_back (std::move (level));
    }

    auto table = std::make_shared<wfg::audio::MediaRecords>();
    wfg::audio::MediaRecord record;
    record.seconds = 10.0;
    record.contentHash = "hash";
    record.pyramid = pyramid;
    table->emplace ("bed.wav", record);

    reading.locked = false;
    reading.lane = { { 1.0, 0.0 }, { 2.0, -18.0 }, { 6.0, -18.0 }, { 7.5, 3.0 } };
    reading.ranges = { { "RNG00001", "verse", 0.5, 8.5, 0, 0 } };
    reading.running = true;
    reading.position = 4.0;
    editor.show (reading, table);

    const auto dip = editor.pointPosition (reading.lane[1]);
    editor.mouseDown (mouse (dip, 1, false, left));
    editor.mouseUp (mouse (dip, 1, false, left));
    editor.show (reading, table);

    juce::Image canvas (juce::Image::ARGB, 900, 220, true);
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, false);
    }

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto snapshot = editor.createComponentSnapshot (editor.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("waveform-lane.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (snapshot, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("waveform: a send's lane is picked, drawn over the file and written at the send")
{
    /*  Namespace draft §28, QB: one lane drawn at a time, the level's or one
        send's. A gesture on the picked one writes at ITS address, and a send
        that has gone gives the level lane back. */
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::string> madeOn;

    ui::WaveformEditorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value)
    { written.emplace_back (address, value); };
    actions.writeLane = [&] (const std::string& cueId, const std::string& busId, const std::string&)
    { madeOn.push_back (cueId + " " + busId); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (900, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;
    reading.lane = { { 2.0, -12.0 } };                  // the level, down twelve

    //  One send, no lane on it yet; and a mix the cue does not send to yet (§178).
    reading.sendLanes = { { "SND00001", "Loin", {}, "MIX00001" },
                          { {}, "Face", {}, "MIX00002" } };

    editor.show (reading, nullptr);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };

    const auto doubleClick = [&] (juce::Point<float> at)
    {
        const auto now = juce::Time::getCurrentTime();
        editor.mouseDoubleClick (juce::MouseEvent (source, at, left, juce::MouseInputSource::defaultPressure,
                                                   0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now,
                                                   2, false));
    };

    /*  THE SEND PICKED: its line is the unity line, since nothing is drawn on
        it, and a point added there is written on the send. */
    editor.pickLaneAt (0);
    doubleClick (editor.pointPosition ({ 3.0, 0.0 }));

    REQUIRE (written.size() == 1u);
    CHECK (written.back().first == "/godot/send/SND00001/levelLane");

    auto parsed = wfg::doc::readLevelLane (written.back().second);
    REQUIRE (parsed.problem.empty());
    REQUIRE (parsed.points.size() == 1u);
    CHECK (parsed.points[0].levelDb == doctest::Approx (0.0));

    /*  THE LEVEL PICKED AGAIN: its line is at -12, and a point there is the
        cue's - the send's lane is not touched. */
    editor.pickLaneAt (-1);
    doubleClick (editor.pointPosition ({ 6.0, -12.0 }));

    REQUIRE (written.size() == 2u);
    CHECK (written.back().first == "/godot/cue/CUE00001/levelLane");

    parsed = wfg::doc::readLevelLane (written.back().second);
    REQUIRE (parsed.problem.empty());
    CHECK (parsed.points.size() == 2u);

    /*  A MIX WITH NO SEND YET (§178): picked, and a point there is
        `lane.write` on the mix, which makes the send - nothing is `set`. */
    editor.pickLaneAt (1);
    doubleClick (editor.pointPosition ({ 4.0, 0.0 }));

    REQUIRE (madeOn.size() == 1u);
    CHECK (madeOn.back() == "CUE00001 MIX00002");
    CHECK (written.size() == 2u);

    /*  A SEND THAT GOES gives the level lane back: picked, then the reading
        no longer has it, and the next point is the cue's again. */
    editor.pickLaneAt (0);
    reading.sendLanes.clear();
    editor.show (reading, nullptr);

    doubleClick (editor.pointPosition ({ 7.0, -12.0 }));

    REQUIRE (written.size() == 3u);
    CHECK (written.back().first == "/godot/cue/CUE00001/levelLane");
}


TEST_CASE ("waveform: Left and Right move the playhead by a hundredth of the view, a tenth with Shift; Home and End go to the ends (180)")
{
    /*  The author, 2026-12-21: "it would be nice to have the keyboard left and
        right keys control the cursor in the waveform. Home key can also help
        out." A ten-second file seen whole: a hundredth is a tenth of a second. */
    ui::WaveformEditorComponent editor (model::Theme {}, {});
    editor.setSize (900, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;
    editor.show (reading, nullptr);

    const juce::KeyPress right (juce::KeyPress::rightKey);
    const juce::KeyPress left (juce::KeyPress::leftKey);

    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::homeKey)));
    CHECK (editor.playhead() == doctest::Approx (0.0));

    CHECK (editor.keyPressed (right));
    CHECK (editor.playhead() == doctest::Approx (0.1));

    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0)));
    CHECK (editor.playhead() == doctest::Approx (1.1));

    CHECK (editor.keyPressed (left));
    CHECK (editor.playhead() == doctest::Approx (1.0));

    //  Never before the start, nor past the end.
    for (int n = 0; n < 30; ++n)
        editor.keyPressed (left);

    CHECK (editor.playhead() == doctest::Approx (0.0));

    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::endKey)));
    CHECK (editor.playhead() == doctest::Approx (10.0));
    editor.keyPressed (right);
    CHECK (editor.playhead() == doctest::Approx (10.0));

    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::homeKey)));
    CHECK (editor.playhead() == doctest::Approx (0.0));
}

TEST_CASE ("surface panel: with the faders flipped, a column's pad is its lane's REC, and its fader rides the lane")
{
    /*  Namespace draft §34: the faders flip to a cue, and on the window's
        panel - which has no REC button - a flipped column's pad is its lane's
        REC, arming or disarming against what the tree says; its fader rides
        the lane's node as any fader rides its target. A column not flipped -
        a pad strip - keeps its pad. */
    std::vector<wfg::Event> sent;

    ui::SurfacePanelComponent panel (model::Theme {},
                                     [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
    panel.setSize (600, 420);

    model::SurfaceRow desk;
    desk.id = "SRF00001";
    desk.name = "Desk";
    desk.profile = "virtual";
    desk.strips = 2;
    desk.connected = true;

    model::StripRow level;
    level.id = "STP00002";
    level.surface = desk.id;
    level.index = 0;
    level.role = "sampler";
    level.endpoint = "absolute";
    level.target = "/godot/surface/laneRide";
    level.word = "lane";
    level.cue = "CUE00001";
    level.hasLevel = true;
    level.levelDb = -4.0;

    model::StripRow face = level;
    face.id = "STP00003";
    face.index = 1;
    face.target = "/godot/bus/SN000010/laneRide";
    face.word = "rec";
    face.levelDb = -12.0;

    model::LaneRecordReading lanes;
    lanes.cue = "CUE00001";
    lanes.flipped = true;
    lanes.faders = { { "level", "Level", false, true, -4.0 }, { "SN000010", "Face", true, true, -12.0 } };

    panel.show ({ desk }, { level, face }, lanes);

    //  The level's pad arms its lane; Face's, armed, disarms it.
    panel.pressPad (0, 0.5);
    REQUIRE (sent.size() == 1u);
    CHECK (sent[0].command == "lane.rec");
    REQUIRE (sent[0].args.size() == 2u);
    CHECK (sent[0].args[0].getString() == "level");
    CHECK (sent[0].args[1].getBool());

    panel.pressPad (1, 0.5);
    REQUIRE (sent.size() == 2u);
    CHECK (sent[1].args[0].getString() == "SN000010");
    CHECK_FALSE (sent[1].args[1].getBool());

    //  The fader rides the lane's node: a touch, then the value.
    sent.clear();
    panel.dragFader (1, 0.2);

    REQUIRE_FALSE (sent.empty());
    CHECK (sent[0].command == "node.touch");
    CHECK (sent[0].args[0].getString() == "/godot/bus/SN000010/laneRide");

    //  Flipped back, a pad is a pad again: nothing for the lanes.
    panel.endFader (1);
    sent.clear();
    level.target.clear();
    level.word = "free";
    panel.show ({ desk }, { level, face }, {});
    panel.pressPad (0, 0.5);
    panel.releasePad (0);

    for (const auto& event : sent)
        CHECK (event.command != "lane.rec");
}

TEST_CASE ("surface panel: with the faders flipped, a send's column has a knob riding its lean, written as it turns, a click its centre (152)")
{
    /*  Namespace draft 152, BLB: the panel's knob above a flipped SEND fader
        rides /godot/bus/<mix>/panRide, two hundredths a detent, touched
        before its first value and written as it turns - a pass records it
        live - and let go with the hand; a click centres it. The level's
        column has no lean, and no knob. */
    std::vector<wfg::Event> sent;

    ui::SurfacePanelComponent panel (model::Theme {},
                                     [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
    panel.setSize (600, 420);

    model::SurfaceRow desk;
    desk.id = "SRF00001";
    desk.name = "Desk";
    desk.profile = "virtual";
    desk.strips = 2;
    desk.connected = true;

    model::StripRow level;
    level.id = "STP00002";
    level.surface = desk.id;
    level.index = 0;
    level.role = "sampler";
    level.endpoint = "absolute";
    level.target = "/godot/surface/laneRide";
    level.word = "lane";
    level.cue = "CUE00001";
    level.hasLevel = true;

    model::StripRow face = level;
    face.id = "STP00003";
    face.index = 1;
    face.target = "/godot/bus/SN000010/laneRide";
    face.word = "rec";

    model::LaneRecordReading lanes;
    lanes.cue = "CUE00001";
    lanes.flipped = true;
    lanes.faders = { { "level", "Level", false, true, 0.0 },
                     { "SN000010", "Face", true, true, -12.0, true, 0.1 } };

    panel.show ({ desk }, { level, face }, lanes);

    //  The level's column: no lean to turn.
    panel.turnKnob (0, 3);
    CHECK (sent.empty());

    //  Face's: touched, then written at each detent as it turns.
    panel.turnKnob (1, 2);
    REQUIRE (sent.size() == 2u);
    CHECK (sent[0].command == "node.touch");
    CHECK (sent[0].args[0].getString() == "/godot/bus/SN000010/panRide");
    CHECK (sent[1].command == "node.set");
    CHECK (wfg::osc::parseDouble (sent[1].args[1].getString()).value_or (9.0) == doctest::Approx (0.14));

    panel.turnKnob (1, 3);
    REQUIRE (sent.size() == 3u);
    CHECK (wfg::osc::parseDouble (sent[2].args[1].getString()).value_or (9.0) == doctest::Approx (0.16));

    //  Let go with the hand.
    panel.endKnob (1);
    REQUIRE (sent.size() == 4u);
    CHECK (sent[3].command == "node.release");

    //  A click: the centre, touched and let go round it.
    sent.clear();
    panel.clickKnob (1);
    REQUIRE (sent.size() == 3u);
    CHECK (sent[1].command == "node.set");
    CHECK (sent[1].args[1].getString() == "0");
    CHECK (sent[2].command == "node.release");
}

TEST_CASE ("waveform: with the faders flipped every lane has its REC on the head row, and a send's pan lane is picked and drawn (152)")
{
    /*  Namespace draft 152. BKS: a REC toggle a lane - the level, then each
        mix - on the first row after its left block when they fit, else on a
        row of their own under it, a click asking `lane.rec`. BKZ: the picker
        offers a send's pan lane after its level, written at its own address
        and drawn on a lean's axis, the right at the top. */
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::string> asked;

    ui::WaveformEditorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value) { written.emplace_back (address, value); };
    actions.laneRec = [&] (const std::string& key, bool on) { asked.push_back (key + (on ? " on" : " off")); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (2400, 240);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;
    reading.sendLanes = { { "SND00001", "Loin", {}, "MIX00001", 0.0, {}, "pan", 0.0 } };

    //  Not flipped: no toggles at all.
    editor.show (reading, nullptr);
    CHECK (editor.recToggleFor ("level") == nullptr);

    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.faders = { { "level", "Level", false, true, 0.0 },
                                  { "MIX00001", "Loin", true, true, -6.0, true, 0.2 } };
    editor.show (reading, nullptr);

    auto* level = editor.recToggleFor ("level");
    auto* loin = editor.recToggleFor ("MIX00001");
    REQUIRE (level != nullptr);
    REQUIRE (loin != nullptr);
    CHECK_FALSE (level->getToggleState());
    CHECK (loin->getToggleState());
    CHECK (loin->getButtonText().contains ("Loin"));
    CHECK (loin->getButtonText() != level->getButtonText().replace ("Level", "Loin"));   // the dot says which is armed

    //  Wide enough - the table takes up to half - on the first row, beside the left block.
    CHECK (editor.recTogglesOnHead());
    CHECK (level->getY() < 6);

    level->onClick();
    loin->onClick();
    CHECK (asked == std::vector<std::string> { "level on", "MIX00001 off" });

    //  Narrow: the row under it.
    editor.setSize (700, 240);
    CHECK_FALSE (editor.recTogglesOnHead());
    CHECK (level->getY() > 6);

    //  THE PAN LANE PICKED: drawn on its own axis, right above left, and a point is written as a lean.
    editor.setSize (2400, 240);
    editor.pickLaneAt (0, true);
    CHECK (editor.pointPosition ({ 3.0, 1.0 }).y < editor.pointPosition ({ 3.0, 0.0 }).y);
    CHECK (editor.pointPosition ({ 3.0, 0.0 }).y < editor.pointPosition ({ 3.0, -1.0 }).y);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const auto at = editor.pointPosition ({ 3.0, 0.0 });
    const auto now = juce::Time::getCurrentTime();
    editor.mouseDoubleClick (juce::MouseEvent (source, at, left, juce::MouseInputSource::defaultPressure,
                                               0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now, 2, false));

    REQUIRE (written.size() == 1u);
    CHECK (written.back().first == "/godot/send/SND00001/panLane");
    const auto parsed = wfg::doc::readPanLane (written.back().second);
    REQUIRE (parsed.problem.empty());
    REQUIRE (parsed.points.size() == 1u);
    CHECK (parsed.points[0].levelDb == doctest::Approx (0.0));

    //  A send whose shape has no lean offers no pan lane: picking one gives its level.
    reading.sendLanes[0].leanRow.clear();
    editor.show (reading, nullptr);
    editor.pickLaneAt (0, true);
    editor.mouseDoubleClick (juce::MouseEvent (source, editor.pointPosition ({ 5.0, 0.0 }), left,
                                               juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                                               &editor, &editor, now, editor.pointPosition ({ 5.0, 0.0 }), now, 2, false));
    REQUIRE (written.size() == 2u);
    CHECK (written.back().first == "/godot/send/SND00001/levelLane");
}

TEST_CASE ("waveform: an EQ row's lane is picked, drawn on its own range, and written at the cue's row (153)")
{
    std::vector<std::pair<std::string, std::string>> written;

    ui::WaveformEditorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value) { written.emplace_back (address, value); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (2400, 240);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;

    model::ParamLaneReading gain;
    gain.row = "eqB1Gain";
    gain.family = "eq";
    gain.name = "Band 1 gain";
    gain.unit = "dB";
    gain.low = -24.0;
    gain.high = 24.0;
    gain.written = -6.0;
    reading.paramLanes = { gain };

    editor.show (reading, nullptr);
    editor.pickParam ("eqB1Gain");

    //  Its own axis: +24 above the written -6, which is above -24.
    CHECK (editor.pointPosition ({ 3.0, 24.0 }).y < editor.pointPosition ({ 3.0, -6.0 }).y);
    CHECK (editor.pointPosition ({ 3.0, -6.0 }).y < editor.pointPosition ({ 3.0, -24.0 }).y);

    //  A point added on its line - the row as written, no curve yet - is written at the cue's row.
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const auto at = editor.pointPosition ({ 3.0, -6.0 });
    const auto now = juce::Time::getCurrentTime();
    editor.mouseDoubleClick (juce::MouseEvent (source, at, left, juce::MouseInputSource::defaultPressure,
                                               0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now, 2, false));

    REQUIRE (written.size() == 1u);
    CHECK (written.back().first == "/godot/cue/CUE00001/eqB1GainLane");
    const auto parsed = wfg::doc::readParamLane ("eqB1Gain", written.back().second);
    REQUIRE (parsed.problem.empty());
    REQUIRE (parsed.points.size() == 1u);
    CHECK (parsed.points[0].levelDb == doctest::Approx (-6.0));
}

TEST_CASE ("waveform: Autom. is a switch, the transport plays and records, and the head row says the next step (169)")
{
    /*  Namespace draft 169, after §34's one button of three states ("Autom.",
        "● Rec", "■ Stop"). The author could not show a recording on
        2026-12-17: a pass started by "● Rec" was ended by the next click, and
        the faders were then ridden while the cue only played. Since
        2026-12-18 Autom. is on or off, playing the cue is what records -
        the transport sends the pass itself - and the head row counts the
        steps. The transport's stop still ends a pass rather than killing it
        (a kill drops the ride). */
    std::vector<std::string> said;

    ui::WaveformEditorComponent::Actions actions;
    actions.play = [&said] (const std::string& cue) { said.push_back ("play " + cue); };
    actions.laneArm = [&said] (const std::string& cue) { said.push_back ("arm " + cue); };
    actions.laneFree = [&said] { said.push_back ("free"); };
    actions.laneRecord = [&said] (double from) { said.push_back ("record " + std::to_string (static_cast<int> (from))); };
    actions.laneStop = [&said] { said.push_back ("stop"); };
    actions.stop = [&said] (const std::string& run) { said.push_back ("kill " + run); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (1000, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;
    reading.lane = { { 1.0, 0.0 }, { 6.0, -20.0 } };

    //  The walk through the states clicks faster than a hand: no guard until the guard is what is tried.
    editor.setClickGuard (0);

    const auto rec = [&editor]
    {
        juce::Button* found = nullptr;

        for (auto* button : buttonsUnder (editor))
            if (button->getButtonText() == "Autom.")
                found = button;

        REQUIRE (found != nullptr);
        return found;
    };

    /*  THE TRANSPORT, by what its tooltip says it does next: play, stop, or
        that the cue it started has not sounded yet. */
    const auto transport = [&editor]
    {
        juce::Button* found = nullptr;

        for (auto* button : buttonsUnder (editor))
            for (const auto* word : { "Play", "Stop", "Starting" })
                if (button->getTooltip().startsWith (word))
                    found = button;

        REQUIRE (found != nullptr);
        return found;
    };

    /*  WHOLE ON THE BUTTON, in the font it is drawn in: never cut to an
        ellipsis. */
    const auto fits = [&rec]
    {
        auto* button = dynamic_cast<juce::TextButton*> (rec());
        REQUIRE (button != nullptr);

        const auto font = button->getLookAndFeel().getTextButtonFont (*button, button->getHeight());
        return juce::GlyphArrangement::getStringWidthInt (font, button->getButtonText()) < button->getWidth();
    };

    //  The cue the transport started has sounded and stopped: its press is free again.
    const auto soundedAndStopped = [&editor, &reading]
    {
        reading.running = true;
        reading.runId = "RN000009";
        editor.show (reading, nullptr);
        reading.running = false;
        reading.runId.clear();
        editor.show (reading, nullptr);
    };

    //  OFF: "Autom." flips the faders to this cue, and the transport only plays.
    editor.show (reading, nullptr);
    CHECK (rec()->getButtonText() == "Autom.");
    CHECK (rec()->getTooltip().startsWith ("Autom."));
    CHECK_FALSE (rec()->getToggleState());
    CHECK (fits());
    CHECK (editor.laneStepWords().isEmpty());

    transport()->onClick();
    CHECK (said.back() == "play CUE00001");
    soundedAndStopped();

    rec()->onClick();
    CHECK (said.back() == "arm CUE00001");

    //  ON, NOTHING ARMED: the same word, lit, and step one said where it will be seen.
    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.faders = { { "level", "Level", false, true, 0.0 } };
    editor.show (reading, nullptr);

    CHECK (rec()->getButtonText() == "Autom.");
    CHECK (rec()->getToggleState());
    CHECK (rec()->getTooltip().contains ("REC"));
    CHECK (fits());
    CHECK (editor.laneStepWords().startsWith ("1"));
    CHECK (editor.laneStepWords().contains ("REC"));
    CHECK (editor.laneStepWarns());

    //  No "● Rec", no "■ Stop", no cross: one switch, and a "?" beside it.
    for (auto* button : buttonsUnder (editor))
    {
        CHECK_FALSE (button->getButtonText().contains ("Rec"));
        CHECK_FALSE (button->getButtonText().contains ("Stop"));
        CHECK (button->getButtonText() != juce::String::fromUTF8 ("\xe2\x9c\x95"));
    }

    auto* help = buttonTipped (editor, "How to record");
    REQUIRE (help != nullptr);
    CHECK (help->isVisible());
    CHECK (help->getButtonText() == "?");
    CHECK (ui::WaveformEditorComponent::helpText().contains ("RECORDING A CURVE"));
    CHECK (ui::WaveformEditorComponent::helpText().contains ("CHANGING A CURVE"));
    CHECK (ui::WaveformEditorComponent::helpText().contains ("Double-click"));

    //  THE CARD, whole: as wide as its longest line, and the picture to read it by.
    {
        const auto card = editor.makeHelpCard();
        REQUIRE (card != nullptr);
        CHECK (card->getWidth() > 400);
        CHECK (card->getHeight() > 200);

        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        {
            const juce::File file { juce::File (dir).getChildFile ("waveform-lane-help.png") };
            file.getParentDirectory().createDirectory();
            file.deleteFile();

            juce::FileOutputStream out { file };
            REQUIRE (out.openedOk());

            juce::PNGImageFormat png;
            CHECK (png.writeImageToStream (card->createComponentSnapshot (card->getLocalBounds()), out));

            //  And the row as it stands with nothing armed: step one, in yellow.
            const juce::File row { juce::File (dir).getChildFile ("waveform-lane-step1.png") };
            row.deleteFile();

            juce::FileOutputStream rowOut { row };
            REQUIRE (rowOut.openedOk());
            CHECK (png.writeImageToStream (editor.createComponentSnapshot (editor.getLocalBounds()), rowOut));
        }
    }

    //  ARMED: steps two and three, and which lanes.
    reading.laneRecord.faders[0].armed = true;
    editor.show (reading, nullptr);
    CHECK (editor.laneStepWords().startsWith ("REC on Level"));
    CHECK (editor.laneStepWords().contains ("2"));
    CHECK (editor.laneStepWords().contains ("3"));
    CHECK_FALSE (editor.laneStepWarns());

    //  THE TRANSPORT IS WHAT RECORDS: one command, the pass from the playhead - never a plain play.
    CHECK (transport()->getTooltip().contains ("REC"));
    transport()->onClick();
    CHECK (said.back() == "record 0");
    CHECK (std::count (said.begin(), said.end(), "play CUE00001") == 1);

    /*  THE CUE HAS NOT SOUNDED YET - a file to open, plugins to build, 1.7 s
        for the author's - and the pass is running: until it sounds a press
        does nothing, where on 2026-12-17 it ended the pass. */
    reading.laneRecord.recording = true;
    editor.show (reading, nullptr);
    CHECK (transport()->getTooltip().startsWith ("Starting"));

    const auto before = said.size();
    transport()->onClick();
    transport()->onClick();
    CHECK (said.size() == before);

    //  PLAYING: the row says what is recorded, and the transport ends the pass - ending it, not killing it.
    reading.running = true;
    reading.runId = "RN000001";

    for (int pass = 0; pass < 12; ++pass)
    {
        reading.position = 1.0 + 0.25 * pass;
        reading.laneRecord.faders[0].rideDb = -3.0 - 1.5 * pass;
        editor.show (reading, nullptr);
    }

    CHECK (rec()->getButtonText() == "Autom.");
    CHECK (editor.laneStepWords().startsWith ("recording Level"));
    CHECK (editor.laneStepWords().contains ("stop the cue"));
    CHECK (transport()->getTooltip().startsWith ("Stop"));

    transport()->onClick();
    CHECK (said.back() == "stop");
    CHECK (std::find (said.begin(), said.end(), "kill RN000001") == said.end());

    //  Playing with nothing armed says so, to be seen.
    reading.laneRecord.faders[0].armed = false;
    editor.show (reading, nullptr);
    CHECK (editor.laneStepWords().startsWith ("playing - nothing is armed"));
    CHECK (editor.laneStepWarns());
    reading.laneRecord.faders[0].armed = true;
    editor.show (reading, nullptr);

    //  AUTOM. AGAIN GIVES THE FADERS BACK, while the cue plays too: never a stop, never a kill.
    rec()->onClick();
    CHECK (said.back() == "free");

    /*  ONE PRESS IS ONE COMMAND, AND THE NEXT WAITS HALF A SECOND: the log of
        2026-12-17 holds a stop and a play each twice inside one tick. */
    //  (Thirty milliseconds here, and a wait longer than that, so the case does not sit out half a second.)
    editor.setClickGuard (30);
    juce::Thread::sleep (45);

    const auto guarded = said.size();
    transport()->onClick();
    transport()->onClick();
    transport()->onClick();
    CHECK (said.size() == guarded + 1);

    rec()->onClick();
    rec()->onClick();
    CHECK (said.size() == guarded + 2);
    editor.setClickGuard (0);

    //  AND IT DRAWS, the ride's trail over the lane - the picture to judge by.
    juce::Image canvas (juce::Image::ARGB, 1000, 220, true);
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, false);
    }

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto snapshot = editor.createComponentSnapshot (editor.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("waveform-lane-rec.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (snapshot, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }

    //  UNDER THE LOCK, with the faders elsewhere, Autom. offers nothing.
    reading.laneRecord = {};
    reading.running = false;
    reading.locked = true;
    editor.show (reading, nullptr);
    CHECK_FALSE (rec()->isEnabled());
}

TEST_CASE ("waveform: with the REC toggles up, a paint does not measure their words again for every point it draws (169)")
{
    /*  The author, 2026-12-19: "Selecting on the UI one of the level curves to
        automate shows up on the D700 as armed, but takes up to 10s to show up
        on the UI." His window's message thread sat at 98% of a core with
        nothing playing; sampled, every stack was in `recTogglesWidth` under
        `paintLane` - the bar's place asks the REC row's, which asked the
        toggles' width, which shaped every toggle's word, for each point and
        column drawn. Counted here rather than timed: a measure is a text
        shaping, and a paint is allowed none. */
    ui::WaveformEditorComponent editor (model::Theme {}, {});
    editor.setSize (1100, 260);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 240.0;

    for (int k = 0; k < 400; ++k)
        reading.lane.push_back ({ 0.5 * k, -0.05 * k });

    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.faders = { { "level", "Level", true, true, 0.0 }, { "MIX00001", "Main L/R", true, true, 0.0 },
                                  { "MIX00002", "Lointain", false, true, 0.0 }, { "MIX00003", "Surround", true, true, 0.0 },
                                  { "eq", "EQ", true, false, 0.0 }, { "dyn", "Dyn", false, false, 0.0 } };
    editor.show (reading, nullptr);
    REQUIRE (editor.recToggleFor ("level") != nullptr);

    juce::Image canvas (juce::Image::ARGB, 1100, 260, true);

    const auto paintOnce = [&]
    {
        juce::Graphics g (canvas);
        const auto start = juce::Time::getMillisecondCounterHiRes();
        editor.paintEntireComponent (g, false);
        return juce::Time::getMillisecondCounterHiRes() - start;
    };

    paintOnce();
    const auto before = editor.recTogglesMeasured();
    const auto took = paintOnce();
    MESSAGE ("a paint with 400 lane points and six REC toggles: " << took << " ms");

    CHECK (editor.recTogglesMeasured() == before);

    //  And a word that changes still moves the row: measured once, when it changes.
    reading.laneRecord.faders[2].armed = true;
    editor.show (reading, nullptr);
    CHECK (editor.recTogglesMeasured() > before);
    CHECK (editor.recToggleFor ("MIX00002")->getButtonText().startsWith (juce::String::fromUTF8 ("\xe2\x97\x8f")));
}

TEST_CASE ("waveform: the lane a surface's SELECT chose is the lane drawn, the picker's choice is said back, and a flip does not move the picture (169)")
{
    /*  The author, 2026-12-19: "Could they be used to switch the display of
        the automation curve in the foot panel?" (BSS). The tree's
        `/godot/surface/laneShown` is the lane looked at: a change of it is a
        SELECT pressed and the picture follows; the picker's own choice is said
        with `lane.show`, so the lights follow the picture. */
    std::vector<std::string> said;

    ui::WaveformEditorComponent::Actions actions;
    actions.laneShow = [&] (const std::string& key) { said.push_back (key); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (1400, 260);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 60.0;
    reading.sendLanes = { { "SND00001", "Face", {}, "MIX00001", -6.0, {}, "pan", 0.0 },
                          { "SND00002", "Loin", {}, "MIX00002", -6.0, {}, "", 0.0 } };
    reading.paramLanes = { { "eqB1Gain", "eq", "EQ 1 gain", "dB", -24.0, 24.0, false, 0.0, {} } };

    //  NOT FLIPPED: a pick is the window's own business, and nothing is said.
    editor.show (reading, nullptr);
    editor.pickLaneAt (1, false);
    CHECK (editor.laneDrawn() == "MIX00002");
    CHECK (said.empty());

    //  THE FADERS FLIP TO THIS CUE, on the level as a flip begins: the picture stays, and says what it draws.
    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.faders = { { "level", "Level", false, true, 0.0 },
                                  { "MIX00001", "Face", false, true, -6.0, true, 0.0 },
                                  { "MIX00002", "Loin", false, true, -6.0 } };
    reading.laneRecord.shown = "level";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "MIX00002");
    CHECK (said == std::vector<std::string> { "MIX00002" });

    //  The tree still saying the level for a pass or two undoes nothing, and nothing is said twice.
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "MIX00002");
    CHECK (said.size() == 1u);

    reading.laneRecord.shown = "MIX00002";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "MIX00002");
    CHECK (said.size() == 1u);

    //  A SELECT ON ANOTHER STRIP: the picture follows, and does not say it back.
    reading.laneRecord.shown = "MIX00001";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "MIX00001");
    CHECK (said.size() == 1u);

    //  Pressed again, the send's pan; then the level's strip; then an EQ's row from elsewhere.
    reading.laneRecord.shown = "MIX00001/pan";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "MIX00001/pan");

    reading.laneRecord.shown = "level";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "level");

    reading.laneRecord.shown = "eqB1Gain";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "eqB1Gain");
    CHECK (said.size() == 1u);

    //  THE PICKER HERE: said once, and the tree's older word for a pass does not take it back.
    editor.pickLaneAt (0, false);
    CHECK (said == std::vector<std::string> { "MIX00002", "MIX00001" });
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "MIX00001");

    reading.laneRecord.shown = "MIX00001";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "MIX00001");
    CHECK (said.size() == 2u);

    editor.pickParam ("eqB1Gain");
    CHECK (said.back() == "eqB1Gain");
    reading.laneRecord.shown = "eqB1Gain";
    editor.show (reading, nullptr);

    //  A lane the window has no curve for leaves the picture where it is.
    reading.laneRecord.shown = "MIX00009";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "eqB1Gain");

    //  FLIPPED BACK AND FLIPPED AGAIN with a SELECT's choice already made: followed, like any other.
    reading.laneRecord = {};
    editor.show (reading, nullptr);
    said.clear();
    editor.pickLaneAt (-1, false);
    CHECK (said.empty());

    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.faders = { { "level", "Level", false, true, 0.0 },
                                  { "MIX00001", "Face", false, true, -6.0, true, 0.0 } };
    reading.laneRecord.shown = "MIX00001";
    editor.show (reading, nullptr);
    CHECK (editor.laneDrawn() == "MIX00001");
    CHECK (said.empty());
}

TEST_CASE ("waveform: a lane picked halfway through a recording shows its ride from the start (169)")
{
    /*  The author, 2026-12-19: "if changing the curve shown while recording
        the automation curves the beginning of the curve is not shown up to the
        point of the new selected send." The red trail was the drawn lane's
        alone and began again at each pick. Now every lane keeps its own for
        the whole pass. */
    ui::WaveformEditorComponent editor (model::Theme {}, {});
    editor.setSize (1100, 260);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 60.0;
    reading.sendLanes = { { "SND00001", "Loin", {}, "MIX00001", -6.0, {}, "", 0.0 } };
    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.recording = true;
    reading.laneRecord.faders = { { "level", "Level", true, true, 0.0 }, { "MIX00001", "Loin", true, true, -6.0 } };
    reading.running = true;
    reading.runId = "RN000001";

    //  Twenty passes, both faders moving, the level's the one drawn.
    for (int pass = 0; pass < 20; ++pass)
    {
        reading.position = 1.0 + 0.25 * pass;
        reading.laneRecord.faders[0].rideDb = -1.0 * pass;
        reading.laneRecord.faders[1].rideDb = -6.0 - 0.5 * pass;
        editor.show (reading, nullptr);
    }

    CHECK (editor.trailPoints() == 20u);

    //  The send picked: its whole ride is there, from the pass's first second.
    editor.pickLaneAt (0, false);
    CHECK (editor.trailPoints() == 20u);

    //  A FADER LEFT WHERE IT IS adds no point a pass: its last one moves on with the file.
    for (int pass = 20; pass < 80; ++pass)
    {
        reading.position = 1.0 + 0.25 * pass;
        editor.show (reading, nullptr);
    }

    CHECK (editor.trailPoints() == 21u);
    editor.pickLaneAt (-1, false);
    CHECK (editor.trailPoints() == 21u);

    //  And it draws.
    juce::Image canvas (juce::Image::ARGB, 1100, 260, true);
    juce::Graphics g (canvas);
    editor.paintEntireComponent (g, false);

    //  The pass over: nothing kept.
    reading.laneRecord.recording = false;
    reading.running = false;
    editor.show (reading, nullptr);
    CHECK (editor.trailPoints() == 0u);
}

namespace wfg::test
{
    //  The system's own message queue, emptied, then a pause (UiPump.cpp), declared again below.
    void pumpWindowMessages (int milliseconds);
}

TEST_CASE ("waveform: one click of the mouse on the transport, or on Autom., is one command (169)")
{
    /*  THE QUESTION THE LOG OF 2026-12-17 LEFT: `lane.stop` twice and
        `cue.fire` twice, each pair inside one tick. Either one click reached
        the button twice, or two clicks came within twenty milliseconds. Here
        the whole path is driven - the editor on the desktop, a press and a
        release handed to its peer as the system hands them - and counted,
        with the guard off so that it is the path that answers. */
    std::vector<std::string> said;

    ui::WaveformEditorComponent::Actions actions;
    actions.play = [&said] (const std::string& cue) { said.push_back ("play " + cue); };
    actions.laneArm = [&said] (const std::string& cue) { said.push_back ("arm " + cue); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (1000, 220);
    editor.setClickGuard (0);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;
    editor.show (reading, nullptr);

    auto* transport = buttonTipped (editor, "Play");
    juce::Button* rec = nullptr;

    for (auto* button : buttonsUnder (editor))
        if (button->getButtonText() == "Autom.")
            rec = button;

    REQUIRE (transport != nullptr);
    REQUIRE (rec != nullptr);

    editor.setVisible (true);
    editor.setAlwaysOnTop (true);
    editor.addToDesktop (juce::ComponentPeer::windowIsTemporary);

    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        editor.setCentrePosition (display->userBounds.getCentre().roundToInt());

    editor.toFront (false);
    auto* peer = editor.getPeer();
    REQUIRE (peer != nullptr);

    const auto onTransport = transport->getBounds().getCentre();
    const auto onRec = rec->getBounds().getCentre();

    for (int frame = 0; frame < 25 && ! peer->contains (onTransport, true); ++frame)
        wfg::test::pumpWindowMessages (20);

    //  A locked screen, or a session with no desktop: said, not failed (as the touches' case).
    if (! peer->contains (onTransport, true))
    {
        MESSAGE ("the test window never came under the point (a locked screen?): a real click not tried");
        editor.removeFromDesktop();
        return;
    }

    const auto click = [peer] (juce::Point<int> at)
    {
        const auto down = juce::ModifierKeys().withFlags (juce::ModifierKeys::leftButtonModifier);

        juce::ModifierKeys::currentModifiers = down;
        peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at.toFloat(), down,
                                juce::MouseInputSource::defaultPressure, juce::MouseInputSource::defaultOrientation,
                                juce::Time::currentTimeMillis());

        juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
        peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::mouse, at.toFloat(), juce::ModifierKeys(),
                                0.0f, juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis());

        wfg::test::pumpWindowMessages (20);
    };

    click (onTransport);
    CHECK (said == std::vector<std::string> { "play CUE00001" });

    click (onRec);
    CHECK (said == std::vector<std::string> { "play CUE00001", "arm CUE00001" });

    juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
    editor.removeFromDesktop();
}

TEST_CASE ("waveform: a pass that wrote another curve than the one drawn draws the first it wrote, and a listen says nothing (169)")
{
    /*  The author, 2026-11-29: "sends automation didn't draw the curves" -
        they were written, and the picture was still the level's. And since
        any playing of the flipped cue is a pass, one that ends with nothing
        armed was a listen: "nothing written" after each would be a remark on
        every audition. */
    std::vector<juce::String> notes;

    ui::WaveformEditorComponent::Actions actions;
    actions.say = [&notes] (const juce::String& sentence) { notes.push_back (sentence); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (1200, 240);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 30.0;
    reading.sendLanes = { { "SND00001", "Loin", {}, "MIX00001", 0.0, {}, "pan", 0.0 } };
    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.faders = { { "level", "Level", false, true, 0.0 },
                                  { "MIX00001", "Loin", true, true, -6.0, true, 0.0 } };
    editor.show (reading, nullptr);

    const auto picker = [&editor]
    {
        juce::String found;

        for (auto* button : buttonsUnder (editor))
            if (button->getTooltip().startsWith ("Which lane is drawn"))
                found = button->getButtonText();

        return found;
    };

    REQUIRE (picker().startsWith ("Level"));

    //  A pass that wrote the send's lane: the send's curve is the one drawn.
    reading.laneRecord.pass.tick = 400;
    reading.laneRecord.pass.cue = "CUE00001";
    reading.laneRecord.pass.how = "kept";
    reading.laneRecord.pass.points = 5;
    reading.laneRecord.pass.from = 2.0;
    reading.laneRecord.pass.to = 9.0;
    reading.laneRecord.pass.spans = true;
    reading.laneRecord.pass.lanes = { "Loin" };
    reading.laneRecord.pass.keys = { "MIX00001" };
    editor.show (reading, nullptr);

    CHECK (picker().startsWith ("Send to Loin"));
    REQUIRE (notes.size() == 1u);
    CHECK (notes.back().startsWith ("Autom.: Loin - 5 points"));
    CHECK (notes.back().endsWith ("Ctrl+Z takes it back"));

    //  One that wrote the lane already drawn leaves the picture alone.
    reading.laneRecord.pass.tick = 500;
    reading.laneRecord.pass.lanes = { "Level", "Loin" };
    reading.laneRecord.pass.keys = { "level", "MIX00001" };
    editor.show (reading, nullptr);
    CHECK (picker().startsWith ("Send to Loin"));

    //  And one that wrote the level only goes back to it.
    reading.laneRecord.pass.tick = 600;
    reading.laneRecord.pass.lanes = { "Level" };
    reading.laneRecord.pass.keys = { "level" };
    editor.show (reading, nullptr);
    CHECK (picker().startsWith ("Level"));
    CHECK (notes.size() == 3u);

    //  A REC lit and no fader touched: said, that is the surprise.
    reading.laneRecord.pass = {};
    reading.laneRecord.pass.tick = 700;
    reading.laneRecord.pass.cue = "CUE00001";
    reading.laneRecord.pass.how = "untouched";
    editor.show (reading, nullptr);
    REQUIRE (notes.size() == 4u);
    CHECK (notes.back().startsWith ("Autom.: nothing written"));

    //  Nothing armed: the cue was listened to, and nothing is said.
    reading.laneRecord.faders[1].armed = false;
    reading.laneRecord.pass.tick = 800;
    editor.show (reading, nullptr);
    CHECK (notes.size() == 4u);
}

TEST_CASE ("waveform: a pass follows the playhead at a readable scale, and its end frames what it wrote and says so, once")
{
    /*  Namespace draft §30, item 3, and §30.4. A 647-second file drawn whole is
        a pixel and a half a second: the author's ride was a smudge at the
        playhead, and its points appeared only at the stop, somewhere off the
        picture. While this cue's lane records the window follows the playhead
        no wider than a minute (RG); when the pass has ended, what it wrote is
        framed and said - and a pass that wrote nothing says why. */
    std::vector<juce::String> notes;

    ui::WaveformEditorComponent::Actions actions;
    actions.say = [&notes] (const juce::String& sentence) { notes.push_back (sentence); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (1000, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "Danse";
    reading.cueKind = "media";
    reading.file = "danse.wav";
    reading.fileLength = 647.0;

    //  A pass that ended before this editor opened is not said.
    reading.laneRecord.pass.tick = 50;
    reading.laneRecord.pass.cue = "CUE00001";
    reading.laneRecord.pass.how = "untouched";
    editor.show (reading, nullptr);
    CHECK (notes.empty());

    /*  How many pixels thirty seconds is: about 45 with the whole file drawn,
        about half the bar at a minute across. */
    const auto thirty = [&editor]
    {
        return editor.pointPosition ({ 30.0, 0.0 }).x - editor.pointPosition ({ 0.0, 0.0 }).x;
    };

    CHECK (thirty() < 80.0f);

    //  RECORDING: the view follows, a minute across.
    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.recording = true;
    reading.laneRecord.faders = { { "level", "Level", true, true, 0.0 } };
    reading.running = true;
    reading.runId = "RN000001";

    for (int pass = 0; pass < 20; ++pass)
    {
        reading.position = 12.0 + 0.5 * pass;
        reading.laneRecord.faders[0].rideDb = -3.0 - 0.25 * pass;
        editor.show (reading, nullptr);
    }

    CHECK (thirty() > 200.0f);

    //  And the playhead on the picture: between its edges.
    const auto head = editor.pointPosition ({ reading.position, 0.0 }).x;
    CHECK (head > editor.pointPosition ({ 0.0, 0.0 }).x);
    CHECK (head < 1000.0f);
    CHECK (notes.empty());

    //  THE PASS ENDS: what it wrote framed and said.
    reading.laneRecord = {};
    reading.running = false;
    reading.laneRecord.pass.tick = 900;
    reading.laneRecord.pass.cue = "CUE00001";
    reading.laneRecord.pass.how = "kept";
    reading.laneRecord.pass.points = 7;
    reading.laneRecord.pass.from = 12.0;
    reading.laneRecord.pass.to = 21.5;
    reading.laneRecord.pass.spans = true;
    editor.show (reading, nullptr);

    REQUIRE (notes.size() == 1u);
    CHECK (notes.back() == juce::String::fromUTF8 ("Autom.: 7 points, 12.0\xe2\x80\x93" "21.5 s - Ctrl+Z takes it back"));

    //  Framed: the stretch spans most of the bar, both its ends on the picture.
    const auto from = editor.pointPosition ({ 12.0, 0.0 }).x;
    const auto to = editor.pointPosition ({ 21.5, 0.0 }).x;
    CHECK (from > 0.0f);
    CHECK (to < 1000.0f);
    CHECK (to - from > 300.0f);

    //  Said once: the next pass of the window says nothing more.
    editor.show (reading, nullptr);
    CHECK (notes.size() == 1u);

    //  A pass on another cue is that cue's to say.
    reading.laneRecord.pass.tick = 950;
    reading.laneRecord.pass.cue = "CUE00002";
    editor.show (reading, nullptr);
    CHECK (notes.size() == 1u);

    //  A pass that wrote nothing, a REC lit, says why.
    reading.laneRecord.cue = "CUE00001";
    reading.laneRecord.flipped = true;
    reading.laneRecord.faders = { { "level", "Level", true, true, 0.0 } };
    reading.laneRecord.pass.tick = 990;
    reading.laneRecord.pass.cue = "CUE00001";
    reading.laneRecord.pass.how = "untouched";
    reading.laneRecord.pass.spans = false;
    editor.show (reading, nullptr);

    REQUIRE (notes.size() == 2u);
    CHECK (notes.back().startsWith ("Autom.: nothing written"));
}

TEST_CASE ("range table: every slice shows its times, and the arrow gives the next one this length")
{
    /*  The author, 2026-09-21: "With the in out times for all slices
        (including if there's a single slice). It would be great to be able
        copy a duration from one slice to the next so the next out point is at
        the same time from the previous. Also show the repeat and
        infinite/number of repeats."

        The arithmetic is asserted in ClientTests, with no window; what is
        checked here is that the buttons are wired to it and that the table
        builds and draws at all - a construction fault in a component shows as
        a stack here rather than as an empty panel on the night. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::RangeTableComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value)
    { written.emplace_back (address, value); };

    std::string made;
    actions.createRange = [&] (const std::string& cueId, double, double) { made = cueId; };

    std::string dropped;
    actions.removeRange = [&] (const std::string& id) { dropped = id; };

    ui::RangeTableComponent table (model::Theme {}, actions);
    table.setSize (table.wantedWidth(), 160);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 30.0;

    /*  ONE SLICE FIRST, which is the case the author called out: with a single
        range there is no join to drag and the table is the only place its two
        times are legible. */
    reading.ranges = { { "RNG00001", "verse", 1.0, 4.0, 1, 0 } };
    table.show (reading);

    juce::Image canvas (juce::Image::ARGB, table.getWidth(), 160, true);
    {
        juce::Graphics g (canvas);
        table.paintEntireComponent (g, true);
    }

    /*  The one row has an arrow, and with no next range it MAKES one (namespace
        draft §173, the author's, 2026-12-19): from its out-point, the same length. */
    auto* arrow = buttonTipped (table, "Add a range after this one");
    REQUIRE (arrow != nullptr);
    CHECK (arrow->isEnabled());
    arrow->onClick();
    CHECK (made == "CUE00001");
    CHECK (written.empty());
    made.clear();

    //  A second range, and the shape of the table changes with it.
    reading.ranges.push_back ({ "RNG00002", "chorus", 4.0, 20.0, 0, 1 });
    table.show (reading);

    arrow = buttonTipped (table, "Give the next range");
    REQUIRE (arrow != nullptr);
    CHECK (arrow->isEnabled());

    arrow->onClick();

    /*  ONE WRITE, ON THE NEXT RANGE'S OUT-POINT: 4.0 + (4.0 - 1.0). Its
        in-point is untouched, so the join with the first range survives. */
    REQUIRE (written.size() == 1);
    CHECK (written[0].first == "/godot/range/RNG00002/out");
    CHECK (written[0].second == "7");

    //  The cross removes the range it sits on, and the plus makes one on this cue.
    if (auto* cross = buttonTipped (table, "Removes this range"); cross != nullptr)
    {
        cross->onClick();
        CHECK (dropped == "RNG00001");
    }

    if (auto* plus = buttonTipped (table, "Adds a range"); plus != nullptr)
    {
        plus->onClick();
        CHECK (made == "CUE00001");
    }

    /*  AND THE REPEATS. The second range is set to for ever (nought), so its
        toggle is on; turning it off writes a number instead of a word, which
        is the one thing a bare box could never have said. */
    std::vector<juce::ToggleButton*> toggles;

    //  The repeats' toggles - not the ping-pong ones beside them (§41), which say so in their tooltip.
    for (auto* button : buttonsUnder (table))
        if (auto* toggle = dynamic_cast<juce::ToggleButton*> (button);
            toggle != nullptr && ! toggle->getTooltip().startsWith ("Ping-pong"))
            toggles.push_back (toggle);

    REQUIRE (toggles.size() == 2);
    CHECK_FALSE (toggles[0]->getToggleState());   // the first plays once
    CHECK (toggles[1]->getToggleState());         // the second goes round for ever

    written.clear();
    toggles[1]->setToggleState (false, juce::sendNotificationSync);

    REQUIRE_FALSE (written.empty());
    CHECK (written.back().first == "/godot/range/RNG00002/loops");
    CHECK (written.back().second != "0");
}

TEST_CASE ("range table: when the last out point stops short of the file's end, a button under the list makes the rest a range (§54)")
{
    /*  The author, 2026-10-10: "Sometimes when working on loops the end of the
        media becomes unaccessible ... a button at the end of the list if the
        end marker is not at the end to make a new section from the position of
        the end until the end of the media file". Up only while there is a rest
        to give back, saying its span, and a press is one range.create from the
        furthest out point - in file order, not list order - to the end. */
    struct Made
    {
        std::string cue;
        double in = -1.0, out = -1.0;
    };

    std::vector<Made> made;

    ui::RangeTableComponent::Actions actions;
    actions.createRange = [&] (const std::string& cueId, double in, double out) { made.push_back ({ cueId, in, out }); };

    ui::RangeTableComponent table (model::Theme {}, actions);
    table.setSize (table.wantedWidth(), 200);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 30.0;

    auto& rest = table.restButton();

    //  NO RANGES: the whole file plays, and its standing row says so - nothing to give back.
    table.show (reading);
    CHECK_FALSE (rest.isVisible());

    /*  TWO RANGES, the loop listed first and ending at 20, the intro listed
        second and ending at 8: the rest starts at 20, the furthest out point. */
    reading.ranges = { { "RNG00001", "loop", 8.0, 20.0, 0, false, 0 }, { "RNG00002", "intro", 0.0, 8.0, 1, false, 1 } };
    table.show (reading);

    REQUIRE (rest.isVisible());
    CHECK (rest.getButtonText().contains ("20"));
    CHECK (rest.getButtonText().contains ("end of the file"));
    CHECK (rest.getBottom() <= table.getHeight());
    CHECK (rest.getWidth() > 200);

    rest.onClick();

    REQUIRE (made.size() == 1u);
    CHECK (made[0].cue == "CUE00001");
    CHECK (made[0].in == doctest::Approx (20.0));
    CHECK (made[0].out == doctest::Approx (30.0));

    //  The out point dragged further on: the button follows it, with no rebuild of the list.
    reading.ranges[0].out = 25.0;
    table.show (reading);
    REQUIRE (rest.isVisible());
    CHECK (rest.getButtonText().contains ("25"));

    //  With WFG_SNAPSHOT_DIR set, range-table-rest.png.
    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto snapshot = table.createComponentSnapshot (table.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("range-table-rest.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (snapshot, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }

    //  THE RANGE MADE: the material is spoken for to the end, and the button goes.
    reading.ranges.push_back ({ "RNG00003", "tail", 25.0, 30.0, 1, false, 2 });
    table.show (reading);
    CHECK_FALSE (rest.isVisible());
}

TEST_CASE ("range table: a cue with no ranges shows the whole file, and looping it makes the range")
{
    /*  The author, 2026-09-30: "Could we have the complete range already there
        by default. It makes looping a media much easier this way." */
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::tuple<std::string, double, double>> made;

    ui::RangeTableComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value)
    { written.emplace_back (address, value); };
    actions.createRange = [&] (const std::string& cueId, double in, double out)
    { made.emplace_back (cueId, in, out); };

    ui::RangeTableComponent table (model::Theme {}, actions);
    table.setSize (table.wantedWidth(), 160);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 30.0;
    table.show (reading);

    //  One row, the whole file, and nothing written just for showing it.
    std::vector<juce::ToggleButton*> toggles;

    //  The repeats' toggles - not the ping-pong ones beside them (§41), which say so in their tooltip.
    for (auto* button : buttonsUnder (table))
        if (auto* toggle = dynamic_cast<juce::ToggleButton*> (button);
            toggle != nullptr && ! toggle->getTooltip().startsWith ("Ping-pong"))
            toggles.push_back (toggle);

    REQUIRE (toggles.size() == 1);
    CHECK_FALSE (toggles[0]->getToggleState());
    CHECK (made.empty());
    CHECK (written.empty());

    //  For ever, ticked: the range over the whole file first, and nothing on it yet.
    toggles[0]->setToggleState (true, juce::sendNotificationSync);

    REQUIRE (made.size() == 1);
    CHECK (std::get<0> (made[0]) == "CUE00001");
    CHECK (std::get<1> (made[0]) == doctest::Approx (0.0));
    CHECK (std::get<2> (made[0]) == doctest::Approx (30.0));
    CHECK (written.empty());

    //  The tree has the range: the change lands on it, once.
    reading.ranges = { { "RNG00001", "", 0.0, 30.0, 1, 0 } };
    table.show (reading);

    REQUIRE (written.size() == 1);
    CHECK (written[0].first == "/godot/range/RNG00001/loops");
    CHECK (written[0].second == "0");

    table.show (reading);
    CHECK (written.size() == 1);

    //  A file whose length is not known yet has no whole to show.
    model::FootReading unknown = reading;
    unknown.ranges.clear();
    unknown.fileLength = 0.0;
    table.show (unknown);

    //  The plus in the head, and no row - nor the rest-of-the-file button, there being no range (§54).
    const auto showing = buttonsUnder (table);
    CHECK (std::count_if (showing.begin(), showing.end(), [] (juce::Button* button) { return button->isVisible(); }) == 1);
}

TEST_CASE ("waveform: a cue with no ranges has the whole file's edges on the bar, and a drag of one makes the range")
{
    /*  The author, 2026-11-20: "When a cue is created and I try to edit the in
        and out points from the timeline, I first have to add a single complete
        range and then start editing the in and out points. Could we make this
        range by default". The table's standing row, on the bar. */
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::tuple<std::string, double, double>> made;

    ui::WaveformEditorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value)
    { written.emplace_back (address, value); };
    actions.createRange = [&] (const std::string& cueId, double in, double out)
    { made.emplace_back (cueId, in, out); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setSize (900, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 10.0;
    editor.show (reading, nullptr);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto mouse = [&] (juce::Point<float> at, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, juce::ModifierKeys { juce::ModifierKeys::leftButtonModifier },
                                 juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                                 &editor, &editor, now, at, now, 1, dragged);
    };

    //  The middle of the bar, between the sections' bands at the top and the foot.
    const auto y = static_cast<float> (editor.barBounds().getCentreY());
    const auto xOf = [&] (double seconds) { return editor.pointPosition ({ seconds, 0.0 }).x; };

    //  THE OUT POINT, at the end of the file, pulled to seven seconds - drawn, nothing sent yet.
    editor.mouseDown (mouse ({ xOf (10.0) - 1.0f, y }, false));
    editor.mouseDrag (mouse ({ xOf (8.5), y }, true));
    editor.mouseDrag (mouse ({ xOf (7.0), y }, true));

    CHECK (made.empty());
    CHECK (written.empty());
    REQUIRE (editor.heldEdge().has_value());
    CHECK (*editor.heldEdge() == doctest::Approx (7.0).epsilon (0.02));

    //  LET GO: one range, from the top to where the hand left it, and no write beside it.
    editor.mouseUp (mouse ({ xOf (7.0), y }, true));

    REQUIRE (made.size() == 1u);
    CHECK (std::get<0> (made[0]) == "CUE00001");
    CHECK (std::get<1> (made[0]) == doctest::Approx (0.0));
    CHECK (std::get<2> (made[0]) == doctest::Approx (7.0).epsilon (0.02));
    CHECK (written.empty());

    //  The tree has it: from now the edges are that range's and a drag writes to it.
    reading.ranges = { { "RNG00001", "", 0.0, std::get<2> (made[0]), 1, 0 } };
    editor.show (reading, nullptr);

    editor.mouseDown (mouse ({ xOf (0.0) + 1.0f, y }, false));
    editor.mouseDrag (mouse ({ xOf (2.0), y }, true));
    editor.mouseUp (mouse ({ xOf (2.0), y }, true));

    CHECK (made.size() == 1u);
    REQUIRE_FALSE (written.empty());
    CHECK (written.back().first == "/godot/range/RNG00001/in");

    //  A PRESS ON AN EDGE THAT MOVES NOTHING makes nothing.
    made.clear();
    reading.subject.objectId = "CUE00002";
    reading.ranges.clear();
    editor.show (reading, nullptr);

    editor.mouseDown (mouse ({ xOf (0.0) + 1.0f, y }, false));
    editor.mouseUp (mouse ({ xOf (0.0) + 1.0f, y }, false));
    CHECK (made.empty());
}

TEST_CASE ("inspector: an opener is a button that asks the window to open the panel, not a field")
{
    /*  The author, 2026-09-21: "the controls to show the waveform, the send
        levels, the EQ, the group timeline were in the inspector. No hunting in
        the menus." */
    std::vector<std::pair<std::string, std::string>> written;
    std::pair<std::string, std::string> opened;

    ui::InspectorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text)
    { written.emplace_back (address, text); };

    actions.openPanel = [&] (const std::string& cueId, const std::string& subject)
    { opened = { cueId, subject }; };

    ui::InspectorComponent inspector (model::Theme {}, actions);
    inspector.setSize (320, 400);

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "The bed";
    inspection.kind = "media";
    inspection.count = 1;

    //  Since 2026-09-30 a bar at the head of the panel, not rows among the fields.
    inspection.panels = model::openersFor ("media", "CUE00001");
    REQUIRE_FALSE (inspection.panels.empty());

    inspector.show (inspection);

    juce::Image canvas (juce::Image::ARGB, 320, 400, true);
    {
        juce::Graphics g (canvas);
        inspector.paintEntireComponent (g, true);
    }

    auto* door = buttonTipped (inspector, "Opens at the foot");
    REQUIRE (door != nullptr);

    //  It says what it opens, rather than a bare "Open" beside a label.
    CHECK (door->getButtonText().containsIgnoreCase ("waveform"));

    door->onClick();

    CHECK (opened.first == "CUE00001");
    CHECK (opened.second == "waveform");

    //  And it is a door, not a decision: nothing was written.
    CHECK (written.empty());

    /*  LIT WHILE ITS PANEL IS OPEN ON THIS CUE, and only then (author,
        2026-09-30: the toggles "at the top"): the window says what the foot
        shows, and the button for it stays pressed. */
    CHECK_FALSE (door->getToggleState());
    inspector.showFoot ("waveform", "CUE00001");
    CHECK (door->getToggleState());
    inspector.showFoot ("waveform", "CUE00002");
    CHECK_FALSE (door->getToggleState());
    inspector.showFoot ("eq", "CUE00001");
    CHECK_FALSE (door->getToggleState());

    auto* eq = buttonTipped (inspector, "Opens at the foot of the window, on this cue: EQ");
    REQUIRE (eq != nullptr);
    CHECK (eq->getToggleState());
    inspector.showFoot ({}, {});
    CHECK_FALSE (eq->getToggleState());
}

TEST_CASE ("inspector: a path's cue number is typed into its box - the rest of the address kept - or picked; a plain path menu takes no typing")
{
    /*  The author, 2026-10-25: "Could the cue number be entered from the
        keyboard instead of picking an item out of 200 in a drop down menu?
        ... The other drop down menus are fine." (namespace draft §114) */
    std::vector<std::pair<std::string, std::string>> written;

    ui::InspectorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text)
    { written.emplace_back (address, text); };

    ui::InspectorComponent inspector (model::Theme {}, actions);
    inspector.setSize (320, 300);

    const std::string opens = " \xe2\x80\xba";

    model::Field lists;
    lists.address = "/godot/cue/CUE00001/address";
    lists.name = "path2";
    lists.label = "path 2";
    lists.typeTags = "s";
    lists.value = "/eos/cue/1/fire";
    lists.writable = true;
    lists.control = model::Control::pathRef;
    lists.choices = { { "/eos/cue/1", "1" + opens }, { "/eos/cue/fire", "fire" }, { "/eos/cue/1/fire", "[current]" + opens } };

    model::Field cue = lists;
    cue.name = "path3";
    cue.label = "path 3";
    cue.value = "/eos/cue/3/fire";
    cue.choices = { { "/eos/cue/1/fire", "1" + opens }, { "/eos/cue/3/fire", "3" + opens } };
    cue.typable = true;
    cue.typedBefore = "/eos/cue";
    cue.typedAfter = "/fire";

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "Lights";
    inspection.kind = "osc";
    inspection.count = 1;
    inspection.blocks.push_back ({ "what it does", { lists, cue } });
    inspector.show (inspection);

    std::vector<juce::ComboBox*> menus;

    std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
    {
        for (auto* child : at.getChildren())
        {
            if (auto* box = dynamic_cast<juce::ComboBox*> (child))
                menus.push_back (box);

            walk (*child);
        }
    };

    walk (inspector);
    REQUIRE (menus.size() == 2u);

    auto* listMenu = menus[0];
    auto* cueMenu = menus[1];
    CHECK_FALSE (listMenu->isTextEditable());
    CHECK (cueMenu->isTextEditable());
    CHECK (cueMenu->getText() == juce::String::fromUTF8 (("3" + opens).c_str()));

    //  Typed: between the list and the rest.
    cueMenu->setText ("98.1", juce::sendNotificationSync);
    REQUIRE (written.size() == 1u);
    CHECK (written[0].first == "/godot/cue/CUE00001/address");
    CHECK (written[0].second == "/eos/cue/98.1/fire");

    //  The menu's own arrow left on, and spaces around, are not part of it.
    cueMenu->setText (juce::String::fromUTF8 ((" 98.2" + opens).c_str()), juce::sendNotificationSync);
    REQUIRE (written.size() == 2u);
    CHECK (written[1].second == "/eos/cue/98.2/fire");

    //  What cannot be one part of an address is not written.
    cueMenu->setText ("9/8", juce::sendNotificationSync);
    cueMenu->setText ("", juce::sendNotificationSync);
    CHECK (written.size() == 2u);

    //  And picked from its menu, as before.
    cueMenu->setSelectedItemIndex (0, juce::sendNotificationSync);
    REQUIRE (written.size() == 3u);
    CHECK (written[2].second == "/eos/cue/1/fire");
}

TEST_CASE ("inspector: a fade's custom shape is a drawing - a click adds a point, a double-click takes it off, each written as the row's text (namespace draft 158)")
{
    std::vector<std::pair<std::string, std::string>> written;

    ui::InspectorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

    const model::Theme theme {};        // kept by reference, and painted with
    ui::InspectorComponent inspector (theme, actions);
    inspector.setSize (340, 520);

    const auto row = [] (const char* name, const char* label, const char* value, model::Control control,
                         std::vector<std::pair<std::string, std::string>> choices = {})
    {
        model::Field field;
        field.address = std::string ("/godot/cue/CUE00001/") + name;
        field.name = name;
        field.label = label;
        field.value = value;
        field.writable = true;
        field.control = control;
        field.choices = choices;

        for (const auto& choice : choices)
            field.options.push_back (choice.first);

        return field;
    };

    const std::vector<std::pair<std::string, std::string>> shapes { { "linear", "Linear" }, { "sCurve", "S-curve" },
                                                                    { "parametric", "Parametric" }, { "custom", "Custom" } };
    auto falls = shapes;
    falls.insert (falls.begin(), { "same", "as it rises" });

    auto intensity = row ("curveIntensity", "intensity", "1", model::Control::text);
    intensity.applies = false;
    auto fallIntensity = row ("fallIntensity", "falling intensity", "1", model::Control::text);
    fallIntensity.applies = false;

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "fade Bed";
    inspection.kind = "fade";
    inspection.count = 1;
    inspection.blocks.push_back ({ "what it does", {
        row ("level", "level", "-40", model::Control::text),
        row ("curve", "shape", "custom", model::Control::choice, shapes),
        intensity,
        row ("curveShape", "drawn", "0.5 0.8", model::Control::shape),
        row ("fallCurve", "falling", "custom", model::Control::choice, falls),
        fallIntensity,
        row ("fallShape", "falling drawn", "0.5 0.4", model::Control::shape),
        row ("law", "law", "slider", model::Control::choice,
             { { "dB", "Decibels" }, { "slider", "Slider (QLab's)" }, { "gain", "Gain (QLab's Linear)" } }) } });
    inspector.show (inspection);

    std::vector<ui::FadeShapeDrawing*> drawings;

    std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
    {
        for (auto* child : at.getChildren())
        {
            if (auto* drawing = dynamic_cast<ui::FadeShapeDrawing*> (child))
                drawings.push_back (drawing);

            walk (*child);
        }
    };

    walk (inspector);
    REQUIRE (drawings.size() == 2u);
    REQUIRE (drawings[0]->getWidth() > 40);
    REQUIRE (drawings[0]->getHeight() > 40);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        juce::Image picture (juce::Image::ARGB, inspector.getWidth(), inspector.getHeight(), true);
        {
            juce::Graphics g (picture);
            inspector.paintEntireComponent (g, false);
        }

        const juce::File file { juce::File (dir).getChildFile ("fade-shape-inspector.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());
        CHECK (juce::PNGImageFormat().writeImageToStream (picture, out));
    }

    //  A click a quarter of the way along, low down, adds a point between the two ends; the row is written.
    auto& drawing = *drawings[0];
    const auto at = juce::Point<float> (drawing.getWidth() * 0.25f, drawing.getHeight() * 0.9f);
    const juce::MouseEvent down (juce::Desktop::getInstance().getMainMouseSource(), at, {}, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &drawing, &drawing, juce::Time::getCurrentTime(), at,
                                 juce::Time::getCurrentTime(), 1, false);
    drawing.mouseDown (down);
    drawing.mouseUp (down);

    REQUIRE (written.size() == 1u);
    CHECK (written[0].first == "/godot/cue/CUE00001/curveShape");
    const auto points = wfg::cue::readShapePoints (written[0].second);
    REQUIRE (points.has_value());
    REQUIRE (points->size() == 2u);
    CHECK (points->front().first < 0.3);
    CHECK (points->back() == std::pair<double, double> { 0.5, 0.8 });

    //  A double-click on it takes it off again.
    drawing.mouseDoubleClick (down);
    REQUIRE (written.size() == 2u);
    CHECK (written[1].second == "0.5 0.8");
}

TEST_CASE ("inspector: Doh!'s row on a cue is a menu of words that writes their keys")
{
    /*  The worded-choice commit path namespace draft §24.10 named owed (D5,
        2026-10-03). D1 gave the inspector a closed set the model puts in
        words - Doh!'s row on an OSC or a MIDI cue, "as the device (Meh)",
        "Undo(h)", "Meh" (the author's words, K7) - and the menu writes the
        KEYS the tree declares, `device`, `takeBack`, `leave`, by position,
        never the words a person reads. ClientTests pins the words; this pins
        the write. A net: written after D1 was built. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::InspectorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text)
    { written.emplace_back (address, text); };

    ui::InspectorComponent inspector (model::Theme {}, actions);
    inspector.setSize (320, 300);

    model::Field doh;
    doh.address = "/godot/cue/CUE00001/doh";
    doh.name = "doh";
    doh.label = "on Doh!";
    doh.typeTags = "s";
    doh.value = "device";
    doh.writable = true;
    doh.control = model::Control::choice;                  // as the model reads a closed set
    doh.options = { "device", "takeBack", "leave" };
    doh.choices = { { "device", "as the device (Meh)" }, { "takeBack", "Undo(h)" }, { "leave", "Meh" } };

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "Lights 12";
    inspection.kind = "osc";
    inspection.count = 1;
    inspection.blocks.push_back ({ "what it does", { doh } });
    inspector.show (inspection);

    juce::ComboBox* menu = nullptr;

    std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
    {
        for (auto* child : at.getChildren())
        {
            if (auto* box = dynamic_cast<juce::ComboBox*> (child); box != nullptr && menu == nullptr)
                menu = box;

            walk (*child);
        }
    };

    walk (inspector);
    REQUIRE (menu != nullptr);

    //  The words, in the model's order, and the cue's own word chosen.
    REQUIRE (menu->getNumItems() == 3);
    CHECK (menu->getItemText (0) == "as the device (Meh)");
    CHECK (menu->getItemText (1) == "Undo(h)");
    CHECK (menu->getItemText (2) == "Meh");
    CHECK (menu->getText() == "as the device (Meh)");
    CHECK (written.empty());

    //  "Meh" writes `leave`; "Undo(h)" writes `takeBack` - the keys, to the cue's row.
    menu->setSelectedItemIndex (2, juce::sendNotificationSync);
    REQUIRE (written.size() == 1u);
    CHECK (written[0].first == "/godot/cue/CUE00001/doh");
    CHECK (written[0].second == "leave");

    menu->setSelectedItemIndex (1, juce::sendNotificationSync);
    REQUIRE (written.size() == 2u);
    CHECK (written[1].second == "takeBack");

    //  And a reading that says `leave` shows "Meh" and writes nothing.
    inspection.blocks[0].fields[0].value = "leave";
    inspector.show (inspection);
    menu = nullptr;
    walk (inspector);
    REQUIRE (menu != nullptr);
    CHECK (menu->getText() == "Meh");
    CHECK (written.size() == 2u);
}

TEST_CASE ("inspector: every block is a drawer, and a drawer of rows that mean nothing here starts shut")
{
    /*  The author, 2026-09-30: "We can also make more drawers for things." */
    ui::InspectorComponent inspector (model::Theme {}, {});
    inspector.setSize (320, 600);

    const auto field = [] (std::string name, bool applies)
    {
        model::Field made;
        made.address = "/godot/cue/CUE00001/" + name;
        made.name = name;
        made.label = name;
        made.typeTags = "d";
        made.value = "0";
        made.writable = true;
        made.applies = applies;
        return made;
    };

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "The bed";
    inspection.kind = "media";
    inspection.count = 1;
    inspection.blocks.push_back ({ "what it does", { field ("level", true) } });
    inspection.blocks.push_back ({ "sampler", { field ("initialLevel", false), field ("releaseFade", false) } });
    inspector.show (inspection);

    const auto labelled = [&inspector] (const juce::String& word) -> juce::Label*
    {
        juce::Label* found = nullptr;

        std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
        {
            for (auto* child : at.getChildren())
            {
                if (auto* label = dynamic_cast<juce::Label*> (child); label != nullptr && found == nullptr)
                    if (label->getText() == word)
                        found = label;

                walk (*child);
            }
        };

        walk (inspector);
        return found;
    };

    //  A drawer's head is a thing with a tooltip saying what a press does to it.
    const auto headSaying = [&inspector] (const juce::String& tip) -> juce::Component*
    {
        juce::Component* found = nullptr;

        std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
        {
            for (auto* child : at.getChildren())
            {
                if (auto* tips = dynamic_cast<juce::SettableTooltipClient*> (child);
                      tips != nullptr && found == nullptr && dynamic_cast<juce::Button*> (child) == nullptr
                        && dynamic_cast<juce::Label*> (child) == nullptr && tips->getTooltip() == tip)
                    found = child;

                walk (*child);
            }
        };

        walk (inspector);
        return found;
    };

    auto* level = labelled ("level");
    auto* initial = labelled ("initialLevel");
    REQUIRE (level != nullptr);
    REQUIRE (initial != nullptr);

    //  What the cue does is open; the sampler's rows, greyed every one, start shut.
    CHECK (level->isVisible());
    CHECK_FALSE (initial->isVisible());

    //  Pressing the open head shuts it, and the next press opens it again.
    auto* open = headSaying ("Shuts this drawer");
    REQUIRE (open != nullptr);
    inspector.pressedOn (open);
    CHECK_FALSE (level->isVisible());

    inspector.pressedOn (open);
    CHECK (level->isVisible());

    //  A shut drawer opened by hand stays open, greyed or not.
    auto* shut = headSaying ("Opens this drawer");
    REQUIRE (shut != nullptr);
    inspector.pressedOn (shut);
    CHECK (initial->isVisible());

    inspector.show (inspection);
    CHECK (initial->isVisible());
}

TEST_CASE ("inspector: a press on a number puts it on the master dial, and its line wears the dial")
{
    /*  The author, 2026-09-26: "Can selecting a parameter in the inspector or
        foot panel on-screen via mouse or touch assign it to the master rotary
        encoder on the D700?" - any click or touch. */
    std::vector<std::string> dialed;

    ui::InspectorComponent::Actions actions;
    actions.dial = [&] (const std::string& address) { dialed.push_back (address); };

    ui::InspectorComponent inspector (model::Theme {}, actions);
    inspector.setSize (320, 200);

    const auto field = [] (std::string name, std::string tags, std::string value, std::string unit)
    {
        model::Field made;
        made.address = "/godot/cue/CUE00001/" + name;
        made.name = name;
        made.label = name;
        made.typeTags = std::move (tags);
        made.value = std::move (value);
        made.unit = std::move (unit);
        made.writable = true;
        return made;
    };

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "The bed";
    inspection.kind = "media";
    inspection.count = 1;
    inspection.blocks.push_back ({ "what it is", { field ("name", "s", "The bed", "") } });
    inspection.blocks.push_back ({ "what it does", { field ("level", "d", "-6", "dB"),
                                                     field ("preWait", "d", "0.5", "s") } });
    inspector.show (inspection);

    const auto labelSaying = [&inspector] (const juce::String& word) -> juce::Label*
    {
        juce::Label* found = nullptr;

        std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
        {
            for (auto* child : at.getChildren())
            {
                if (auto* label = dynamic_cast<juce::Label*> (child))
                    if (label->getText().endsWith (word) && found == nullptr)
                        found = label;

                walk (*child);
            }
        };

        walk (inspector);
        return found;
    };

    auto* levelName = labelSaying ("level");
    auto* nameName = labelSaying ("name");
    REQUIRE (levelName != nullptr);
    REQUIRE (nameName != nullptr);

    //  A press on a number's name sends its address; on a word, nothing.
    inspector.pressedOn (levelName);
    inspector.pressedOn (nameName);
    CHECK (dialed == std::vector<std::string> { "/godot/cue/CUE00001/level" });

    //  The tree says the dial is on it: the dial before its name.
    inspector.showDial ("/godot/cue/CUE00001/level");
    CHECK (levelName->getText().startsWith (juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x89"))));
    CHECK_FALSE (nameName->getText().startsWith (juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x89"))));

    //  And a poll of the same values keeps it.
    inspector.show (inspection);
    CHECK (levelName->getText().startsWith (juce::String (juce::CharPointer_UTF8 ("\xe2\x97\x89"))));

    inspector.showDial ({});
    CHECK (levelName->getText() == "level");

    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isNotEmpty())
    {
        inspector.showDial ("/godot/cue/CUE00001/level");

        const auto picture = inspector.createComponentSnapshot (inspector.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("inspector-dial.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
    }
}

TEST_CASE ("inspector: the wheel over a number turns it by the dial's law, and over a word scrolls")
{
    /*  The author, 2026-10-16: "Mouse wheel can also be used for hover-dial
        adjustments" (namespace draft §74, AQP). A mouse's notch is a quarter
        in JUCE's units. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::InspectorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

    ui::InspectorComponent inspector (model::Theme {}, actions);
    inspector.setSize (320, 200);

    const auto field = [] (std::string name, std::string tags, std::string value, std::string unit,
                           double low, double high)
    {
        model::Field made;
        made.address = "/godot/cue/CUE00001/" + name;
        made.name = name;
        made.label = name;
        made.typeTags = std::move (tags);
        made.value = std::move (value);
        made.unit = std::move (unit);
        made.writable = true;
        made.hasMinimum = made.hasMaximum = true;
        made.minimum = low;
        made.maximum = high;
        return made;
    };

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "The bed";
    inspection.kind = "media";
    inspection.count = 1;
    inspection.blocks.push_back ({ "what it is", { field ("name", "s", "The bed", "", 0.0, 0.0) } });
    inspection.blocks.push_back ({ "what it does", { field ("preWait", "d", "0.5", "s", 0.0, 3600.0),
                                                     field ("rounds", "i", "3", "", 0.0, 1000.0) } });
    inspector.show (inspection);

    const auto boxSaying = [&inspector] (const juce::String& word) -> juce::Label*
    {
        juce::Label* found = nullptr;

        std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
        {
            for (auto* child : at.getChildren())
            {
                if (auto* label = dynamic_cast<juce::Label*> (child))
                    if (label->getText() == word && found == nullptr)
                        found = label;

                walk (*child);
            }
        };

        walk (inspector);
        return found;
    };

    auto* wait = boxSaying ("0.5");
    auto* name = boxSaying ("The bed");
    REQUIRE (wait != nullptr);
    REQUIRE (name != nullptr);

    //  A notch up: a tenth of a second, as the dial turns a time.
    CHECK (inspector.wheeledOn (wait, 0.25f, false));
    REQUIRE (written.size() == 1);
    CHECK (written.back() == std::pair<std::string, std::string> { "/godot/cue/CUE00001/preWait", "0.6" });

    //  The next notch builds on the last one before the poll brings it back.
    CHECK (inspector.wheeledOn (wait, 0.25f, false));
    REQUIRE (written.size() == 2);
    CHECK (written.back().second == "0.7");

    //  A touchpad's trickle: kept, and sent once it makes a notch.
    CHECK (inspector.wheeledOn (wait, 0.1f, false));
    CHECK (written.size() == 2);
    CHECK (inspector.wheeledOn (wait, 0.15f, false));
    REQUIRE (written.size() == 3);
    CHECK (written.back().second == "0.8");

    //  Shift: a tenth of a notch.
    CHECK (inspector.wheeledOn (wait, -0.25f, true));
    REQUIRE (written.size() == 4);
    CHECK (written.back().second == "0.79");

    //  A whole number by one.
    auto* rounds = boxSaying ("3");
    REQUIRE (rounds != nullptr);
    CHECK (inspector.wheeledOn (rounds, 0.25f, false));
    REQUIRE (written.size() == 5);
    CHECK (written.back() == std::pair<std::string, std::string> { "/godot/cue/CUE00001/rounds", "4" });

    //  A word is not turned, and the panel scrolls.
    CHECK_FALSE (inspector.wheeledOn (name, 0.25f, false));
    CHECK (written.size() == 5);

    /*  ONLY A NUMBER THE POINTER WAS PUT ON TURNS (the author, 2026-12-17).
        The panel scrolled long enough ago that the latch has let go - a
        scroll read a notch at a time - and the box now under the pointer
        came there by scrolling: it scrolls on, a jitter of the hand too. */
    const juce::Point<float> still { 400.0f, 300.0f };
    inspector.scrolledUnder (still, juce::Time::getMillisecondCounterHiRes() - 10000.0);
    CHECK_FALSE (inspector.wheeledOn (wait, 0.25f, false, still));
    CHECK_FALSE (inspector.wheeledOn (wait, 0.25f, false, still + juce::Point<float> { 0.0f, 2.0f }));
    CHECK (written.size() == 5);

    //  The pointer moved onto it: the wheel is the box's again.
    CHECK (inspector.wheeledOn (wait, 0.25f, false, still + juce::Point<float> { 12.0f, 0.0f }));
    REQUIRE (written.size() == 6);
    CHECK (written.back() == std::pair<std::string, std::string> { "/godot/cue/CUE00001/preWait", "0.6" });

    //  And once it has moved, coming back to the spot is a choice too.
    CHECK (inspector.wheeledOn (wait, 0.25f, false, still));
    REQUIRE (written.size() == 7);
    CHECK (written.back().second == "0.7");

    //  Within the latch it scrolls whatever the pointer did.
    inspector.scrolledUnder (still, juce::Time::getMillisecondCounterHiRes());
    CHECK_FALSE (inspector.wheeledOn (wait, 0.25f, false, still + juce::Point<float> { 40.0f, 0.0f }));
    CHECK (written.size() == 7);
}

TEST_CASE ("send mixer: a strip per mix channel, and raising a silent one makes the send first")
{
    /*  The author, 2026-09-22: "there is a general level for the file and a
        send level for each mix channel. The fades operate as a DCA on top of
        this." The master strip is `media/level` and nothing new - which is
        what makes that sentence true rather than approximately true. */
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::pair<std::string, std::string>> made;
    std::vector<double> madeAt;

    ui::SendMixerComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text)
    { written.emplace_back (address, text); };

    actions.createSend = [&] (const std::string& cueId, const std::string& busId, double level)
    {
        made.emplace_back (cueId, busId);
        madeAt.push_back (level);
    };

    ui::SendMixerComponent mixer (model::Theme {}, actions);
    mixer.setSize (420, 180);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::sends, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.cueLevel = -3.0;

    model::SendStrip reverb;
    reverb.busId = "BUS00001";
    reverb.name = "Reverb";
    reverb.widthWord = "Stereo";
    reverb.channelWord = "5-6";

    model::SendStrip foldback;
    foldback.busId = "BUS00002";
    foldback.name = "Foldback";
    foldback.widthWord = "Stereo";
    foldback.channelWord = "7-8";
    foldback.sendId = "SND00001";
    foldback.levelDb = -6.0;

    reading.sends = { reverb, foldback };

    mixer.show (reading);

    juce::Image canvas (juce::Image::ARGB, 420, 180, true);
    {
        juce::Graphics g (canvas);
        mixer.paintEntireComponent (g, true);
    }

    /*  ONE CROSS PER SEND THAT EXISTS, and none for the mix the cue does not
        feed yet: the asymmetry shows as the cross appearing rather than as a
        fader that will not move. */
    std::vector<juce::Button*> crosses, switches;

    for (auto* button : buttonsUnder (mixer))
        (button->getButtonText() == "x" ? crosses : switches).push_back (button);

    CHECK (crosses.size() == 1);

    /*  AND ONE SWITCH PER SEND (2026-09-25), on, beside its cross: off keeps
        the level and takes the send out of the mix. */
    REQUIRE (switches.size() == 1);
    CHECK (switches[0]->getToggleState());

    /*  THE VALUE BOXES, which are also how this test moves a fader. Typing a
        number is the same gesture as dragging one - both end in
        `levelWanted` - and it is the one a test can make without inventing a
        mouse event, which is how every other case in this file works. */
    std::vector<juce::Label*> boxes;

    for (auto* child : mixer.getChildren())
        for (auto* inner : child->getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (inner))
                boxes.push_back (label);

    REQUIRE (boxes.size() == 3);        // the master, and one per mix channel

    SUBCASE ("the numbers are drawn, because a fader's position is not enough")
    {
        /*  4.8: colour is never the sole carrier of information, and a strip
            read across a booth at a glance is read by its number. */
        CHECK (boxes[0]->getText() == "-3");
        CHECK (boxes[1]->getText() == "-inf");
        CHECK (boxes[2]->getText() == "-6");
    }

    SUBCASE ("raising a strip with no send behind it makes the send before the level")
    {
        /*  The document holds a `Send` only where somebody set one, so the
            first move of a silent fader is two writes - and the level cannot
            go out first, because the address it would be written to does not
            exist yet. */
        boxes[1]->setText ("0", juce::sendNotificationSync);

        REQUIRE (made.size() == 1);
        CHECK (made[0].first == "CUE00001");
        CHECK (made[0].second == "BUS00001");

        /*  AND IT IS MADE AT THE LEVEL ASKED FOR (2026-09-25): born at the
            row's default of nought and set a round trip later, the voice
            climbed towards unity in between - the author heard it. */
        REQUIRE (madeAt.size() == 1);
        CHECK (madeAt[0] == doctest::Approx (0.0));

        //  And nothing was written to an address that is not there yet.
        CHECK (written.empty());

        /*  THEN THE LEVEL, once the tree has the object in it. The reading
            comes back with the send present, and the level the hand asked for
            goes out addressed to it. */
        reading.sends[0].sendId = "SND00002";
        mixer.show (reading);

        REQUIRE (written.size() == 1);
        CHECK (written[0].first == "/godot/send/SND00002/level");
        CHECK (written[0].second == "0");
    }

    SUBCASE ("a send that is already there is written straight to")
    {
        boxes[2]->setText ("-12", juce::sendNotificationSync);

        REQUIRE (written.size() == 1);
        CHECK (written[0].first == "/godot/send/SND00001/level");
        CHECK (written[0].second == "-12");
        CHECK (made.empty());
    }

    SUBCASE ("a level is read the way it is typed, and a word writes nothing")
    {
        /*  "-6,5 dB" is what a French hand types into a box that showed -6;
            "full" has no number in it, and writing nought for it would be
            full level. */
        boxes[2]->setText ("-6,5 dB", juce::sendNotificationSync);
        boxes[2]->setText ("full", juce::sendNotificationSync);

        REQUIRE (written.size() == 1);
        CHECK (written[0].first == "/godot/send/SND00001/level");
        CHECK (written[0].second == "-6.5");
    }

    SUBCASE ("and the master writes the cue's own level, which is the DCA")
    {
        boxes[0]->setText ("0", juce::sendNotificationSync);

        REQUIRE (written.size() == 1);
        CHECK (written[0].first == "/godot/cue/CUE00001/level");
        CHECK (written[0].second == "0");
        CHECK (made.empty());
    }

    SUBCASE ("and a show with no mix channels says so rather than drawing an empty desk")
    {
        reading.sends.clear();
        reading.notice = "This show declares no mix channels yet.";
        mixer.show (reading);

        CHECK (buttonsUnder (mixer).empty());

        juce::Image blank (juce::Image::ARGB, 420, 180, true);
        juce::Graphics g (blank);
        mixer.paintEntireComponent (g, true);
    }
}

TEST_CASE ("send mixer: over several cues a drag moves every one by the same decibels as one write, a number typed sets them all")
{
    /*  Namespace draft §30.11, the author's RA: "A drag moves every picked
        cue's level or send by the same number of decibels, keeping their
        differences; a typed number sets them all to it; one gesture is one
        undo." Three cues; the reverb fed by two of them, at -6 and -12. */
    std::vector<std::vector<std::pair<std::string, std::string>>> sets;
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::pair<std::string, double>> made;

    ui::SendMixerComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.setMany = [&] (const std::vector<std::pair<std::string, std::string>>& writes) { sets.push_back (writes); };
    actions.createSend = [&] (const std::string& cueId, const std::string& busId, double level)
    {
        made.emplace_back (cueId + " " + busId, level);
    };

    ui::SendMixerComponent mixer (model::Theme {}, actions);
    mixer.setSize (420, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::sends, "CUE0000B" };
    reading.cues = { "CUE0000B", "CUE0000A", "CUE0000C" };
    reading.picked = 3;
    reading.cueName = "3 cues";
    reading.cueKind = "media";
    reading.cueLevel = -3.0;
    reading.cueLevels = { -3.0, 0.0, -10.0 };

    model::SendStrip reverb;
    reverb.busId = "BUS00001";
    reverb.name = "Reverb";
    reverb.widthWord = "Stereo";
    reverb.channelWord = "5-6";
    reverb.sendId = "SND0000B";
    reverb.levelDb = -12.0;
    reverb.each = { { "CUE0000B", "SND0000B", -12.0, true },
                    { "CUE0000A", "SND0000A", -6.0, false },
                    { "CUE0000C", {}, -120.0, true } };
    reverb.lowestDb = -12.0;
    reverb.loudestDb = -6.0;

    reading.sends = { reverb };
    mixer.show (reading);

    {
        juce::Image canvas (juce::Image::ARGB, 420, 220, true);
        juce::Graphics g (canvas);
        mixer.paintEntireComponent (g, true);
    }

    /*  NO CROSS OVER SEVERAL (TK), and the switch stands for the two that send
        here, saying how many are on. */
    std::vector<juce::Button*> crosses, switches;

    for (auto* button : buttonsUnder (mixer))
        (button->getButtonText() == "x" ? crosses : switches).push_back (button);

    CHECK (crosses.empty());
    REQUIRE (switches.size() == 1);
    CHECK (switches[0]->getButtonText() == "on 1 of 2");
    CHECK_FALSE (switches[0]->getToggleState());

    std::vector<juce::Component*> strips;
    std::vector<juce::Label*> boxes;

    for (auto* child : mixer.getChildren())
    {
        strips.push_back (child);

        for (auto* inner : child->getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (inner))
                boxes.push_back (label);
    }

    REQUIRE (strips.size() == 2);
    REQUIRE (boxes.size() == 2);

    //  The cap is the anchor's number.
    CHECK (boxes[0]->getText() == "-3");
    CHECK (boxes[1]->getText() == "-12");

    const auto texts = [] (const std::vector<std::pair<std::string, std::string>>& writes)
    {
        std::map<std::string, std::string> out;

        for (const auto& [address, text] : writes)
            out[address] = text;

        return out;
    };

    SUBCASE ("a drag on the reverb moves the two sends by the same, from where they stood, one write a frame")
    {
        auto& strip = *strips[1];
        const auto source = juce::Desktop::getInstance().getMainMouseSource();
        const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };

        const auto mouse = [&] (float y, bool dragged)
        {
            const auto now = juce::Time::getCurrentTime();
            const juce::Point<float> at { 30.0f, y };
            return juce::MouseEvent (source, at, left, juce::MouseInputSource::defaultPressure,
                                     0.0f, 0.0f, 0.0f, 0.0f, &strip, &strip, now, { 30.0f, 120.0f }, now,
                                     1, dragged);
        };

        //  A few pixels: the taper puts -12 high on the throw, and a long pull would reach the top.
        strip.mouseDown (mouse (120.0f, false));
        strip.mouseDrag (mouse (118.0f, true));
        strip.mouseDrag (mouse (116.0f, true));

        REQUIRE (sets.size() == 2u);
        CHECK (written.empty());
        CHECK (made.empty());

        //  Both sends, and only those: the cue with none is not given one by a drag.
        auto frame = texts (sets.back());
        REQUIRE (frame.size() == 2u);

        const auto anchor = wfg::osc::parseDouble (frame.at ("/godot/send/SND0000B/level")).value_or (0.0);
        const auto other = wfg::osc::parseDouble (frame.at ("/godot/send/SND0000A/level")).value_or (0.0);

        INFO ("anchor " << anchor << ", other " << other);
        CHECK (anchor > -12.0);
        CHECK (other - anchor == doctest::Approx (6.0).epsilon (0.02));

        //  The same frame's drag from the grab, not from the last frame: back where it began, back where they were.
        strip.mouseDrag (mouse (120.0f, true));
        frame = texts (sets.back());
        CHECK (frame.at ("/godot/send/SND0000B/level") == "-12");
        CHECK (frame.at ("/godot/send/SND0000A/level") == "-6");

        strip.mouseUp (mouse (120.0f, true));
    }

    SUBCASE ("a number typed sets every send to it, and gives the cue with none a send born at it")
    {
        boxes[1]->setText ("-3", juce::sendNotificationSync);

        REQUIRE (sets.size() == 1u);
        const auto frame = texts (sets[0]);
        CHECK (frame.size() == 2u);
        CHECK (frame.at ("/godot/send/SND0000B/level") == "-3");
        CHECK (frame.at ("/godot/send/SND0000A/level") == "-3");

        REQUIRE (made.size() == 1u);
        CHECK (made[0].first == "CUE0000C BUS00001");
        CHECK (made[0].second == doctest::Approx (-3.0));
        CHECK (written.empty());
    }

    SUBCASE ("the master typed sets every cue's own level, as one write")
    {
        boxes[0]->setText ("-6,5", juce::sendNotificationSync);

        REQUIRE (sets.size() == 1u);
        const auto frame = texts (sets[0]);
        REQUIRE (frame.size() == 3u);

        for (const auto& [address, text] : frame)
        {
            INFO (address);
            CHECK (text == "-6.5");
        }

        CHECK (frame.count ("/godot/cue/CUE0000C/level") == 1u);
    }

    SUBCASE ("the switch puts every send there is to one state, and makes none")
    {
        switches[0]->setToggleState (true, juce::sendNotificationSync);

        REQUIRE (sets.size() == 1u);
        const auto frame = texts (sets[0]);
        CHECK (frame.size() == 2u);
        CHECK (frame.at ("/godot/send/SND0000A/on") == "true");
        CHECK (frame.at ("/godot/send/SND0000B/on") == "true");
        CHECK (made.empty());
    }
}

TEST_CASE ("send mixer: two fingers raise two silent strips at once - two sends made, each with its level, every level held while it rides (§125)")
{
    std::vector<std::string> said;

    ui::SendMixerComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string&) { said.push_back ("set " + address); };
    actions.createSend = [&] (const std::string&, const std::string& busId, double) { said.push_back ("make " + busId); };
    actions.touch = [&] (const std::string& address) { said.push_back ("touch " + address); };
    actions.release = [&] (const std::string& address) { said.push_back ("release " + address); };

    ui::SendMixerComponent mixer (model::Theme {}, actions);
    mixer.setSize (420, 180);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::sends, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.cueLevel = -3.0;

    model::SendStrip reverb;
    reverb.busId = "BUS00001";
    reverb.name = "Reverb";

    model::SendStrip foldback;
    foldback.busId = "BUS00002";
    foldback.name = "Foldback";

    reading.sends = { reverb, foldback };
    mixer.show (reading);

    constexpr auto one = model::firstFinger;
    constexpr auto two = model::firstFinger + 1;

    const auto centreOf = [&mixer] (std::size_t strip) { return mixer.throwOf (strip).toFloat().getCentre(); };
    const auto countOf = [&said] (const std::string& line) { return std::count (said.begin(), said.end(), line); };

    SUBCASE ("both silent strips raised together")
    {
        mixer.pointerDown (1, one, centreOf (1), 1);
        mixer.pointerDown (2, two, centreOf (2), 2);

        //  A silent strip has no level yet to hold.
        CHECK (said.empty());

        mixer.pointerMoved (1, one, centreOf (1) - juce::Point<float> (0.0f, 20.0f));
        mixer.pointerMoved (2, two, centreOf (2) - juce::Point<float> (0.0f, 30.0f));
        mixer.pointerMoved (1, one, centreOf (1) - juce::Point<float> (0.0f, 25.0f));

        //  Each mix is asked for once, and neither waits on the other.
        CHECK (countOf ("make BUS00001") == 1);
        CHECK (countOf ("make BUS00002") == 1);

        //  Both arrive: each new level is held, then written.
        reading.sends[0].sendId = "SND00002";
        reading.sends[1].sendId = "SND00003";
        mixer.show (reading);

        CHECK (countOf ("touch /godot/send/SND00002/level") == 1);
        CHECK (countOf ("touch /godot/send/SND00003/level") == 1);
        CHECK (countOf ("set /godot/send/SND00002/level") == 1);
        CHECK (countOf ("set /godot/send/SND00003/level") == 1);

        const auto touched = std::find (said.begin(), said.end(), "touch /godot/send/SND00002/level");
        const auto written = std::find (said.begin(), said.end(), "set /godot/send/SND00002/level");
        CHECK (touched < written);

        //  Each lift lets go of its own.
        mixer.pointerUp (1, one);
        CHECK (said.back() == "release /godot/send/SND00002/level");
        CHECK (countOf ("release /godot/send/SND00003/level") == 0);

        mixer.pointerUp (2, two);
        CHECK (said.back() == "release /godot/send/SND00003/level");
    }

    SUBCASE ("the master held from the press, one hand a strip, and the mouse waits its turn")
    {
        mixer.pointerDown (0, one, centreOf (0), 1);
        CHECK (said == std::vector<std::string> { "touch /godot/cue/CUE00001/level" });

        //  Another finger on the strip being ridden takes nothing.
        mixer.pointerDown (0, two, centreOf (0), 2);
        mixer.pointerMoved (0, two, centreOf (0) - juce::Point<float> (0.0f, 40.0f));
        CHECK (said.size() == 1u);

        //  Nor does the mouse, on another strip, while a finger is down.
        mixer.pointerDown (1, model::mousePointer, centreOf (1), 3);
        mixer.pointerMoved (1, model::mousePointer, centreOf (1) - juce::Point<float> (0.0f, 40.0f));
        mixer.pointerUp (1, model::mousePointer);
        CHECK (countOf ("make BUS00001") == 0);

        mixer.pointerMoved (0, one, centreOf (0) - juce::Point<float> (0.0f, 10.0f));
        CHECK (said.back() == "set /godot/cue/CUE00001/level");

        mixer.pointerUp (0, two);
        mixer.pointerUp (0, one);
        CHECK (said.back() == "release /godot/cue/CUE00001/level");
    }

    SUBCASE ("a strip taken from under a hand by a new desk lets go of what it held")
    {
        reading.sends[0].sendId = "SND00002";
        mixer.show (reading);
        mixer.pointerDown (1, one, centreOf (1), 1);
        CHECK (said.back() == "touch /godot/send/SND00002/level");

        //  A mix appears: the desk is built again, and nothing will ever lift the finger here.
        model::SendStrip third;
        third.busId = "BUS00003";
        reading.sends.push_back (third);
        mixer.show (reading);

        CHECK (countOf ("release /godot/send/SND00002/level") == 1);
    }
}

TEST_CASE ("fade mixer: two fingers ride two strips, each holding what it writes - the value, and the switch that ticks it (§125)")
{
    std::vector<std::string> said;

    ui::FadeMixerComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string&) { said.push_back ("set " + address); };
    actions.touch = [&] (const std::string& address) { said.push_back ("touch " + address); };
    actions.release = [&] (const std::string& address) { said.push_back ("release " + address); };

    ui::FadeMixerComponent mixer (model::Theme {}, actions);
    mixer.setSize (420, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::fade, "FAD00001" };
    reading.fadeMix.present = true;
    reading.fadeMix.fadeId = "FAD00001";

    model::FadeStrip level;
    level.kind = "level";
    level.name = "Level";
    level.address = "/godot/cue/FAD00001/level";
    level.switchAddress = "/godot/cue/FAD00001/levelOn";
    level.value = -6.0;

    model::FadeStrip reverb;
    reverb.kind = "send";
    reverb.name = "Reverb";
    reverb.busId = "BUS00001";
    reverb.address = "/godot/cue/FAD00001/moves/send/BUS00001";
    reverb.switchAddress = reverb.address;
    reverb.door = true;
    reverb.value = -20.0;

    reading.fadeMix.strips = { level, reverb };
    mixer.show (reading);

    constexpr auto one = model::firstFinger;
    constexpr auto two = model::firstFinger + 1;
    const auto centreOf = [&mixer] (std::size_t strip) { return mixer.throwOf (strip).toFloat().getCentre(); };

    mixer.pointerDown (0, one, centreOf (0), 1);
    mixer.pointerDown (1, two, centreOf (1), 2);

    CHECK (said == std::vector<std::string> { "touch /godot/cue/FAD00001/level", "touch /godot/cue/FAD00001/levelOn",
                                              "touch /godot/cue/FAD00001/moves/send/BUS00001" });

    mixer.pointerMoved (0, one, centreOf (0) - juce::Point<float> (0.0f, 20.0f));
    mixer.pointerMoved (1, two, centreOf (1) - juce::Point<float> (0.0f, 20.0f));

    //  The switch first, then the value; the send's door is its own tick.
    CHECK (std::count (said.begin(), said.end(), "set /godot/cue/FAD00001/levelOn") == 1);
    CHECK (std::count (said.begin(), said.end(), "set /godot/cue/FAD00001/level") == 1);
    CHECK (std::count (said.begin(), said.end(), "set /godot/cue/FAD00001/moves/send/BUS00001") == 1);

    mixer.pointerUp (1, two);
    CHECK (said.back() == "release /godot/cue/FAD00001/moves/send/BUS00001");

    mixer.pointerUp (0, one);
    CHECK (std::count (said.begin(), said.end(), "release /godot/cue/FAD00001/level") == 1);
    CHECK (std::count (said.begin(), said.end(), "release /godot/cue/FAD00001/levelOn") == 1);
}

TEST_CASE ("active cue errors: collapsed drawer retains failures and respects edit mode")
{
    std::string inspected;
    ui::RunPaneComponent::Actions actions;
    actions.inspectError = [&] (const std::string& id) { inspected = id; };
    ui::RunPaneComponent pane (model::Theme {}, actions);
    pane.setSize (450, 500);
    juce::TextButton* toggle = nullptr;
    juce::TextButton* clear = nullptr;
    juce::ListBox* errors = nullptr;
    for (auto* child : pane.getChildren())
    {
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
            (button->getButtonText() == "Clear" ? clear : toggle) = button;
        if (auto* list = dynamic_cast<juce::ListBox*> (child)) errors = list;
    }
    REQUIRE (toggle != nullptr); REQUIRE (clear != nullptr); REQUIRE (errors != nullptr);
    CHECK_FALSE (errors->isVisible());
    CHECK_FALSE (clear->isEnabled());
    model::RunRow failed;
    failed.id = "run-1"; failed.cueId = "cue-1"; failed.cueName = "Thunder";
    failed.error = "missing-media"; failed.state = "failed";
    pane.show ({ failed }, {});
    pane.show ({ failed }, {});
    CHECK (toggle->getButtonText() == "> Errors (1)");
    CHECK_FALSE (errors->isVisible());
    toggle->setToggleState (true, juce::dontSendNotification); toggle->onClick();
    CHECK (errors->isVisible());
    CHECK (errors->getListBoxModel()->getNameForRow (0).contains ("missing-media"));
    pane.show ({}, {});
    CHECK (errors->getListBoxModel()->getNumRows() == 1);
    errors->getListBoxModel()->returnKeyPressed (0);
    CHECK (inspected == "cue-1");
    inspected.clear();
    pane.setEditing (false);
    errors->getListBoxModel()->returnKeyPressed (0);
    CHECK (inspected.empty());
    failed.id = "run-2";
    pane.show ({ failed }, {});
    REQUIRE (errors->getListBoxModel()->getNumRows() == 2);
    auto* row = errors->getComponentForRowNumber (0);
    REQUIRE (row != nullptr);
    auto* dismiss = dynamic_cast<juce::TextButton*> (row->getChildComponent (0));
    REQUIRE (dismiss != nullptr);
    dismiss->onClick();
    CHECK (inspected.empty());
    pane.show ({ failed }, {});
    CHECK (errors->getListBoxModel()->getNumRows() == 1);
    CHECK (errors->getListBoxModel()->getNameForRow (0).contains ("Thunder"));
    clear->onClick();
    pane.show ({ failed }, {});
    CHECK (errors->getListBoxModel()->getNumRows() == 0);
    CHECK_FALSE (clear->isEnabled());
    CHECK (toggle->getButtonText() == "v Errors (0)");
}

TEST_CASE ("surface panel: a pad press sends strip.press with a velocity, a fader drag touches, sets and releases the strip's target")
{
    /*  The author's decision AB (2026-09-23): a virtual surface that arms a
        sampler group and plays it from the mouse on a machine with no MIDI.
        Every gesture is a named command (4.11), so what is asserted here is
        the Events a hand would send - no engine, no snapshot, rows built by
        hand as the model would read them. */
    std::vector<wfg::Event> sent;

    ui::SurfacePanelComponent panel (model::Theme {},
                                     [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
    panel.setSize (900, 420);

    model::SurfaceRow desk;
    desk.id = "SRF00001";
    desk.name = "Desk";
    desk.profile = "virtual";
    desk.strips = 3;
    desk.connected = true;

    //  An armed member on a sampler strip, its fader parked at the bottom.
    model::StripRow gunshot;
    gunshot.id = "STP00001";
    gunshot.surface = desk.id;
    gunshot.index = 0;
    gunshot.role = "sampler";
    gunshot.endpoint = "absolute";
    gunshot.target = "/godot/run/RUN00001/trim";
    gunshot.word = "armed";
    gunshot.cue = "CUE00001";
    gunshot.holder = "RUN00001";
    gunshot.cueName = "Gunshot";
    gunshot.cueColour = "#c04040";
    gunshot.hasLevel = true;
    gunshot.levelDb = -120.0;

    //  A sampler strip with nothing on it: no node for a hand to hold.
    model::StripRow idle;
    idle.id = "STP00002";
    idle.surface = desk.id;
    idle.index = 1;
    idle.role = "sampler";
    idle.endpoint = "absolute";
    idle.word = "free";

    //  A dca strip, riding its DCA's trim.
    model::StripRow band;
    band.id = "STP00003";
    band.surface = desk.id;
    band.index = 2;
    band.role = "dca";
    band.dca = "DCA00001";
    band.endpoint = "absolute";
    band.target = "/godot/dca/DCA00001/trim";
    band.word = "dca";
    band.dcaName = "Band";
    band.hasLevel = true;
    band.levelDb = -6.0;

    const std::vector<model::SurfaceRow> surfaces { desk };
    const std::vector<model::StripRow> strips { gunshot, idle, band };

    panel.show (surfaces, strips);

    //  One column per strip, in the order drawn.
    REQUIRE (panel.columnCount() == 3u);

    //  It draws: a construction fault shows as a stack here rather than on the night.
    juce::Image canvas (juce::Image::ARGB, 900, 420, true);
    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, true);
    }

    SUBCASE ("a pad press carries the velocity of where it landed, and letting go releases the strip")
    {
        //  The top of the pad is the hardest hit.
        panel.pressPad (0, 1.0);

        REQUIRE (sent.size() == 1u);
        CHECK (sent[0].command == "strip.press");
        CHECK (sent[0].origin == "window");
        REQUIRE (sent[0].args.size() == 2u);
        CHECK (sent[0].args[0].getString() == "STP00001");
        CHECK (sent[0].args[1].getInt32() == 127);

        panel.releasePad (0);

        REQUIRE (sent.size() == 2u);
        CHECK (sent[1].command == "strip.release");
        CHECK (sent[1].args[0].getString() == "STP00001");

        //  The bottom edge is the softest hit there is, and never no hit at all.
        panel.pressPad (0, 0.0);
        panel.releasePad (0);

        REQUIRE (sent.size() == 4u);
        REQUIRE (sent[2].args.size() == 2u);
        CHECK (sent[2].args[1].getInt32() == 1);

        //  In between is in between.
        panel.pressPad (0, 0.5);

        REQUIRE (sent.size() == 5u);
        REQUIRE (sent[4].args.size() == 2u);
        CHECK (sent[4].args[1].getInt32() > 1);
        CHECK (sent[4].args[1].getInt32() < 127);

        panel.releasePad (0);
        CHECK (sent.size() == 6u);
    }

    SUBCASE ("a fader ride is a touch, one set a pass, and a release")
    {
        const std::string target = "/godot/run/RUN00001/trim";

        /*  THE TOUCH GOES AT ONCE - it is what tells the engine a hand is on
            the fader, so a dip to the bottom is a ride and not a release. */
        panel.dragFader (0, model::fractionForDb (0.0));

        REQUIRE (sent.size() == 1u);
        CHECK (sent[0].command == "node.touch");
        CHECK (sent[0].args[0].getString() == target);

        //  The value waits for the pass, which is the clock a ride is sent on.
        panel.show (surfaces, strips);

        REQUIRE (sent.size() == 2u);
        CHECK (sent[1].command == "node.set");
        REQUIRE (sent[1].args.size() == 2u);
        CHECK (sent[1].args[0].getString() == target);
        CHECK (sent[1].args[1].getString() == "0");

        //  Two moves inside one pass are one write, of the later.
        panel.dragFader (0, 0.2);
        panel.dragFader (0, 0.5);
        CHECK (sent.size() == 2u);

        panel.show (surfaces, strips);

        REQUIRE (sent.size() == 3u);
        CHECK (sent[2].command == "node.set");
        CHECK (sent[2].args[1].getString()
                 == wfg::osc::formatDouble (std::round (model::dbForFraction (0.5) * 10.0) / 10.0));

        //  Letting go sends what no pass has yet, then gives the node back.
        panel.dragFader (0, 1.0);
        panel.endFader (0);

        REQUIRE (sent.size() == 5u);
        CHECK (sent[3].command == "node.set");
        CHECK (sent[3].args[1].getString() == wfg::osc::formatDouble (model::loudestDb));
        CHECK (sent[4].command == "node.release");
        CHECK (sent[4].args[0].getString() == target);

        //  And nothing more on the next pass.
        panel.show (surfaces, strips);
        CHECK (sent.size() == 5u);
    }

    SUBCASE ("a strip riding nothing takes no drag")
    {
        panel.dragFader (1, 0.9);
        panel.show (surfaces, strips);
        panel.endFader (1);

        CHECK (sent.empty());
    }

    SUBCASE ("a dca strip's fader rides the DCA, and its pad puts the trim back at unity")
    {
        panel.dragFader (2, model::fractionForDb (-12.0));
        panel.endFader (2);

        REQUIRE (sent.size() == 3u);
        CHECK (sent[0].command == "node.touch");
        CHECK (sent[0].args[0].getString() == "/godot/dca/DCA00001/trim");
        CHECK (sent[1].command == "node.set");
        CHECK (sent[1].args[1].getString() == "-12");
        CHECK (sent[2].command == "node.release");

        /*  THE PAD OF A DCA STRIP IS ITS GATE, which resets the trim: a
            `strip.press` there would only ever be refused. */
        panel.pressPad (2, 0.5);
        panel.releasePad (2);

        REQUIRE (sent.size() == 4u);
        CHECK (sent[3].command == "node.set");
        CHECK (sent[3].args[0].getString() == "/godot/dca/DCA00001/trim");
        CHECK (sent[3].args[1].getString() == "0");
    }

    SUBCASE ("the number keys are the first eight columns, at velocity 100")
    {
        CHECK (panel.keyPressed (juce::KeyPress ('1')));

        REQUIRE (sent.size() == 1u);
        CHECK (sent[0].command == "strip.press");
        REQUIRE (sent[0].args.size() == 2u);
        CHECK (sent[0].args[0].getString() == "STP00001");
        CHECK (sent[0].args[1].getInt32() == 100);

        //  A held key repeats, and a repeat is not a second strike.
        panel.keyPressed (juce::KeyPress ('1'));
        CHECK (sent.size() == 1u);

        //  Nobody is at this keyboard, so the key is up and the pad goes.
        panel.keyStateChanged (false);

        REQUIRE (sent.size() == 2u);
        CHECK (sent[1].command == "strip.release");
        CHECK (sent[1].args[0].getString() == "STP00001");
    }
}

TEST_CASE ("surface panel: the knob above a DCA strip turns the marks playing under it as one write, a click switches it, and a sampler strip has none (§50)")
{
    std::vector<wfg::Event> sent;

    ui::SurfacePanelComponent panel (model::Theme {},
                                     [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
    panel.setSize (900, 420);

    model::SurfaceRow desk;
    desk.id = "SRF00001";
    desk.name = "Desk";
    desk.profile = "virtual";
    desk.strips = 2;
    desk.connected = true;

    model::StripRow gunshot;
    gunshot.id = "STP00001";
    gunshot.surface = desk.id;
    gunshot.index = 0;
    gunshot.role = "sampler";
    gunshot.endpoint = "absolute";
    gunshot.word = "free";

    /*  A DCA STRIP WITH PICTURES ASSIGNED, two marks playing under it: a movie
        with its sound, curve 20 and offset -3, and a wash, curve 20. */
    model::StripRow screens;
    screens.id = "STP00002";
    screens.surface = desk.id;
    screens.index = 1;
    screens.role = "dca";
    screens.dca = "DCA00001";
    screens.endpoint = "absolute";
    screens.target = "/godot/dca/DCA00001/trim";
    screens.word = "dca";
    screens.dcaName = "Screens";
    screens.hasLevel = true;
    screens.levelDb = 0.0;
    screens.dcaPictures = true;

    wfg::surface::DcaMark movie;
    movie.id = "MOV00001";
    movie.curve = 20.0;
    movie.offsetDb = -3.0;
    movie.picture = true;
    movie.sound = true;

    wfg::surface::DcaMark wash;
    wash.id = "VID00002";
    wash.curve = 20.0;
    wash.picture = true;

    screens.dcaMarks = { movie, wash };

    const std::vector<model::SurfaceRow> surfaces { desk };
    const std::vector<model::StripRow> strips { gunshot, screens };

    panel.show (surfaces, strips);
    REQUIRE (panel.columnCount() == 2u);

    //  It draws, the knob too.
    juce::Image canvas (juce::Image::ARGB, 900, 420, true);
    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, true);
    }

    /*  THE WRITES, without the holds around them: a knob touches the marks it
        moves before their first value and lets go of them after (§125, BFC). */
    const auto writes = [&sent]
    {
        std::vector<wfg::Event> out;

        for (const auto& event : sent)
            if (event.command != "node.touch" && event.command != "node.release")
                out.push_back (event);

        return out;
    };

    const auto pairsOf = [] (const wfg::Event& event)
    {
        std::vector<std::string> out;

        for (const auto& arg : event.args)
            out.push_back (arg.getString());

        return out;
    };

    SUBCASE ("a turn is one write over the marks the curve moves, from where it was taken, on the pass")
    {
        panel.turnKnob (1, 2);
        CHECK (writes().empty());

        //  Five detents from where it was taken, not seven: the target is sent whole.
        panel.turnKnob (1, 5);
        panel.show (surfaces, strips);

        REQUIRE (writes().size() == 1u);
        CHECK (writes()[0].command == "node.setMany");
        CHECK (writes()[0].origin == "window");
        CHECK (pairsOf (writes()[0]) == std::vector<std::string> { "/godot/cue/MOV00001/dcaCurve", "30",
                                                                "/godot/cue/VID00002/dcaCurve", "30" });

        //  Let go with nothing unsent, nothing more goes.
        panel.endKnob (1);
        CHECK (writes().size() == 1u);
    }

    SUBCASE ("a click switches it to the sound's offset and sends nothing; a turn then moves the marks with a sound")
    {
        panel.clickKnob (1);
        CHECK (writes().empty());

        panel.turnKnob (1, -2);
        panel.endKnob (1);

        REQUIRE (writes().size() == 1u);
        CHECK (pairsOf (writes()[0]) == std::vector<std::string> { "/godot/cue/MOV00001/dcaOffset", "-4" });
    }

    SUBCASE ("with nothing playing under its DCA, a turn sends nothing")
    {
        auto quiet = strips;
        quiet[1].dcaMarks.clear();
        panel.show (surfaces, quiet);

        panel.turnKnob (1, 3);
        panel.endKnob (1);
        CHECK (writes().empty());
    }

    SUBCASE ("an output the DCA rides moves by the detents from its own trim, beside the movie's mark set (§109, BBJ, BBM)")
    {
        wfg::surface::DcaMark front;
        front.id = "BUS00001";
        front.place = wfg::surface::MarkPlace::output;
        front.offsetDb = -9.0;
        front.sound = true;

        auto withOutput = strips;
        withOutput[1].dcaMarks.push_back (front);
        panel.show (surfaces, withOutput);

        panel.clickKnob (1);
        panel.turnKnob (1, -2);
        panel.endKnob (1);

        REQUIRE (writes().size() == 1u);
        CHECK (pairsOf (writes()[0]) == std::vector<std::string> { "/godot/cue/MOV00001/dcaOffset", "-4",
                                                                "/godot/bus/BUS00001/trim", "-10" });
    }

    SUBCASE ("with only an output on its DCA and nothing playing, a turn still moves the output (§109, BBL)")
    {
        wfg::surface::DcaMark front;
        front.id = "BUS00001";
        front.place = wfg::surface::MarkPlace::output;
        front.offsetDb = -30.0;
        front.sound = true;

        auto quiet = strips;
        quiet[1].dcaMarks = { front };
        quiet[1].dcaPictures = false;
        panel.show (surfaces, quiet);

        //  On the offset, since no picture is assigned; below the mark's -24, as a trim may go.
        panel.turnKnob (1, -4);
        panel.endKnob (1);

        REQUIRE (writes().size() == 1u);
        CHECK (pairsOf (writes()[0]) == std::vector<std::string> { "/godot/bus/BUS00001/trim", "-32" });
    }

    SUBCASE ("the marks a turn moves are held from their first write until the hand lets go (§125, BFC)")
    {
        panel.turnKnob (1, 3);
        panel.show (surfaces, strips);

        REQUIRE (sent.size() == 3u);
        CHECK (sent[0].command == "node.touch");
        CHECK (sent[1].command == "node.touch");
        CHECK (sent[2].command == "node.setMany");

        //  Turned again: nothing touched twice.
        panel.turnKnob (1, 4);
        panel.endKnob (1);

        REQUIRE (sent.size() == 6u);
        CHECK (sent[3].command == "node.setMany");
        CHECK (sent[4].command == "node.release");
        CHECK (sent[5].command == "node.release");
    }

    SUBCASE ("a sampler strip has no knob, and the DCA's pad still puts its trim back at nought")
    {
        panel.turnKnob (0, 3);
        panel.endKnob (0);
        CHECK (writes().empty());

        panel.pressPad (1, 0.5);
        REQUIRE (writes().size() == 1u);
        CHECK (writes()[0].command == "node.set");
        CHECK (pairsOf (writes()[0]) == std::vector<std::string> { "/godot/dca/DCA00001/trim", "0" });
    }
}

//==============================================================================
//  Several fingers on the desk (namespace draft §125, BFA, BFE, BFF; MT.3).

namespace wfg::test
{
    //  The system's own message queue, emptied, then a pause (UiPump.cpp: windows.h kept out of here).
    void pumpWindowMessages (int milliseconds);
}

namespace
{
    /*  Two sampler strips, each riding a member's trim, and a dca strip: the
        smallest desk on which two hands can each hold something. */
    struct TwoHandsDesk
    {
        TwoHandsDesk()
        {
            panel.setSize (900, 420);

            desk.id = "SRF00001";
            desk.name = "Desk";
            desk.profile = "virtual";
            desk.strips = 3;
            desk.connected = true;

            for (int at = 0; at < 2; ++at)
            {
                model::StripRow strip;
                strip.id = "STP0000" + std::to_string (at + 1);
                strip.surface = desk.id;
                strip.index = at;
                strip.role = "sampler";
                strip.endpoint = "absolute";
                strip.target = "/godot/run/RUN0000" + std::to_string (at + 1) + "/trim";
                strip.word = "armed";
                strip.cue = "CUE0000" + std::to_string (at + 1);
                strip.holder = "RUN0000" + std::to_string (at + 1);
                strip.hasLevel = true;
                strip.levelDb = -12.0;
                strips.push_back (strip);
            }

            panel.show ({ desk }, strips);
            REQUIRE (panel.columnCount() == 2u);
        }

        void pass() { panel.show ({ desk }, strips); }

        std::vector<std::string> commands() const
        {
            std::vector<std::string> out;

            for (const auto& event : sent)
                out.push_back (event.command + " " + (event.args.empty() ? std::string {} : event.args[0].getString()));

            return out;
        }

        std::vector<wfg::Event> sent;
        ui::SurfacePanelComponent panel { model::Theme {}, [this] (wfg::Event event) { sent.push_back (std::move (event)); } };
        model::SurfaceRow desk;
        std::vector<model::StripRow> strips;

        static long countOf (const std::vector<std::string>& lines, const std::string& line)
        {
            return static_cast<long> (std::count (lines.begin(), lines.end(), line));
        }

        static constexpr int one = model::firstFinger;
        static constexpr int two = model::firstFinger + 1;
    };
}

TEST_CASE ("surface panel: two fingers are two hands - two pads struck, each let go by its own lift (§125)")
{
    TwoHandsDesk rig;
    auto& panel = rig.panel;

    SUBCASE ("two pads at once, and a lift releases its own pad only")
    {
        panel.pointerDown (rig.one, panel.padCentre (0), 1);
        panel.pointerDown (rig.two, panel.padCentre (1), 2);

        CHECK (rig.commands() == std::vector<std::string> { "strip.press STP00001", "strip.press STP00002" });

        panel.pointerUp (rig.one);
        CHECK (rig.commands().back() == "strip.release STP00001");
        CHECK (rig.sent.size() == 3u);

        panel.pointerUp (rig.two);
        CHECK (rig.commands().back() == "strip.release STP00002");
        CHECK (rig.sent.size() == 4u);
    }

    SUBCASE ("a pad another finger holds is not struck again")
    {
        panel.pointerDown (rig.one, panel.padCentre (0), 1);
        panel.pointerDown (rig.two, panel.padCentre (0), 2);
        panel.pointerUp (rig.two);

        CHECK (rig.commands() == std::vector<std::string> { "strip.press STP00001" });

        panel.pointerUp (rig.one);
        CHECK (rig.commands().back() == "strip.release STP00001");
    }

    SUBCASE ("the mouse does nothing while a finger is down, and a finger nothing while the mouse is")
    {
        panel.pointerDown (rig.one, panel.padCentre (0), 1);
        panel.pointerDown (model::mousePointer, panel.padCentre (1), 2);
        panel.pointerUp (model::mousePointer);
        panel.pointerUp (rig.one);

        CHECK (rig.commands() == std::vector<std::string> { "strip.press STP00001", "strip.release STP00001" });

        rig.sent.clear();
        panel.pointerDown (model::mousePointer, panel.padCentre (1), 1);
        panel.pointerDown (rig.two, panel.padCentre (0), 2);
        panel.pointerUp (rig.two);
        panel.pointerUp (model::mousePointer);

        CHECK (rig.commands() == std::vector<std::string> { "strip.press STP00002", "strip.release STP00002" });
    }

    SUBCASE ("a lift that never came is let go at the next lone press")
    {
        panel.pointerDown (rig.one, panel.padCentre (0), 1);

        //  The second press is the only pointer JUCE knows of: the first lost its lift.
        panel.pointerDown (rig.two, panel.padCentre (1), 1);

        CHECK (rig.commands() == std::vector<std::string> { "strip.press STP00001", "strip.release STP00001",
                                                            "strip.press STP00002" });
    }
}

TEST_CASE ("surface panel: two fingers ride two faders, each its own, and another window taking the keys keeps them (§125)")
{
    TwoHandsDesk rig;
    auto& panel = rig.panel;

    const auto first = rig.strips[0].target;
    const auto second = rig.strips[1].target;

    panel.pointerDown (rig.one, panel.faderCentre (0), 1);
    panel.pointerDown (rig.two, panel.faderCentre (1), 2);

    CHECK (rig.commands() == std::vector<std::string> { "node.touch " + first, "node.touch " + second });

    SUBCASE ("each finger moves its own fader, one set each a pass")
    {
        panel.pointerMoved (rig.one, panel.faderCentre (0) - juce::Point<float> (0.0f, 30.0f));
        panel.pointerMoved (rig.two, panel.faderCentre (1) + juce::Point<float> (0.0f, 30.0f));
        rig.pass();

        REQUIRE (rig.sent.size() == 4u);
        CHECK (rig.commands()[2] == "node.set " + first);
        CHECK (rig.commands()[3] == "node.set " + second);

        //  Up for one, down for the other: neither finger moved the other's fader.
        const auto up = wfg::osc::parseDouble (rig.sent[2].args[1].getString()).value_or (0.0);
        const auto down = wfg::osc::parseDouble (rig.sent[3].args[1].getString()).value_or (0.0);
        CHECK (up > -12.0);
        CHECK (down < -12.0);

        //  One lift lets go of one fader.
        panel.pointerUp (rig.one);
        CHECK (rig.commands().back() == "node.release " + first);
        CHECK (TwoHandsDesk::countOf (rig.commands(), "node.release " + second) == 0);
    }

    SUBCASE ("a third finger on a fader a hand is riding takes nothing")
    {
        panel.pointerDown (rig.one + 2, panel.faderCentre (0), 3);
        panel.pointerMoved (rig.one + 2, panel.faderCentre (0) - juce::Point<float> (0.0f, 50.0f));
        rig.pass();
        panel.pointerUp (rig.one + 2);

        CHECK (rig.sent.size() == 2u);
    }

    SUBCASE ("another window becoming active lets go of the keys and the mouse, never the fingers")
    {
        panel.releaseKeysAndMouse();
        CHECK (rig.sent.size() == 2u);

        panel.releaseEverything();
        CHECK (TwoHandsDesk::countOf (rig.commands(), "node.release " + first) == 1);
        CHECK (TwoHandsDesk::countOf (rig.commands(), "node.release " + second) == 1);
    }
}

TEST_CASE ("surface panel: a finger on a fader is finer the further it strays off the strip (§125, BFF)")
{
    const auto movedBy = [] (float sideways)
    {
        TwoHandsDesk rig;
        auto& panel = rig.panel;
        const auto from = panel.faderCentre (0);

        panel.pointerDown (rig.one, from, 1);
        panel.pointerMoved (rig.one, from + juce::Point<float> (sideways, -1.0f));
        panel.pointerMoved (rig.one, from + juce::Point<float> (sideways, -41.0f));
        rig.pass();

        REQUIRE (rig.sent.size() == 2u);
        return wfg::osc::parseDouble (rig.sent[1].args[1].getString()).value_or (0.0) - (-12.0);
    };

    const auto onTheStrip = movedBy (0.0f);
    const auto wellOff = movedBy (300.0f);

    CHECK (onTheStrip > 0.0);
    CHECK (wellOff >= 0.0);
    CHECK (wellOff < onTheStrip / 4.0);
}

TEST_CASE ("surface panel: real touches through the window's peer are two hands (§125)")
{
    /*  THE WHOLE PATH, on Windows, where JUCE makes touch sources: the panel
        on the desktop, two fingers handed to its peer as touch events, as
        WM_POINTER would - each must become its own JUCE source and its own
        hand. A component's drawn place is the peer's, the viewport and its
        canvas both at the origin. */
    TwoHandsDesk rig;
    auto& panel = rig.panel;

    /*  ON TOP, on the main display: JUCE asks the system which window is under
        a point before it hands an event to a component, so a test window
        behind another one would be given nothing. */
    panel.setVisible (true);
    panel.setAlwaysOnTop (true);
    panel.addToDesktop (juce::ComponentPeer::windowIsTemporary);

    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        panel.setCentrePosition (display->userBounds.getCentre().roundToInt());

    panel.toFront (false);
    auto* peer = panel.getPeer();
    REQUIRE (peer != nullptr);

    //  Shown for real: the system has to have put the window under the point.
    for (int frame = 0; frame < 25 && ! peer->contains (panel.padCentre (0).roundToInt(), true); ++frame)
        wfg::test::pumpWindowMessages (20);

    /*  A LOCKED SCREEN, or a session with no desktop, never puts a window under
        a point: then the real path cannot be tried here, and the cases above,
        which drive the same gestures by key, are what is checked. Said, not
        failed. */
    if (! peer->contains (panel.padCentre (0).roundToInt(), true))
    {
        MESSAGE ("the test window never came under the point (a locked screen?): real touches not tried");
        panel.removeFromDesktop();
        return;
    }

    const auto finger = [peer] (juce::Point<float> at, int index, bool down)
    {
        const auto mods = down ? juce::ModifierKeys().withFlags (juce::ModifierKeys::leftButtonModifier)
                               : juce::ModifierKeys();
        juce::ModifierKeys::currentModifiers = mods;
        peer->handleMouseEvent (juce::MouseInputSource::InputSourceType::touch, at, mods,
                                down ? juce::MouseInputSource::defaultPressure : 0.0f,
                                juce::MouseInputSource::defaultOrientation,
                                juce::Time::currentTimeMillis(), {}, index);
    };

    finger (panel.padCentre (0), 0, true);
    finger (panel.padCentre (1), 1, true);


    CHECK (rig.commands() == std::vector<std::string> { "strip.press STP00001", "strip.press STP00002" });

    finger (panel.padCentre (0), 0, false);
    finger (panel.padCentre (1), 1, false);

    CHECK (rig.commands() == std::vector<std::string> { "strip.press STP00001", "strip.press STP00002",
                                                        "strip.release STP00001", "strip.release STP00002" });

    juce::ModifierKeys::currentModifiers = juce::ModifierKeys();
    panel.removeFromDesktop();
}

TEST_CASE ("cart pads: two fingers strike two pads with the velocity where they landed, and each lift lets go of its own (§125)")
{
    std::vector<wfg::Event> sent;

    {
        ui::CartPadsComponent pads (model::Theme {}, [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
        pads.setSize (700, 400);

        model::CartPad slam;
        slam.cue = "PAD00001";
        slam.number = "1";
        slam.name = "Door slam";
        slam.kind = "media";

        model::CartPad near = slam;
        near.cue = "MBR00001";
        near.name = "Near";
        near.bank = "Thunder";
        near.colour = "#3060c0";

        model::CartPad far = near;
        far.cue = "MBR00002";
        far.name = "Far";
        far.going = true;

        pads.show ({ slam, near, far });
        REQUIRE (pads.padCount() == 3u);

        //  It draws, lit and not: a construction fault shows as a stack here.
        juce::Image canvas (juce::Image::ARGB, 700, 400, true);
        {
            juce::Graphics g (canvas);
            pads.paintEntireComponent (g, true);
        }

        const auto said = [&sent]
        {
            std::vector<std::string> out;

            for (const auto& event : sent)
                out.push_back (event.command + " " + event.args[0].getString()
                               + (event.args.size() > 1 ? " " + std::to_string (event.args[1].getInt32()) : std::string {}));

            return out;
        };

        constexpr auto one = model::firstFinger;
        constexpr auto two = model::firstFinger + 1;

        const auto top = [&pads] (std::size_t at) { auto r = pads.padBounds (at); return juce::Point<float> ((float) r.getCentreX(), (float) r.getY() + 1.0f); };
        const auto bottom = [&pads] (std::size_t at) { auto r = pads.padBounds (at); return juce::Point<float> ((float) r.getCentreX(), (float) r.getBottom() - 1.0f); };

        SUBCASE ("two pads at once, the top hard and the bottom soft, each released by its own lift")
        {
            pads.pointerDown (one, top (0), 1);
            pads.pointerDown (two, bottom (1), 2);

            REQUIRE (sent.size() == 2u);
            CHECK (sent[0].command == "cue.press");
            CHECK (sent[0].origin == "window");
            CHECK (sent[0].args[0].getString() == "PAD00001");
            CHECK (sent[0].args[1].getInt32() > 120);
            CHECK (sent[1].args[0].getString() == "MBR00001");
            CHECK (sent[1].args[1].getInt32() < 8);

            pads.pointerUp (one);
            CHECK (said().back() == "cue.release PAD00001");

            pads.pointerUp (two);
            CHECK (said().back() == "cue.release MBR00001");
            CHECK (sent.size() == 4u);
        }

        SUBCASE ("a pad another finger holds is not struck again, and the mouse waits for the fingers")
        {
            pads.pointerDown (one, top (2), 1);
            pads.pointerDown (two, top (2), 2);
            pads.pointerDown (model::mousePointer, top (0), 3);
            pads.pointerUp (model::mousePointer);
            pads.pointerUp (two);

            REQUIRE (sent.size() == 1u);
            CHECK (sent[0].args[0].getString() == "MBR00002");

            pads.pointerUp (one);
            CHECK (said().back() == "cue.release MBR00002");
        }

        SUBCASE ("a lift that never came is let go at the next lone press")
        {
            pads.pointerDown (one, top (0), 1);
            pads.pointerDown (two, top (1), 1);

            REQUIRE (sent.size() == 3u);
            CHECK (said()[1] == "cue.release PAD00001");
            CHECK (sent[2].args[0].getString() == "MBR00001");
        }

        SUBCASE ("a press between pads strikes nothing")
        {
            pads.pointerDown (one, { 2.0f, 2.0f }, 1);
            pads.pointerUp (one);
            CHECK (sent.empty());
        }

        //  Held when the view goes: its finger's lift will never reach it.
        pads.pointerDown (one, top (0), 1);
        sent.clear();
    }

    REQUIRE (sent.size() == 1u);
    CHECK (sent[0].command == "cue.release");
}

TEST_CASE ("cart pads: the switch over a cart says where it goes and asks for the other view; over a show list it is hidden (§125)")
{
    ui::ListTabsComponent tabs (model::Theme {});
    tabs.setSize (700, 30);

    std::vector<std::pair<std::string, bool>> asked;
    ui::ListTabsComponent::Actions actions;
    actions.padsView = [&asked] (const std::string& listId, bool pads) { asked.emplace_back (listId, pads); };
    tabs.setActions (actions);

    const std::vector<model::ListTab> lists { { "LIST0001", "Main", false }, { "CRT00001", "Pads", true } };

    tabs.setTabs (lists, "CRT00001", "LIST0001", true);
    tabs.setCartView (true, false);
    CHECK (tabs.cartViewText() == "Show as pads");

    tabs.pressCartView();
    REQUIRE (asked.size() == 1u);
    CHECK (asked[0] == std::make_pair (std::string ("CRT00001"), true));

    tabs.setCartView (true, true);
    CHECK (tabs.cartViewText() == "Show as a list");
    tabs.pressCartView();
    CHECK (asked.back() == std::make_pair (std::string ("CRT00001"), false));

    //  Over a show list there is nothing to switch.
    tabs.setTabs (lists, "LIST0001", "LIST0001", true);
    tabs.setCartView (false, false);
    CHECK (tabs.cartViewText().isEmpty());
    tabs.pressCartView();
    CHECK (asked.size() == 2u);
}

TEST_CASE ("run pane: a sampler group counts its members in words")
{
    /*  §16.7: a sampler group's run reads its members as a count - a bank of
        pads is a dozen rows saying the same thing - and waiting for a strip
        or a voice is pending whatever the state says. */
    model::RunRow group;
    group.id = "RUN00010";
    group.cueName = "Bank A";
    group.kind = "group";
    group.state = "playing";

    const auto member = [&group] (const char* runId, const char* runState, const char* waitingFor)
    {
        model::RunRow row;
        row.id = runId;
        row.cueName = "Clip";
        row.kind = "media";
        row.state = runState;
        row.pending = waitingFor;
        row.parentRun = group.id;
        return row;
    };

    std::vector<model::RunRow> rows { group,
                                      member ("RUN00011", "armed", ""),
                                      member ("RUN00012", "armed", ""),
                                      member ("RUN00013", "armed", "voice"),
                                      member ("RUN00014", "armed", "STP00004"),
                                      member ("RUN00015", "playing", ""),
                                      member ("RUN00016", "stopping", "") };

    //  Another group's member is not this group's to count.
    auto stranger = member ("RUN00020", "playing", "");
    stranger.parentRun = "RUN00019";
    rows.push_back (stranger);

    CHECK (model::samplerCounts (rows, group.id)
             == "armed 2 \xc2\xb7 pending 2 \xc2\xb7 playing 1 \xc2\xb7 stopping 1");
    CHECK (model::samplerCounts (rows, "RUN00099").empty());

    //  And the pane draws the words without falling over.
    rows[0].samplerWords = model::samplerCounts (rows, group.id);
    rows[1].samplerWords = "on 1";

    ui::RunPaneComponent pane (model::Theme {}, {});
    pane.setSize (450, 300);
    pane.show (rows, {});

    juce::Image canvas (juce::Image::ARGB, 450, 300, true);
    juce::Graphics g (canvas);
    pane.paintEntireComponent (g, true);
}

TEST_CASE ("run pane: a click on a running cue's name aims the rotaries, and on the aimed one lets go")
{
    /*  The author, 2026-09-25: "We will also add a way to edit other running
        media cues like clicking on the label over the waveform in the running
        cue panel." The cross still kills; a fade's line aims nothing. */
    std::vector<std::string> aimed, killed;

    ui::RunPaneComponent::Actions actions;
    actions.aim = [&aimed] (const std::string& cueId) { aimed.push_back (cueId); };
    actions.kill = [&killed] (const std::string& runId) { killed.push_back (runId); };

    model::RunRow bed;
    bed.id = "RUN00001";
    bed.cueId = "CUE00001";
    bed.cueName = "Bed";
    bed.kind = "media";
    bed.state = "playing";

    model::RunRow fade = bed;
    fade.id = "RUN00002";
    fade.cueId = "CUE00002";
    fade.cueName = "Down";
    fade.kind = "fade";

    ui::RunPaneComponent pane (model::Theme {}, actions);
    pane.setSize (450, 300);
    pane.show ({ bed, fade }, {});

    const auto row = juce::roundToInt (model::Theme {}.row * model::Theme {}.type);

    pane.clickAt (60, row / 2);
    CHECK (aimed == std::vector<std::string> { "CUE00001" });

    pane.clickAt (60, row + row / 2);
    CHECK (aimed.size() == 1u);

    pane.clickAt (445, row / 2);
    CHECK (killed == std::vector<std::string> { "RUN00001" });

    //  Aimed, it draws its mark - and a click lets go.
    bed.aimed = true;
    pane.show ({ bed, fade }, {});

    juce::Image canvas (juce::Image::ARGB, 450, 300, true);
    {
        juce::Graphics g (canvas);
        pane.paintEntireComponent (g, true);
    }

    pane.clickAt (60, row / 2);
    CHECK (aimed == std::vector<std::string> { "CUE00001", "" });
}

//==============================================================================
/*  ELAPSED ON THE LEFT, REMAINING ON THE RIGHT, AND ONE OF THEM BIG (namespace
    draft §151, BKO-BKP; the author, 2026-11-28: "For running cues, could we
    show elapsed time (left side) and remaining time (right side)? And could
    clicking on either time of a running cue enlarge it to the full width of the
    running cues column?"; the big time ends with its cue, his pick). */
namespace
{
    struct ShownInSeconds
    {
        ShownInSeconds()  { model::setShownTimeFormat (model::TimeFormat::seconds); }
        ~ShownInSeconds() { model::setShownTimeFormat (model::TimeFormat::seconds); }
    };

    model::RunRow soundAt (const char* id, double seconds, double length)
    {
        model::RunRow row;
        row.id = id;
        row.cueId = std::string ("C") + (id + 1);
        row.cueName = "Bed";
        row.kind = "media";
        row.state = "playing";
        row.file = "rain.wav";
        row.seconds = seconds;
        row.position = model::tenthsReading (seconds);
        row.length = length;
        row.playTo = length;
        return row;
    }
}

TEST_CASE ("run pane: a run's elapsed and remaining time - through its file, its ranges and their passes, a wait, at its speed")
{
    ShownInSeconds shown;

    auto bed = soundAt ("RUN00001", 12.3, 45.0);
    CHECK (bed.elapsedWords() == "12.3");
    CHECK (bed.remainingWords() == "\xe2\x88\x92" "32.7");

    //  From a start offset: the seconds before it are never heard.
    bed.playFrom = 10.0;
    CHECK (*bed.elapsedSeconds() == doctest::Approx (2.3));

    //  At double speed, in the room's seconds.
    bed.playFrom = 0.0;
    bed.rate = 2.0;
    CHECK (*bed.remainingSeconds() == doctest::Approx (16.35));

    //  Ranges and their passes: ten seconds twice, then ten once; the second pass, four seconds in.
    auto looped = soundAt ("RUN00002", 4.0, 60.0);
    looped.ranges = { { "R1", "", 0.0, 10.0, 2 }, { "R2", "", 10.0, 20.0, 1 } };
    looped.rangeIndex = 0;
    looped.rangeIteration = 2;
    CHECK (*looped.elapsedSeconds() == doctest::Approx (14.0));
    CHECK (*looped.remainingSeconds() == doctest::Approx (16.0));

    //  A range looping for ever has no end to count to; elapsed still counts.
    looped.ranges[1].loops = 0;
    CHECK_FALSE (looped.remainingSeconds().has_value());
    CHECK (looped.remainingWords().empty());
    CHECK (looped.elapsedSeconds().has_value());

    //  A wait, counted down.
    model::RunRow wait;
    wait.id = "RUN00003";
    wait.kind = "memo";
    wait.state = "waiting";
    wait.remaining = 3.0;
    wait.waitTotal = 5.0;
    CHECK (*wait.elapsedSeconds() == doctest::Approx (2.0));
    CHECK (wait.remainingWords() == "\xe2\x88\x92" "3.0");

    //  A mic: its clock as ever, and no end.
    model::RunRow mic;
    mic.id = "RUN00004";
    mic.kind = "mic";
    mic.state = "playing";
    mic.position = "5.0";
    mic.seconds = 5.0;
    CHECK (mic.elapsedWords() == "5.0");
    CHECK (mic.remainingWords().empty());

    //  And in the show's clock (§151, BKM).
    model::setShownTimeFormat (model::TimeFormat::clock);
    bed.rate = 1.0;
    CHECK (bed.elapsedWords() == "0:12.3");
    CHECK (bed.remainingWords() == "\xe2\x88\x92" "0:32.7");
}

TEST_CASE ("run pane: a click on a running cue's elapsed or remaining time makes it big across the column, until clicked again or its cue ends")
{
    ShownInSeconds shown;
    std::vector<std::string> aimed, killed;

    ui::RunPaneComponent::Actions actions;
    actions.aim = [&aimed] (const std::string& cueId) { aimed.push_back (cueId); };
    actions.kill = [&killed] (const std::string& runId) { killed.push_back (runId); };

    auto bed = soundAt ("RUN00001", 12.3, 45.0);

    model::RunRow mic;
    mic.id = "RUN00002";
    mic.cueId = "CUE00002";
    mic.cueName = "Voice";
    mic.kind = "mic";
    mic.state = "playing";

    ui::RunPaneComponent pane (model::Theme {}, actions);
    pane.setSize (450, 300);
    pane.show ({ bed, mic }, {});

    const auto row = juce::roundToInt (model::Theme {}.row * model::Theme {}.type);
    const auto unit = juce::roundToInt (model::Theme {}.type * 7.0);

    CHECK (pane.elapsedOf (0) == "12.3");
    CHECK (pane.remainingOf (0) == juce::String (juce::CharPointer_UTF8 ("\xe2\x88\x92" "32.7")));
    CHECK (pane.remainingOf (1).isEmpty());
    CHECK (pane.heightOfRow (0) == row);

    //  The elapsed cell, after the state: big, the row three lines taller, nothing aimed.
    const auto elapsedX = unit + unit * 6 + unit;
    pane.clickAt (elapsedX, row / 2);
    CHECK (pane.enlargedRun() == "RUN00001");
    CHECK (pane.enlargedWhich() == "elapsed");
    CHECK (pane.heightOfRow (0) == row * 4);
    CHECK (aimed.empty());

    //  Painted, the figure across the band.
    {
        juce::Image canvas (juce::Image::ARGB, 450, 300, true);
        juce::Graphics g (canvas);
        pane.paintEntireComponent (g, true);
    }

    //  The remaining cell, beside the cross: that one instead. The cross still kills.
    const auto remainingX = 450 - unit * 3 - unit;
    pane.clickAt (remainingX, row / 2);
    CHECK (pane.enlargedWhich() == "remaining");
    CHECK (killed.empty());

    //  A click on the band puts it back - and at its right end, where the cross is on a row, kills nothing.
    pane.clickAt (445, row * 2);
    CHECK (pane.enlargedRun().empty());
    CHECK (killed.empty());
    CHECK (pane.heightOfRow (0) == row);

    //  The same cell twice: big, then back.
    pane.clickAt (elapsedX, row / 2);
    pane.clickAt (elapsedX, row / 2);
    CHECK (pane.enlargedRun().empty());

    //  The menu's way (§4.11): the newest running cue with that time - the mic has none to count down.
    CHECK (pane.canEnlarge ("remaining"));
    CHECK (pane.enlargeNewest ("remaining"));
    CHECK (pane.enlargedRun() == "RUN00001");
    CHECK (pane.enlargeNewest ("remaining"));     // asked again: back
    CHECK (pane.enlargedRun().empty());
    CHECK (pane.enlargeNewest ("elapsed"));
    CHECK (pane.enlargedRun() == "RUN00001");    // the mic has no clock yet either

    //  It ends with its cue: done, or gone from the pane.
    bed.state = "done";
    pane.show ({ bed, mic }, {});
    CHECK (pane.enlargedRun().empty());

    bed.state = "playing";
    pane.show ({ bed, mic }, {});
    pane.enlargeTime ("RUN00001", "elapsed");
    pane.show ({ mic }, {});
    CHECK (pane.enlargedRun().empty());
}

//==============================================================================
/*  SCRUBBING A SCENE WITH LOOPS (2026-10-05, namespace draft §30.6, S8; item 10
    of the bug round), through the pane's own mouse handlers: a scene's strip is
    its round, the ghost stays inside it and is sent once, on release (the
    author's RB); a sound's ghost keeps to the stretch its ranges play and is
    sent as it moves; and a strip that will not scrub says why. */
namespace
{
    struct ScrubHand
    {
        explicit ScrubHand (juce::Component& surfaceToUse) : surface (surfaceToUse) {}

        juce::MouseEvent at (float x, float y, bool buttonDown, bool dragged) const
        {
            const auto now = juce::Time::getCurrentTime();
            const juce::Point<float> where { x, y };
            const auto mods = buttonDown ? juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier)
                                         : juce::ModifierKeys();

            return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), where, mods,
                                     juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f,
                                     &surface, &surface, now, where, now, 1, dragged);
        }

        void press (float x, float y)   { surface.mouseDown (at (x, y, true, false)); }
        void drag (float x, float y)    { surface.mouseDrag (at (x, y, true, true)); }
        void release (float x, float y) { surface.mouseUp (at (x, y, true, true)); }
        void hover (float x, float y)   { surface.mouseMove (at (x, y, false, false)); }

        juce::Component& surface;
    };
}

TEST_CASE ("run pane: a scene's strip is its round - the ghost stays in it and is sought once, on release")
{
    std::vector<std::pair<std::string, double>> sought;

    ui::RunPaneComponent::Actions actions;
    actions.seek = [&sought] (const std::string& runId, double seconds) { sought.emplace_back (runId, seconds); };

    //  A looping scene in its second round, 20 s to 30 s of its own clock, three seconds in.
    model::RunRow scene;
    scene.id = "RUN00001";
    scene.cueId = "CUE00001";
    scene.cueName = "Rain";
    scene.kind = "group";
    scene.state = "playing";
    scene.seekable = true;
    scene.seconds = 23.0;
    scene.position = "23.0";
    scene.roundFrom = 20.0;
    scene.roundLength = 10.0;
    scene.iteration = 2;
    scene.iterations = 3;

    ui::RunPaneComponent pane (model::Theme {}, actions);
    pane.setSize (450, 300);
    pane.show ({ scene }, {});

    ScrubHand hand { pane.rowsSurface() };
    const auto row = static_cast<float> (juce::roundToInt (model::Theme {}.row * model::Theme {}.type));
    const auto middle = row / 2.0f;

    //  Taken where it is: the ghost on the head, which is drawn over the round, three tenths in.
    hand.press (100.0f, middle);
    REQUIRE (pane.ghostX() >= 0);
    CHECK (pane.ghostSecond() == doctest::Approx (23.0));
    const auto left = pane.ghostX();

    //  Dragged right past the round's end: held there, and nothing sent while the hand moves.
    hand.drag (300.0f, middle);
    hand.drag (440.0f, middle);
    CHECK (pane.ghostSecond() == doctest::Approx (30.0));
    CHECK (pane.ghostX() > left);
    CHECK (sought.empty());

    //  And left past its start.
    hand.drag (5.0f, middle);
    CHECK (pane.ghostSecond() == doctest::Approx (20.0));
    CHECK (pane.ghostX() < left);
    CHECK (sought.empty());

    //  Let go a little way in: one seek, at the second the box said.
    hand.drag (60.0f, middle);
    const auto settled = pane.ghostSecond();
    CHECK (settled > 20.0);
    CHECK (settled < 30.0);

    juce::Image canvas (juce::Image::ARGB, 450, 300, true);
    {
        juce::Graphics g (canvas);
        pane.paintEntireComponent (g, true);
    }

    hand.release (60.0f, middle);
    REQUIRE (sought.size() == 1u);
    CHECK (sought[0].first == "RUN00001");
    CHECK (sought[0].second == doctest::Approx (settled));
    CHECK (pane.ghostX() == -1);

    /*  A ROUND THAT TURNS UNDER A HELD GHOST: the second sent is the ghost's
        place in the round the scene is in when the hand lets go - not a second
        of the round gone, which the engine would put at the new round's top. */
    sought.clear();
    hand.press (100.0f, middle);
    hand.drag (160.0f, middle);
    const auto intoRound = pane.ghostSecond() - 20.0;
    REQUIRE (intoRound > 3.0);

    scene.roundFrom = 30.0;
    scene.seconds = 30.2;
    scene.iteration = 3;
    pane.show ({ scene }, {});

    CHECK (pane.ghostSecond() == doctest::Approx (30.0 + intoRound));
    hand.release (160.0f, middle);
    REQUIRE (sought.size() == 1u);
    CHECK (sought[0].second == doctest::Approx (30.0 + intoRound));
}

TEST_CASE ("run pane: a sound's ghost keeps to the stretch its ranges play, and is sought as it moves")
{
    std::vector<std::pair<std::string, double>> sought;

    ui::RunPaneComponent::Actions actions;
    actions.seek = [&sought] (const std::string& runId, double seconds) { sought.emplace_back (runId, seconds); };

    /*  A 95 s file whose ranges play 10 s to 20 s, sounding at 15 s - the
        author's NADIA cue in miniature. Before S8 the ghost was drawn and held
        against the whole file: dragged to the strip's right end it sat a fifth
        of the way along, and the hand could send 95 s. */
    model::RangeRow first;
    first.in = 10.0;
    first.out = 14.0;

    model::RangeRow second = first;
    second.in = 14.0;
    second.out = 20.0;
    second.loops = 2;

    model::RunRow sound;
    sound.id = "RUN00002";
    sound.cueId = "CUE00002";
    sound.cueName = "Nadia";
    sound.kind = "media";
    sound.state = "playing";
    sound.seekable = true;
    sound.file = "nadia.wav";
    sound.length = 95.0;
    sound.playFrom = 10.0;
    sound.playTo = 20.0;
    sound.ranges = { first, second };
    sound.rangeIndex = 1;
    sound.rangeIteration = 2;
    sound.seconds = 15.0;
    sound.position = "15.0";

    ui::RunPaneComponent pane (model::Theme {}, actions);
    pane.setSize (450, 300);
    pane.show ({ sound }, {});

    ScrubHand hand { pane.rowsSurface() };
    const auto middle = static_cast<float> (juce::roundToInt (model::Theme {}.row * model::Theme {}.type)) / 2.0f;

    hand.press (100.0f, middle);
    const auto start = pane.ghostX();
    REQUIRE (start >= 0);

    //  Half the strip from where it was taken, near enough: the head moves as far as the hand.
    hand.drag (440.0f, middle);
    CHECK (pane.ghostSecond() == doctest::Approx (20.0));

    //  Sent as it moves, never past the ranges' end.
    REQUIRE_FALSE (sought.empty());
    CHECK (sought.back().first == "RUN00002");
    CHECK (sought.back().second <= 20.0 + 1.0e-9);

    //  At the strip's right end, where the ranges end - not a fifth of the way along.
    const auto right = pane.ghostX();
    CHECK (right > start + 150);

    hand.release (440.0f, middle);
    CHECK (pane.ghostX() == -1);
}

TEST_CASE ("run pane: a strip that will not scrub says why, with its cursor and its tooltip")
{
    std::vector<std::pair<std::string, double>> sought;

    ui::RunPaneComponent::Actions actions;
    actions.seek = [&sought] (const std::string& runId, double seconds) { sought.emplace_back (runId, seconds); };

    model::RunRow act;
    act.id = "RUN00003";
    act.cueId = "CUE00003";
    act.cueName = "Act one";
    act.kind = "group";
    act.state = "playing";
    act.seconds = 12.0;
    act.scrubRefusal = "A manual sequence is played by GO \xe2\x80\x94 it cannot be scrubbed";

    model::RunRow rain = act;
    rain.id = "RUN00004";
    rain.cueId = "CUE00004";
    rain.cueName = "Rain";
    rain.seekable = true;
    rain.scrubRefusal.clear();

    ui::RunPaneComponent pane (model::Theme {}, actions);
    pane.setSize (450, 300);
    pane.show ({ act, rain }, {});

    auto& surface = pane.rowsSurface();
    ScrubHand hand { surface };
    const auto row = static_cast<float> (juce::roundToInt (model::Theme {}.row * model::Theme {}.type));

    auto* tips = dynamic_cast<juce::TooltipClient*> (&surface);
    REQUIRE (tips != nullptr);

    //  Resting on the act's strip: the cursor that says no, and the words that say why.
    hand.hover (100.0f, row / 2.0f);
    CHECK (surface.getMouseCursor() == pane.refusedCursor());
    CHECK (tips->getTooltip() == juce::String (juce::CharPointer_UTF8 (act.scrubRefusal.c_str())));

    //  A drag on it: no ghost, nothing sent.
    hand.press (100.0f, row / 2.0f);
    hand.drag (300.0f, row / 2.0f);
    CHECK (pane.ghostX() == -1);
    hand.release (300.0f, row / 2.0f);
    CHECK (sought.empty());

    //  On the scene that scrubs: the left-right arrows, and no words.
    hand.hover (100.0f, row + row / 2.0f);
    CHECK (surface.getMouseCursor() == juce::MouseCursor (juce::MouseCursor::LeftRightResizeCursor));
    CHECK (tips->getTooltip().isEmpty());
}

//==============================================================================
TEST_CASE ("eq panel: the numbers are drawn, a box writes one row, a switch writes a flag, Flat is one command")
{
    /*  PHASE 9a's editor for the nineteen rows. What the hand shapes is
        written to the cue's own rows through node.set - a decision the show
        keeps - and the numbers are always drawn beside the field (§4.8). */
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::string> resets;

    ui::EqPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text)
    { written.emplace_back (address, text); };

    actions.reset = [&] (const std::string& cueId) { resets.push_back (cueId); };

    ui::EqPanelComponent panel (model::Theme {}, actions);
    panel.setSize (720, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::eq, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.eq.present = true;
    reading.eq.settings.band[1] = { wfg::audio::EqSettings::Shape::peak, 1000.0f, 6.0f, 1.0f };

    panel.show (reading);

    juce::Image canvas (juce::Image::ARGB, 720, 220, true);
    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, true);
    }

    /*  THE NUMBER BOXES: the two filters' frequencies, then frequency, gain
        and width for four bands - fourteen, in that order. */
    std::vector<juce::Label*> boxes;

    for (auto* child : panel.getChildren())
        if (auto* label = dynamic_cast<juce::Label*> (child))
            boxes.push_back (label);

    REQUIRE (boxes.size() == 14);
    CHECK (boxes[0]->getText() == "80");          // the high-pass, at its default
    CHECK (boxes[2]->getText() == "100");         // band one's frequency, at its default
    CHECK (boxes[5]->getText() == "1000");        // band two's frequency
    CHECK (boxes[6]->getText() == "6");           // and its gain
    CHECK (boxes[7]->getText() == "1");           // and its width

    SUBCASE ("typing into a box writes that one row, and nothing else")
    {
        boxes[6]->setText ("3", juce::sendNotificationSync);

        REQUIRE (written.size() == 1);
        CHECK (written[0].first == "/godot/cue/CUE00001/eqB2Gain");
        CHECK (written[0].second == "3");
        CHECK (resets.empty());
    }

    SUBCASE ("a number outside the row's range is clamped before it is sent")
    {
        boxes[6]->setText ("40", juce::sendNotificationSync);

        REQUIRE (written.size() == 1);
        CHECK (written[0].first == "/godot/cue/CUE00001/eqB2Gain");
        CHECK (written[0].second == "24");
    }

    SUBCASE ("a box reads what a person types, unit and all")
    {
        /*  spatcore's typed reader: the unit is not a mistake, "k" is
            thousands, a comma is a decimal point - and a text with no
            number in it writes nothing, because nought is a real gain. */
        boxes[5]->setText ("2.5 kHz", juce::sendNotificationSync);
        boxes[6]->setText ("-3 dB", juce::sendNotificationSync);
        boxes[7]->setText ("1,5", juce::sendNotificationSync);
        boxes[6]->setText ("loud", juce::sendNotificationSync);

        REQUIRE (written.size() == 3);
        CHECK (written[0] == std::pair<std::string, std::string> ("/godot/cue/CUE00001/eqB2Freq", "2500"));
        CHECK (written[1] == std::pair<std::string, std::string> ("/godot/cue/CUE00001/eqB2Gain", "-3"));
        CHECK (written[2] == std::pair<std::string, std::string> ("/godot/cue/CUE00001/eqB2Q", "1.5"));
    }

    SUBCASE ("a switch writes a flag")
    {
        juce::Button* highPass = nullptr;

        for (auto* button : buttonsUnder (panel))
            if (button->getButtonText() == "High-pass")
                highPass = button;

        REQUIRE (highPass != nullptr);
        highPass->setToggleState (true, juce::dontSendNotification);
        highPass->onClick();

        REQUIRE (written.size() == 1);
        CHECK (written[0].first == "/godot/cue/CUE00001/eqHpf");
        CHECK (written[0].second == "true");
    }

    SUBCASE ("a band's own switch writes its flag, off keeping its numbers (2026-09-25)")
    {
        juce::Button* bandTwo = nullptr;

        for (auto* button : buttonsUnder (panel))
            if (button->getTooltip().startsWith ("Whether band 2 is in"))
                bandTwo = button;

        REQUIRE (bandTwo != nullptr);
        CHECK (bandTwo->getToggleState());

        bandTwo->setToggleState (false, juce::dontSendNotification);
        bandTwo->onClick();

        REQUIRE (written.size() == 1);
        CHECK (written[0].first == "/godot/cue/CUE00001/eqB2On");
        CHECK (written[0].second == "false");
    }

    SUBCASE ("Flat is one command on the cue, and writes no row itself")
    {
        juce::Button* flat = nullptr;

        for (auto* button : buttonsUnder (panel))
            if (button->getButtonText() == "Flat")
                flat = button;

        REQUIRE (flat != nullptr);
        flat->onClick();

        REQUIRE (resets.size() == 1);
        CHECK (resets[0] == "CUE00001");
        CHECK (written.empty());
    }

    SUBCASE ("a cue with no EQ says so rather than drawing an empty field")
    {
        model::FootReading memo;
        memo.subject = { model::Subject::Kind::eq, "CUE00002" };
        memo.cueKind = "memo";
        memo.eq.present = false;
        memo.eq.notice = "Only a media cue has an EQ.";

        panel.show (memo);

        std::vector<juce::Label*> none;

        for (auto* child : panel.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child))
                none.push_back (label);

        CHECK (none.empty());
        CHECK (buttonsUnder (panel).empty());

        juce::Image blank (juce::Image::ARGB, 720, 220, true);
        juce::Graphics g (blank);
        panel.paintEntireComponent (g, true);
    }
}

TEST_CASE ("eq panel: a dragged point follows the hand, however often the reading comes back")
{
    /*  The author, 2026-09-25: "The Eq points move in very large increments
        when using the mouse on the graph. Same with touch." The drag took the
        handle from the reading, which the drag's own writes move - so each
        pass added the whole movement again and the point ran away from the
        hand. Here the reading comes back with every write, as it does live. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::EqPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text)
    { written.emplace_back (address, text); };

    ui::EqPanelComponent panel (model::Theme {}, actions);
    panel.setSize (720, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::eq, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.eq.present = true;
    reading.eq.settings.band[1] = { wfg::audio::EqSettings::Shape::peak, 1000.0f, 0.0f, 1.0f };

    panel.show (reading);

    const auto lastOf = [&written] (const std::string& row)
    {
        for (auto at = written.rbegin(); at != written.rend(); ++at)
            if (at->first == "/godot/cue/CUE00001/" + row)
                return wfg::osc::parseDouble (at->second).value_or (std::nan (""));   // never the locale's

        return std::nan ("");
    };

    //  What the engine publishes after each write: the band where it was put.
    const auto publish = [&]
    {
        reading.eq.settings.band[1].freq = static_cast<float> (lastOf ("eqB2Freq"));
        reading.eq.settings.band[1].gain = static_cast<float> (lastOf ("eqB2Gain"));
        panel.show (reading);
    };

    const auto from = panel.handlePosition (1);
    panel.beginDrag (from);

    panel.dragTo (from + juce::Point<float> (20.0f, 0.0f), false);
    const auto first = std::log2 (lastOf ("eqB2Freq") / 1000.0);
    publish();

    panel.dragTo (from + juce::Point<float> (40.0f, 0.0f), false);
    const auto second = std::log2 (lastOf ("eqB2Freq") / 1000.0);
    publish();

    panel.dragTo (from + juce::Point<float> (60.0f, 0.0f), false);
    const auto third = std::log2 (lastOf ("eqB2Freq") / 1000.0);

    /*  FREQUENCY IS LOGARITHMIC ACROSS THE FIELD, so twice the pointer's
        travel is twice the octaves - and not three times, then six, which is
        what adding the movement to a published value that already held it
        came to. Whole hertz rounding is the tolerance. */
    REQUIRE (first > 0.0);
    CHECK (second == doctest::Approx (2.0 * first).epsilon (0.02));
    CHECK (third == doctest::Approx (3.0 * first).epsilon (0.02));

    //  And the handle is drawn where the hand is, not ahead of it.
    CHECK (std::abs (panel.handlePosition (1).x - (from.x + 60.0f)) <= 1.0f);

    /*  SHIFT MID-DRAG IS A CHANGE OF SPEED, NOT A JUMP: the fine drag starts
        from where the handle is, a tenth of the movement from there on. */
    publish();
    panel.dragTo (from + juce::Point<float> (60.0f, 0.0f), true);
    const auto still = std::log2 (lastOf ("eqB2Freq") / 1000.0);
    CHECK (still == doctest::Approx (third).epsilon (0.02));

    //  A hundred pixels at a tenth is ten: half of one of the twenty-pixel steps above.
    panel.dragTo (from + juce::Point<float> (160.0f, 0.0f), true);
    const auto fine = std::log2 (lastOf ("eqB2Freq") / 1000.0);
    CHECK (fine - third == doctest::Approx (0.5 * (third - second)).epsilon (0.1));

    panel.endDrag();
}

TEST_CASE ("eq panel: on one cue a band dragged is one write a frame too, its frequency and gain together")
{
    /*  Two `node.set`s a frame on two addresses taking turns never joined into
        one step of Undo; one `node.setMany` of the same two addresses does
        (namespace draft §30.11). */
    std::vector<std::vector<std::pair<std::string, std::string>>> sets;
    std::vector<std::pair<std::string, std::string>> written;

    ui::EqPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.setMany = [&] (const std::vector<std::pair<std::string, std::string>>& writes) { sets.push_back (writes); };

    ui::EqPanelComponent panel (model::Theme {}, actions);
    panel.setSize (720, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::eq, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.eq.present = true;
    reading.eq.settings.band[1] = { wfg::audio::EqSettings::Shape::peak, 1000.0f, 0.0f, 1.0f };

    panel.show (reading);

    const auto from = panel.handlePosition (1);
    panel.beginDrag (from);
    panel.dragTo (from + juce::Point<float> (20.0f, -15.0f), false);
    panel.dragTo (from + juce::Point<float> (40.0f, -30.0f), false);
    panel.endDrag();

    CHECK (written.empty());
    REQUIRE (sets.size() == 2u);

    for (const auto& frame : sets)
    {
        REQUIRE (frame.size() == 2u);
        CHECK (frame[0].first == "/godot/cue/CUE00001/eqB2Freq");
        CHECK (frame[1].first == "/godot/cue/CUE00001/eqB2Gain");
        CHECK (wfg::osc::parseDouble (frame[0].second).value_or (0.0) > 1000.0);   // never the locale's
        CHECK (wfg::osc::parseDouble (frame[1].second).value_or (0.0) > 0.0);
    }
}

TEST_CASE ("eq panel: over several cues a band dragged is one write a frame - its frequency for all, its gain moved from each one's own")
{
    /*  Namespace draft §30.11, TL: the band's frequency the same on every
        picked cue, its gain moved by what the anchor's has moved, from where
        each stood when the hand went down; a switch the same for all. */
    std::vector<std::vector<std::pair<std::string, std::string>>> sets;
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::string> flattened;

    ui::EqPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.setMany = [&] (const std::vector<std::pair<std::string, std::string>>& writes) { sets.push_back (writes); };
    actions.reset = [&] (const std::string& cueId) { flattened.push_back (cueId); };

    ui::EqPanelComponent panel (model::Theme {}, actions);
    panel.setSize (720, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::eq, "CUE0000B" };
    reading.cues = { "CUE0000B", "CUE0000A" };
    reading.picked = 2;
    reading.cueName = "2 cues";
    reading.cueKind = "media";
    reading.eq.present = true;
    reading.eq.settings.band[1] = { wfg::audio::EqSettings::Shape::peak, 1000.0f, 0.0f, 1.0f };

    auto other = reading.eq;
    other.settings.band[1] = { wfg::audio::EqSettings::Shape::peak, 4000.0f, 3.0f, 1.0f };
    reading.eqs = { reading.eq, other };

    panel.show (reading);

    const auto from = panel.handlePosition (1);
    panel.beginDrag (from);
    panel.dragTo (from + juce::Point<float> (20.0f, -15.0f), false);
    panel.endDrag();

    CHECK (written.empty());
    REQUIRE (sets.size() == 1u);

    std::map<std::string, double> frame;

    for (const auto& [address, text] : sets[0])
        frame[address] = wfg::osc::parseDouble (text).value_or (std::nan (""));   // never the locale's

    REQUIRE (frame.size() == 4u);

    //  One frequency for both, wherever each stood.
    CHECK (frame.at ("/godot/cue/CUE0000B/eqB2Freq") == doctest::Approx (frame.at ("/godot/cue/CUE0000A/eqB2Freq")));
    CHECK (frame.at ("/godot/cue/CUE0000B/eqB2Freq") > 1000.0);

    //  The gain: the anchor's move, added to each one's own.
    const auto moved = frame.at ("/godot/cue/CUE0000B/eqB2Gain");
    CHECK (moved > 0.0);
    CHECK (frame.at ("/godot/cue/CUE0000A/eqB2Gain") == doctest::Approx (3.0 + moved).epsilon (0.02));

    //  A switch: the same for both, one write. Flat: each cue's own reset.
    sets.clear();
    panel.show (reading);

    for (auto* child : panel.getChildren())
        if (auto* toggle = dynamic_cast<juce::ToggleButton*> (child); toggle != nullptr && toggle->getButtonText() == "High-pass")
            toggle->setToggleState (true, juce::sendNotificationSync);

    REQUIRE (sets.size() == 1u);
    REQUIRE (sets[0].size() == 2u);
    CHECK (sets[0][0] == std::pair<std::string, std::string> { "/godot/cue/CUE0000B/eqHpf", "true" });
    CHECK (sets[0][1] == std::pair<std::string, std::string> { "/godot/cue/CUE0000A/eqHpf", "true" });

    for (auto* child : panel.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "Flat")
            button->onClick();

    CHECK (flattened == std::vector<std::string> { "CUE0000B", "CUE0000A" });
}

TEST_CASE ("eq panel: two fingers pinch a band's width, closing them narrows it, and the band taken is ringed")
{
    /*  The author, 2026-09-25: "Touch gestures on the EQ are not working",
        "Pinch widens and this feels reversed", and "having a circle around
        the one being edited". Fingers are driven as the mouse handlers drive
        them, by their index. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::EqPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text)
    { written.emplace_back (address, text); };

    ui::EqPanelComponent panel (model::Theme {}, actions);
    panel.setSize (720, 220);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::eq, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.eq.present = true;
    reading.eq.settings.band[1] = { wfg::audio::EqSettings::Shape::peak, 1000.0f, 6.0f, 1.0f };

    panel.show (reading);

    const auto lastQ = [&written]
    {
        for (auto at = written.rbegin(); at != written.rend(); ++at)
            if (at->first == "/godot/cue/CUE00001/eqB2Q")
                return wfg::osc::parseDouble (at->second).value_or (std::nan (""));   // never the locale's

        return std::nan ("");
    };

    //  Nothing is ringed until a hand takes something, and a press on a handle rings it.
    CHECK (panel.editedHandle() == -1);

    const auto centre = panel.handlePosition (1);
    panel.fingerDown (0, centre);
    CHECK (panel.editedHandle() == 1);
    panel.fingerUp (0);

    //  Still ringed once the hand is gone - the wheel acts on it - and a press on nothing lets it go.
    CHECK (panel.editedHandle() == 1);
    panel.fingerDown (0, { 2.0f, 2.0f });
    panel.fingerUp (0);
    CHECK (panel.editedHandle() == -1);

    /*  TWO FINGERS either side of the band, sixty pixels apart, on no handle:
        the pinch takes the band nearest their middle, and rings it. */
    const juce::Point<float> half { 30.0f, 0.0f };
    panel.fingerDown (0, centre - half);
    panel.fingerDown (1, centre + half);
    CHECK (panel.editedHandle() == 1);

    //  CLOSED TO HALF THE DISTANCE: twice the Q, a narrower band.
    panel.fingerMoved (0, centre - half * 0.5f, false);
    panel.fingerMoved (1, centre + half * 0.5f, false);
    CHECK (lastQ() == doctest::Approx (2.0));

    //  SPREAD TO TWICE IT: half the Q, a wider band - measured from where the pinch began.
    panel.fingerMoved (0, centre - half * 2.0f, false);
    panel.fingerMoved (1, centre + half * 2.0f, false);
    CHECK (lastQ() == doctest::Approx (0.5));

    //  LIFTING ONE ENDS THE PINCH, and the finger left drags nothing.
    const auto writes = written.size();
    panel.fingerUp (1);
    panel.fingerMoved (0, centre + juce::Point<float> (-100.0f, 40.0f), false);
    CHECK (written.size() == writes);
    panel.fingerUp (0);

    CHECK (panel.editedHandle() == 1);
}

namespace
{
    /*  A CHILD OF THE PICTURE PANEL found by what it says, the way a hand finds it. */
    template <typename Kind>
    Kind* childSaying (juce::Component& parent, const juce::String& words)
    {
        for (auto* child : parent.getChildren())
            if (auto* found = dynamic_cast<Kind*> (child))
            {
                if constexpr (std::is_base_of_v<juce::Button, Kind>)
                {
                    if (found->getButtonText() == words)
                        return found;
                }
                else if constexpr (std::is_base_of_v<juce::Label, Kind>)
                {
                    if (found->getText() == words)
                        return found;
                }
            }

        return nullptr;
    }

    model::FootReading keyedPicture (const std::string& key)
    {
        model::FootReading reading;
        reading.subject = { model::Subject::Kind::picture, "CUE00001" };
        reading.cueName = "Actor on green";
        reading.cueKind = "video";
        reading.picture.cueId = "CUE00001";
        reading.picture.source = "picture";
        reading.picture.canvas = "CANVAS01";
        reading.picture.key = key;
        reading.picture.keyLevel = 40.0;
        reading.picture.keySoftness = 10.0;
        reading.picture.paint = "#FF8000";
        return reading;
    }
}

TEST_CASE ("picture panel: a keyed picture's pick says so in words, and its Key page shows what that key reads (§61)")
{
    ui::PicturePanelComponent::Actions actions;
    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    //  Not keyed: the pick says Key, and the Grade page is the one showing.
    panel.show (keyedPicture ("none"), nullptr);
    REQUIRE (childSaying<juce::TextButton> (panel, "Key") != nullptr);
    REQUIRE (childSaying<juce::Label> (panel, "contrast") != nullptr);
    CHECK (childSaying<juce::Label> (panel, "contrast")->isVisible());

    //  A green screen: the pick says so in words (§4.8), and its page reads the screen and the spill.
    panel.show (keyedPicture ("colour"), nullptr);
    auto* pick = childSaying<juce::TextButton> (panel, "Key (on)");
    REQUIRE (pick != nullptr);
    pick->onClick();

    CHECK_FALSE (childSaying<juce::Label> (panel, "contrast")->isVisible());
    REQUIRE (childSaying<juce::Label> (panel, "spill") != nullptr);
    CHECK (childSaying<juce::Label> (panel, "spill")->isVisible());
    CHECK (childSaying<juce::Label> (panel, "cut at")->isVisible());
    REQUIRE (childSaying<juce::Label> (panel, "screen #00FF00") != nullptr);
    CHECK (childSaying<juce::Label> (panel, "screen #00FF00")->isVisible());

    //  Brightness as a shape: its colour is the paint, and there is no spill.
    panel.show (keyedPicture ("matte"), nullptr);
    CHECK_FALSE (childSaying<juce::Label> (panel, "spill")->isVisible());
    REQUIRE (childSaying<juce::Label> (panel, "colour #FF8000") != nullptr);
    CHECK (childSaying<juce::Label> (panel, "colour #FF8000")->isVisible());

    //  Its alpha switched off and no key: still keyed, still said.
    auto solid = keyedPicture ("none");
    solid.picture.useAlpha = false;
    panel.show (solid, nullptr);
    CHECK (childSaying<juce::TextButton> (panel, "Key (on)") != nullptr);
    CHECK_FALSE (childSaying<juce::Label> (panel, "cut at")->isVisible());

    /*  A PICTURE OF IT, when somebody asks (WFG_SNAPSHOT_DIR): the green
        screen's page and the shape's. */
    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isEmpty())
        return;

    for (const auto* key : { "colour", "matte" })
    {
        panel.show (keyedPicture (key), nullptr);
        const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile (juce::String ("picture-panel-key-") + key + ".png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("picture panel: a text cue's words where the fit is, and its style in the colour column (§61)")
{
    ui::PicturePanelComponent::Actions actions;
    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    auto reading = keyedPicture ("none");
    reading.cueName = "Title";
    reading.picture.source = "text";
    reading.picture.words = "Act One\nThe forest";
    reading.picture.paint = "#FFFFFF";
    reading.picture.outline = 4.0;
    reading.picture.outlineColour = "#102030";
    reading.picture.align = "left";
    panel.show (reading, nullptr);

    //  No fit, no grade, no key: the words and their style.
    REQUIRE (childSaying<juce::TextButton> (panel, "fit") != nullptr);
    CHECK_FALSE (childSaying<juce::TextButton> (panel, "fit")->isVisible());
    const auto* keyPick = childSaying<juce::TextButton> (panel, "Key");
    CHECK ((keyPick == nullptr || ! keyPick->isVisible()));
    CHECK_FALSE (childSaying<juce::Label> (panel, "contrast")->isVisible());
    CHECK (childSaying<juce::Label> (panel, "letters")->isVisible());
    CHECK (childSaying<juce::Label> (panel, "glow")->isVisible());
    REQUIRE (childSaying<juce::TextButton> (panel, "Left") != nullptr);
    CHECK (childSaying<juce::TextButton> (panel, "Left")->getToggleState());
    CHECK_FALSE (childSaying<juce::TextButton> (panel, "Centre")->getToggleState());

    juce::TextEditor* words = nullptr;

    for (auto* child : panel.getChildren())
        if (auto* editor = dynamic_cast<juce::TextEditor*> (child))
            words = editor;

    REQUIRE (words != nullptr);
    CHECK (words->isVisible());
    CHECK (words->getText() == "Act One\nThe forest");

    //  A picture again: the fit back, the words gone.
    panel.show (keyedPicture ("none"), nullptr);
    CHECK (childSaying<juce::TextButton> (panel, "fit")->isVisible());
    CHECK_FALSE (words->isVisible());

    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isEmpty())
        return;

    panel.show (reading, nullptr);
    const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
    const juce::File file { juce::File (dir).getChildFile ("picture-panel-text.png") };
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    juce::FileOutputStream out { file };
    REQUIRE (out.openedOk());

    juce::PNGImageFormat png;
    CHECK (png.writeImageToStream (picture, out));
    MESSAGE ("wrote " << file.getFullPathName().toStdString());
}

namespace
{
    juce::ComboBox* fontMenuOf (juce::Component& panel)
    {
        for (auto* child : panel.getChildren())
            if (auto* menu = dynamic_cast<juce::ComboBox*> (child))
                for (int at = 0; at < menu->getNumItems(); ++at)
                    if (menu->getItemText (at) == "System sans-serif")
                        return menu;
        return nullptr;
    }

    int itemNamed (const juce::ComboBox& menu, const juce::String& text)
    {
        for (int at = 0; at < menu.getNumItems(); ++at)
            if (menu.getItemText (at) == text)
                return at;
        return -1;
    }
}

TEST_CASE ("picture panel: a text cue's font menu lists the show's fonts above this machine's, carries the cue's font through its action, and follows the job in its head (§62, ALA)")
{
    std::vector<std::pair<std::string, bool>> carried;
    std::vector<juce::String> said;

    ui::PicturePanelComponent::Actions actions;
    actions.carryFont = [&carried] (const std::string& family, bool restricted, bool) { carried.emplace_back (family, restricted); };
    actions.say = [&said] (const juce::String& sentence) { said.push_back (sentence); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    auto installed = juce::Font::findAllTypefaceNames();
    installed.sortNatural();
    REQUIRE_FALSE (installed.isEmpty());
    const auto family = installed[0].toStdString();

    auto reading = keyedPicture ("none");
    reading.picture.source = "text";
    reading.picture.words = "Act One";
    reading.picture.font = family;
    reading.picture.carried = { { "Stage Sans Carried", "Regular, Bold", false, false } };
    panel.show (reading, nullptr);

    auto* menu = fontMenuOf (panel);
    REQUIRE (menu != nullptr);

    //  The show's fonts first, under their heading; this machine's after; the cue's font picked.
    const auto inShow = itemNamed (*menu, "Stage Sans Carried");
    const auto here = itemNamed (*menu, installed[0]);
    REQUIRE (inShow >= 0);
    REQUIRE (here >= 0);
    CHECK (inShow < here);
    CHECK (menu->getText() == installed[0]);

    //  Its installed font can be carried; it cannot be taken out, the show not carrying it.
    const auto carryAt = itemNamed (*menu, "Carry it in the show");
    const auto removeAt = itemNamed (*menu, "Remove it from the show");
    REQUIRE (carryAt >= 0);
    REQUIRE (removeAt >= 0);
    REQUIRE (itemNamed (*menu, "Add a font file...") >= 0);
    CHECK (menu->isItemEnabled (menu->getItemId (carryAt)));
    CHECK_FALSE (menu->isItemEnabled (menu->getItemId (removeAt)));

    //  Carried: the action asked, the cue's font picked again, nothing written to the cue.
    menu->setSelectedId (menu->getItemId (carryAt), juce::sendNotificationSync);
    REQUIRE (carried.size() == 1u);
    CHECK (carried[0].first == family);
    CHECK_FALSE (carried[0].second);
    CHECK (menu->getText() == installed[0]);

    //  Another's job done first - another client's - is not this panel's to say.
    reading.picture.fontsJob = "1\tdone\tadd\tsomebody else's.ttf\tcarried\tx.ttf";
    panel.show (reading, nullptr);
    CHECK (said.empty());

    //  The engine at work on this one, then done: said in the head, and the family now the show's.
    reading.picture.fontsJob = "2\tworking\tcarry\t" + family + "\t\t";
    panel.show (reading, nullptr);
    REQUIRE_FALSE (said.empty());
    CHECK (said.back() == juce::String ("Carrying ") + installed[0] + " in the show...");

    reading.picture.fontsJob = "2\tdone\tcarry\t" + family + "\tcarried\tone.ttf";
    reading.picture.carried.push_back ({ family, "Regular", false, false });
    panel.show (reading, nullptr);
    CHECK (said.back() == installed[0] + " carried in the show");

    menu = fontMenuOf (panel);
    REQUIRE (menu != nullptr);
    //  Listed once, now among the show's (a heading is no item: it follows the show's first family).
    CHECK (itemNamed (*menu, installed[0]) == itemNamed (*menu, "Stage Sans Carried") + 1);
    int times = 0;
    for (int at = 0; at < menu->getNumItems(); ++at)
        times += menu->getItemText (at) == installed[0] ? 1 : 0;
    CHECK (times == 1);
    CHECK_FALSE (menu->isItemEnabled (menu->getItemId (itemNamed (*menu, "Carry it in the show"))));
    CHECK (menu->isItemEnabled (menu->getItemId (itemNamed (*menu, "Remove it from the show"))));

    //  And a later one, this panel waiting for nothing, is not said either.
    const auto before = said.size();
    reading.picture.fontsJob = "3\tdone\tadd\tsomebody else's.ttf\tcarried\tx.ttf";
    panel.show (reading, nullptr);
    CHECK (said.size() == before);

    //  Under the lock nothing is done with fonts.
    reading.picture.locked = true;
    reading.picture.font = "Elsewhere Grotesk";
    panel.show (reading, nullptr);
    menu = fontMenuOf (panel);
    CHECK_FALSE (menu->isItemEnabled (menu->getItemId (itemNamed (*menu, "Add a font file..."))));
    CHECK (itemNamed (*menu, "Elsewhere Grotesk (not in the show, not on this machine)") >= 0);

    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});
    if (dir.isEmpty())
        return;

    reading.picture.locked = false;
    reading.picture.font = family;
    panel.show (reading, nullptr);
    const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
    const juce::File file { juce::File (dir).getChildFile ("picture-panel-fonts.png") };
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::FileOutputStream out { file };
    REQUIRE (out.openedOk());
    juce::PNGImageFormat png;
    CHECK (png.writeImageToStream (picture, out));
    MESSAGE ("wrote " << file.getFullPathName().toStdString());
}

TEST_CASE ("picture panel: a text cue's fields picked beside the font, each typed and sent at once, under the lock too (§61, AKM)")
{
    std::vector<std::pair<std::string, std::string>> sent;

    ui::PicturePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& text) { sent.emplace_back (address, text); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    auto reading = keyedPicture ("none");
    reading.picture.source = "text";
    reading.picture.words = "{home} - {away}";
    reading.picture.fields = { { "home", "3", "/godot/text/home" }, { "away", "", "/godot/text/away" } };
    reading.picture.locked = true;
    panel.show (reading, nullptr);

    //  The style first; the pick says how many fields there are.
    auto* pick = childSaying<juce::TextButton> (panel, "Fields (2)");
    REQUIRE (pick != nullptr);
    CHECK (childSaying<juce::Label> (panel, "letters")->isVisible());
    pick->onClick();

    //  Its fields: the style gone, each blank's name, its value, Copy.
    CHECK_FALSE (childSaying<juce::Label> (panel, "letters")->isVisible());
    REQUIRE (childSaying<juce::Label> (panel, "home") != nullptr);
    CHECK (childSaying<juce::Label> (panel, "home")->isVisible());
    CHECK (childSaying<juce::TextButton> (panel, "Style") != nullptr);

    juce::TextEditor* home = nullptr;

    for (auto* child : panel.getChildren())
        if (auto* editor = dynamic_cast<juce::TextEditor*> (child); editor != nullptr && editor->isVisible()
              && editor->getText() == "3")
            home = editor;

    REQUIRE (home != nullptr);

    //  Under the lock: still open, and sent at once.
    CHECK (home->isEnabled());
    home->setText ("4", false);
    REQUIRE (home->onReturnKey != nullptr);
    home->onReturnKey();
    REQUIRE (sent.size() == 1u);
    CHECK (sent.front() == std::pair<std::string, std::string> { "/godot/text/home", "4" });

    //  Unchanged, nothing is sent.
    reading.picture.fields[0].value = "4";
    panel.show (reading, nullptr);
    home->onReturnKey();
    CHECK (sent.size() == 1u);

    /*  Copy names the address it puts on the clipboard - not pressed here,
        which would take the clipboard of whoever runs the tests. */
    auto* copy = childSaying<juce::TextButton> (panel, "Copy");
    REQUIRE (copy != nullptr);
    CHECK (copy->getTooltip() == "Copy /godot/text/home");

    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isEmpty())
        return;

    const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
    const juce::File file { juce::File (dir).getChildFile ("picture-panel-fields.png") };
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    juce::FileOutputStream out { file };
    REQUIRE (out.openedOk());

    juce::PNGImageFormat png;
    CHECK (png.writeImageToStream (picture, out));
    MESSAGE ("wrote " << file.getFullPathName().toStdString());
}

TEST_CASE ("picture panel: a blur cue's amount, its whole canvas or a shape, its outline's feather and inside-out (§61, AKN)")
{
    std::vector<std::pair<std::string, std::string>> sent;

    ui::PicturePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& text) { sent.emplace_back (address, text); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    auto reading = keyedPicture ("none");
    reading.picture.source = "blur";
    reading.picture.blur = 45.0;
    panel.show (reading, nullptr);

    //  No fit, no grade: the amount, the choice of outline, its feather and inside-out.
    CHECK_FALSE (childSaying<juce::TextButton> (panel, "fit")->isVisible());
    REQUIRE (childSaying<juce::Label> (panel, "blur") != nullptr);
    CHECK (childSaying<juce::Label> (panel, "blur")->isVisible());
    CHECK (childSaying<juce::Label> (panel, "feather")->isVisible());

    //  No outline: the whole canvas, said by its button; a shape asked for writes a square.
    auto* whole = childSaying<juce::TextButton> (panel, "Whole canvas");
    auto* shape = childSaying<juce::TextButton> (panel, "A shape");
    REQUIRE (whole != nullptr);
    REQUIRE (shape != nullptr);
    CHECK (whole->getToggleState());
    CHECK_FALSE (shape->getToggleState());

    shape->onClick();
    REQUIRE (sent.size() == 1u);
    CHECK (sent.back().first == "/godot/cue/CUE00001/shape");
    CHECK (sent.back().second == "0.25 0.25 0.75 0.25 0.75 0.75 0.25 0.75");

    reading.picture.shape = { { 0.25, 0.25 }, { 0.75, 0.25 }, { 0.75, 0.75 }, { 0.25, 0.75 } };
    panel.show (reading, nullptr);
    CHECK (shape->getToggleState());
    whole->onClick();
    CHECK (sent.back().second.empty());

    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isEmpty())
        return;

    const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
    const juce::File file { juce::File (dir).getChildFile ("picture-panel-blur.png") };
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    juce::FileOutputStream out { file };
    REQUIRE (out.openedOk());

    juce::PNGImageFormat png;
    CHECK (png.writeImageToStream (picture, out));
    MESSAGE ("wrote " << file.getFullPathName().toStdString());
}

TEST_CASE ("picture panel: on a fade, only what a fade moves, each ticked or not, written through the fade's door (§94)")
{
    std::vector<std::pair<std::string, std::string>> sent;

    ui::PicturePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& text) { sent.emplace_back (address, text); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    //  A fade on a movie that takes it to 150 %.
    auto reading = keyedPicture ("none");
    reading.subject = { model::Subject::Kind::picture, "FADE0001" };
    reading.cueKind = "fade";
    reading.picture.source = "movie";
    reading.picture.fadeId = "FADE0001";
    reading.picture.fadeMoves = { { "scale", 150.0 } };
    reading.picture.scale = 150.0;
    panel.show (reading, nullptr);

    //  The cue's look is not drawn: no fit, no grade, no flips.
    CHECK_FALSE (childSaying<juce::TextButton> (panel, "fit")->isVisible());
    CHECK_FALSE (childSaying<juce::Label> (panel, "contrast")->isVisible());
    CHECK_FALSE (childSaying<juce::ToggleButton> (panel, "Flip across")->isVisible());

    //  What a fade moves on a movie: how solid, its place, size and turn, its speed.
    for (const auto* words : { "opacity", "size", "across", "up", "turn", "speed" })
    {
        INFO (words);
        REQUIRE (childSaying<juce::Label> (panel, words) != nullptr);
        CHECK (childSaying<juce::Label> (panel, words)->isVisible());
    }

    CHECK_FALSE (childSaying<juce::Label> (panel, "blur")->isVisible());

    //  The size moves, in words; the rest stays.
    auto* moves = childSaying<juce::ToggleButton> (panel, "moves");
    REQUIRE (moves != nullptr);
    CHECK (moves->getToggleState());

    //  Cleared, the pair goes from the fade.
    moves->setToggleState (false, juce::dontSendNotification);
    moves->onClick();
    REQUIRE_FALSE (sent.empty());
    CHECK (sent.back().first == "/godot/cue/FADE0001/moves/video/scale");
    CHECK (sent.back().second.empty());

    //  The first that stays is how solid: ticked, it is moved to where it stands.
    auto* stays = childSaying<juce::ToggleButton> (panel, "stays");
    REQUIRE (stays != nullptr);
    stays->setToggleState (true, juce::dontSendNotification);
    stays->onClick();
    CHECK (sent.back().first == "/godot/cue/FADE0001/moves/video/opacity");
    CHECK (sent.back().second == "100");

    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isEmpty())
        return;

    const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
    const juce::File file { juce::File (dir).getChildFile ("picture-panel-fade.png") };
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    juce::FileOutputStream out { file };
    REQUIRE (out.openedOk());

    juce::PNGImageFormat png;
    CHECK (png.writeImageToStream (picture, out));
    MESSAGE ("wrote " << file.getFullPathName().toStdString());
}

TEST_CASE ("picture panel: a fade's Grading section shows the grade's four numbers alone, ticked through the fade's door (§155)")
{
    std::vector<std::pair<std::string, std::string>> sent;

    ui::PicturePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& text) { sent.emplace_back (address, text); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    //  A fade on a still that takes its saturation to nought.
    auto reading = keyedPicture ("none");
    reading.subject = { model::Subject::Kind::grade, "FADE0001" };
    reading.cueKind = "fade";
    reading.picture.source = "picture";
    reading.picture.fadeId = "FADE0001";
    reading.picture.fadeSection = "grading";
    reading.picture.fadeMoves = { { "saturation", 0.0 } };
    reading.picture.saturation = 0.0;
    panel.show (reading, nullptr);

    //  The grade's numbers, and nothing of its place.
    for (const auto* words : { "contrast", "saturation", "gamma", "hue" })
    {
        INFO (words);
        REQUIRE (childSaying<juce::Label> (panel, words) != nullptr);
        CHECK (childSaying<juce::Label> (panel, words)->isVisible());
    }

    for (const auto* words : { "opacity", "size", "turn" })
    {
        INFO (words);
        CHECK_FALSE (childSaying<juce::Label> (panel, words)->isVisible());
    }

    //  The saturation moves; cleared, its pair goes.
    auto* moves = childSaying<juce::ToggleButton> (panel, "moves");
    REQUIRE (moves != nullptr);
    moves->setToggleState (false, juce::dontSendNotification);
    moves->onClick();
    REQUIRE_FALSE (sent.empty());
    CHECK (sent.back().first == "/godot/cue/FADE0001/moves/video/saturation");
    CHECK (sent.back().second.empty());

    //  The first that stays is the contrast: ticked, it is moved to where it stands.
    auto* stays = childSaying<juce::ToggleButton> (panel, "stays");
    REQUIRE (stays != nullptr);
    stays->setToggleState (true, juce::dontSendNotification);
    stays->onClick();
    CHECK (sent.back().first == "/godot/cue/FADE0001/moves/video/contrast");
    CHECK (sent.back().second == "100");

    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isEmpty())
        return;

    const auto image = panel.createComponentSnapshot (panel.getLocalBounds());
    const juce::File file { juce::File (dir).getChildFile ("picture-panel-fade-grading.png") };
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    juce::FileOutputStream out { file };
    REQUIRE (out.openedOk());

    juce::PNGImageFormat png;
    CHECK (png.writeImageToStream (image, out));
    MESSAGE ("wrote " << file.getFullPathName().toStdString());
}

TEST_CASE ("picture panel: a fade's Grading on a fill is its colour, one tick for the three channels (§155)")
{
    std::vector<std::pair<std::string, std::string>> sent;

    ui::PicturePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& text) { sent.emplace_back (address, text); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    auto reading = keyedPicture ("none");
    reading.subject = { model::Subject::Kind::grade, "FADE0001" };
    reading.cueKind = "fade";
    reading.picture.source = "fill";
    reading.picture.paint = "#336699";
    reading.picture.fadeId = "FADE0001";
    reading.picture.fadeSection = "grading";
    panel.show (reading, nullptr);

    //  No grade's numbers on a fill: its colour, which stays.
    CHECK_FALSE (childSaying<juce::Label> (panel, "contrast")->isVisible());
    auto* stays = childSaying<juce::ToggleButton> (panel, "stays");
    REQUIRE (stays != nullptr);
    CHECK (stays->isVisible());

    //  Ticked, the colour is moved to where it stands: three pairs through the door.
    stays->setToggleState (true, juce::dontSendNotification);
    stays->onClick();
    REQUIRE (sent.size() == 3u);
    CHECK (sent[0] == std::pair<std::string, std::string> { "/godot/cue/FADE0001/moves/video/paintRed", "51" });
    CHECK (sent[1] == std::pair<std::string, std::string> { "/godot/cue/FADE0001/moves/video/paintGreen", "102" });
    CHECK (sent[2] == std::pair<std::string, std::string> { "/godot/cue/FADE0001/moves/video/paintBlue", "153" });

    //  Moved, then cleared: its three pairs go.
    reading.picture.fadeMoves = { { "paintRed", 51.0 }, { "paintGreen", 102.0 }, { "paintBlue", 153.0 } };
    panel.show (reading, nullptr);
    auto* moves = childSaying<juce::ToggleButton> (panel, "moves");
    REQUIRE (moves != nullptr);
    sent.clear();
    moves->setToggleState (false, juce::dontSendNotification);
    moves->onClick();
    REQUIRE (sent.size() == 3u);
    CHECK (sent[2].first == "/godot/cue/FADE0001/moves/video/paintBlue");
    CHECK (sent[2].second.empty());
}

namespace
{
    /*  THE SLIDER ON THE SAME LINE AS ITS WORDS, the way an eye finds it. */
    juce::Slider* sliderBeside (juce::Component& panel, const juce::String& words)
    {
        const auto* label = childSaying<juce::Label> (panel, words);

        if (label == nullptr)
            return nullptr;

        for (auto* child : panel.getChildren())
            if (auto* slider = dynamic_cast<juce::Slider*> (child))
                if (slider->getX() >= label->getRight() && slider->getBounds().contains (slider->getX(), label->getBounds().getCentreY()))
                    return slider;

        return nullptr;
    }

    std::vector<std::string> valuesSentTo (const std::vector<std::pair<std::string, std::string>>& sent,
                                           const std::string& address)
    {
        std::vector<std::string> out;

        for (const auto& [to, text] : sent)
            if (to == address)
                out.push_back (text);

        return out;
    }
}

TEST_CASE ("picture panel: the arrow keys step the number clicked, a step that suits it, from what the hand last sent (2026-10-20)")
{
    std::vector<std::pair<std::string, std::string>> sent;

    ui::PicturePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& text) { sent.emplace_back (address, text); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);
    panel.show (keyedPicture ("none"), nullptr);

    const juce::KeyPress right { juce::KeyPress::rightKey };
    const juce::KeyPress left { juce::KeyPress::leftKey };
    const juce::KeyPress shiftRight { juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier, 0 };

    //  THE SIZE CLICKED, → three times before the document answers: a tenth each, never the same twice.
    auto* size = sliderBeside (panel, "size");
    REQUIRE (size != nullptr);
    CHECK (size->getWantsKeyboardFocus());

    for (int press = 0; press < 3; ++press)
        CHECK (size->keyPressed (right));

    CHECK (valuesSentTo (sent, "/godot/cue/CUE00001/scale") == std::vector<std::string> { "100.1", "100.2", "100.3" });
    CHECK (valuesSentTo (sent, "/godot/cue/CUE00001/offsetX").empty());

    //  The document catching up with the first: the slider is not pulled back.
    auto stale = keyedPicture ("none");
    stale.picture.scale = 100.1;
    panel.show (stale, nullptr);
    CHECK (size->getValue() == doctest::Approx (100.3));

    //  CONTRAST: a percent a step, ten with Shift; GAMMA a hundredth.
    sent.clear();
    auto* contrast = sliderBeside (panel, "contrast");
    REQUIRE (contrast != nullptr);
    CHECK (contrast->keyPressed (shiftRight));
    CHECK (contrast->keyPressed (left));
    CHECK (valuesSentTo (sent, "/godot/cue/CUE00001/contrast") == std::vector<std::string> { "110", "109" });

    auto* gamma = sliderBeside (panel, "gamma");
    REQUIRE (gamma != nullptr);
    CHECK (gamma->keyPressed (right));
    CHECK (valuesSentTo (sent, "/godot/cue/CUE00001/gamma") == std::vector<std::string> { "1.01" });

    //  ANY OTHER KEY goes on to the window: Space is GO there, Esc a stop.
    CHECK_FALSE (contrast->keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK_FALSE (contrast->keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));

    //  THE CANVAS CLICKED: the arrows move the picture, a tenth of a percent, steadily.
    sent.clear();
    auto* canvas = panel.getChildComponent (0);
    REQUIRE (canvas != nullptr);
    CHECK (canvas->getWantsKeyboardFocus());

    for (int press = 0; press < 3; ++press)
        CHECK (canvas->keyPressed (right));

    CHECK (valuesSentTo (sent, "/godot/cue/CUE00001/offsetX") == std::vector<std::string> { "0.1", "0.2", "0.3" });

    auto* across = sliderBeside (panel, "across");
    REQUIRE (across != nullptr);
    CHECK (across->getValue() == doctest::Approx (0.3));

    //  And the document arriving there lets the hold go: what it says next is shown.
    auto arrived = keyedPicture ("none");
    arrived.picture.offsetX = 0.3;
    panel.show (arrived, nullptr);
    arrived.picture.offsetX = 5.0;
    panel.show (arrived, nullptr);
    CHECK (across->getValue() == doctest::Approx (5.0));
}

TEST_CASE ("picture panel: on a fade an arrow steps only what the fade moves; under the lock, nothing (2026-10-20)")
{
    std::vector<std::pair<std::string, std::string>> sent;

    ui::PicturePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& text) { sent.emplace_back (address, text); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    //  The grade's contrast, found where a picture shows it: a fade hides it.
    panel.show (keyedPicture ("none"), nullptr);
    auto* contrast = sliderBeside (panel, "contrast");
    REQUIRE (contrast != nullptr);

    auto reading = keyedPicture ("none");
    reading.subject = { model::Subject::Kind::picture, "FADE0001" };
    reading.cueKind = "fade";
    reading.picture.source = "movie";
    reading.picture.fadeId = "FADE0001";
    reading.picture.fadeMoves = { { "scale", 150.0 } };
    reading.picture.scale = 150.0;
    panel.show (reading, nullptr);

    const juce::KeyPress right { juce::KeyPress::rightKey };

    auto* size = sliderBeside (panel, "size");
    REQUIRE (size != nullptr);
    CHECK (size->keyPressed (right));
    REQUIRE (sent.size() == 1u);
    CHECK (sent.back() == std::pair<std::string, std::string> { "/godot/cue/FADE0001/moves/video/scale", "150.1" });

    //  The grade is the cue's, not the fade's: a step there sends nothing.
    contrast->keyPressed (right);
    CHECK (sent.size() == 1u);

    //  Under the lock: nothing, and the arrows go on to the window.
    auto locked = keyedPicture ("none");
    locked.picture.locked = true;
    panel.show (locked, nullptr);
    CHECK_FALSE (size->keyPressed (right));
    CHECK (sent.size() == 1u);
}

TEST_CASE ("picture panel: a drag moves the picture as far as the hand, the document catching up on the way (2026-10-20)")
{
    std::vector<std::pair<std::string, std::string>> sent;

    ui::PicturePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& text) { sent.emplace_back (address, text); };

    ui::PicturePanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    auto reading = keyedPicture ("none");
    reading.picture.pictureWidth = 1920.0;
    reading.picture.pictureHeight = 1080.0;
    panel.show (reading, nullptr);

    auto* canvas = panel.getChildComponent (0);
    REQUIRE (canvas != nullptr);

    //  The canvas as the view draws it: 16:9 inside the view less 24 each side.
    const auto area = canvas->getLocalBounds().toFloat().reduced (24.0f);
    auto width = area.getWidth();
    if (width / (16.0f / 9.0f) > area.getHeight())
        width = area.getHeight() * 16.0f / 9.0f;

    const auto middle = area.getCentre();
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys button { juce::ModifierKeys::leftButtonModifier };

    const auto mouse = [&] (juce::Point<float> at, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, button, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, canvas, canvas, now, middle, now, 1, dragged);
    };

    //  Half a tenth of the canvas, the document answering, then the other half: ten percent, not fifteen.
    canvas->mouseDown (mouse (middle, false));
    canvas->mouseDrag (mouse (middle.translated (width * 0.05f, 0.0f), true));

    auto halfway = reading;
    halfway.picture.offsetX = 5.0;
    panel.show (halfway, nullptr);

    canvas->mouseDrag (mouse (middle.translated (width * 0.1f, 0.0f), true));
    canvas->mouseUp (mouse (middle.translated (width * 0.1f, 0.0f), true));

    const auto across = valuesSentTo (sent, "/godot/cue/CUE00001/offsetX");
    REQUIRE (across.size() == 2u);
    CHECK (juce::String (across.front()).getDoubleValue() == doctest::Approx (5.0).epsilon (0.01));
    CHECK (juce::String (across.back()).getDoubleValue() == doctest::Approx (10.0).epsilon (0.01));
}

TEST_CASE ("foot panel: the inspector's panel buttons in its head, lit on the panel open, a press asking for that panel (§94)")
{
    std::vector<std::pair<std::string, std::string>> asked;

    ui::FootPanelComponent::Actions actions;
    actions.openPanel = [&asked] (const std::string& cueId, const std::string& subject)
    { asked.emplace_back (cueId, subject); };

    ui::FootPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1200, 220);

    panel.setPanels ({ { "fade", "Mixer, what the fade moves and where to", "FADE0001" },
                       { "eq", "EQ, the target's bands the fade moves", "FADE0001" },
                       { "fx", "FX, the target's plugin values the fade moves", "FADE0001" },
                       { "curve", "Curve, the shape of the fade", "FADE0001" } });
    panel.open ({ model::Subject::Kind::fx, "FADE0001" });

    const auto button = [&panel] (const juce::String& word) -> ui::IconButton*
    {
        for (auto* child : panel.getChildren())
            if (auto* found = dynamic_cast<ui::IconButton*> (child); found != nullptr && found->getButtonText() == word)
                return found;

        return nullptr;
    };

    for (const auto* word : { "Mixer", "EQ", "FX", "Curve" })
    {
        INFO (word);
        REQUIRE (button (word) != nullptr);
        CHECK (button (word)->isVisible());
        CHECK_FALSE (button (word)->getBounds().isEmpty());
    }

    //  Lit on the panel open, and only there.
    CHECK (button ("FX")->getToggleState());
    CHECK_FALSE (button ("EQ")->getToggleState());

    //  A press asks for its panel on its cue, as the inspector's does.
    button ("EQ")->onClick();
    REQUIRE (asked.size() == 1u);
    CHECK (asked.back() == std::pair<std::string, std::string> { "FADE0001", "eq" });

    panel.open ({ model::Subject::Kind::eq, "FADE0001" });
    CHECK (button ("EQ")->getToggleState());
    CHECK_FALSE (button ("FX")->getToggleState());

    //  Narrow, the pictures alone - and every button still there.
    panel.setSize (480, 220);

    for (const auto* word : { "Mixer", "EQ", "FX", "Curve" })
    {
        INFO (word);
        CHECK (button (word)->isVisible());
        CHECK (button (word)->getWidth() > 0);
    }
}

TEST_CASE ("foot panel: the head's panel buttons sit under the inspector's column and stay put whether Copy and Paste show or not (§96)")
{
    ui::FootPanelComponent panel (model::Theme {}, {});
    panel.setSize (1400, 220);
    panel.setMiddleColumn (560, 380);

    panel.setPanels ({ { "fade", "Mixer, what the fade moves and where to", "FADE0001" },
                       { "eq", "EQ, the target's bands the fade moves", "FADE0001" },
                       { "fx", "FX, the target's plugin values the fade moves", "FADE0001" },
                       { "curve", "Curve, the shape of the fade", "FADE0001" } });

    const auto button = [&panel] (const juce::String& word) -> ui::IconButton*
    {
        for (auto* child : panel.getChildren())
            if (auto* found = dynamic_cast<ui::IconButton*> (child); found != nullptr && found->getButtonText() == word)
                return found;

        return nullptr;
    };

    const auto places = [&button]
    {
        std::vector<juce::Rectangle<int>> all;

        for (const auto* word : { "Mixer", "EQ", "FX", "Curve" })
            all.push_back (button (word)->getBounds());

        return all;
    };

    //  The fade's mixer has no Copy and Paste; its EQ has.
    panel.open ({ model::Subject::Kind::fade, "FADE0001" });
    REQUIRE (button ("Copy") != nullptr);
    CHECK_FALSE (button ("Copy")->isVisible());
    const auto without = places();

    panel.open ({ model::Subject::Kind::eq, "FADE0001" });
    CHECK (button ("Copy")->isVisible());
    CHECK (places() == without);

    //  Inside the inspector's column, in its order, and clear of Copy.
    for (const auto& place : without)
    {
        CHECK (place.getX() >= 560);
        CHECK (place.getRight() <= 560 + 380);
        CHECK (place.getRight() < button ("Copy")->getX());
    }

    for (std::size_t at = 1; at < without.size(); ++at)
        CHECK (without[at - 1].getRight() <= without[at].getX());

    //  The inspector's column moved by the window, the buttons with it.
    panel.setMiddleColumn (600, 380);
    CHECK (places()[0].getX() == without[0].getX() + 40);
}

TEST_CASE ("eq panel: a picture of it, when somebody asks for one")
{
    /*  NOT AN ASSERTION BUT AN EYE. With WFG_SNAPSHOT_DIR set, the panel is
        painted into a PNG there, so a look can be had with no screen - the
        way the Surfaces tab and the virtual panel were first seen. Skipped,
        silently and green, everywhere else. */
    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isEmpty())
        return;

    ui::EqPanelComponent::Actions actions;
    ui::EqPanelComponent panel (model::Theme {}, actions);
    panel.setSize (960, 230);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::eq, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.eq.present = true;

    auto& s = reading.eq.settings;
    s.hpf = true;
    s.hpfFreq = 80.0f;
    s.band[0] = { wfg::audio::EqSettings::Shape::lowShelf, 150.0f, 3.0f, 0.7f };
    s.band[1] = { wfg::audio::EqSettings::Shape::peak, 700.0f, -8.0f, 1.5f };
    s.band[2] = { wfg::audio::EqSettings::Shape::peak, 3000.0f, 4.0f, 0.5f };
    s.band[3] = { wfg::audio::EqSettings::Shape::highShelf, 9000.0f, -2.0f, 0.7f };

    panel.show (reading);

    //  The third band taken by a hand and let go: drawn ringed, the one being edited.
    panel.fingerDown (0, panel.handlePosition (2));
    panel.fingerUp (0);

    const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
    const juce::File file { juce::File (dir).getChildFile ("eq-panel.png") };
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    juce::FileOutputStream out { file };
    REQUIRE (out.openedOk());

    juce::PNGImageFormat png;
    CHECK (png.writeImageToStream (picture, out));
    MESSAGE ("wrote " << file.getFullPathName().toStdString());
}

namespace
{
    /*  A CHAIN AS A SHOW MIGHT HAVE IT: one entry the cue has not switched
        in, one it has (and which adds latency), one switched out, and one the
        machine has not got although the cue uses it. */
    model::FootReading chainReading (const std::string& cueId)
    {
        model::FootReading reading;
        reading.subject = { model::Subject::Kind::fx, cueId };
        reading.cueName = "The bed";
        reading.cueKind = "media";
        reading.eq.present = true;
        reading.fx.present = true;

        model::FxStrip gain;
        gain.pluginId = "PG7N0001";
        gain.name = "Test gain";
        gain.index = 0;
        gain.state = "loaded";

        model::FxStrip verb;
        verb.pluginId = "PG7N0002";
        verb.name = "Verb";
        verb.index = 1;
        verb.state = "loaded";
        verb.fxId = "FX7N0001";
        verb.enabled = true;
        verb.latencySamples = 64;

        model::FxStrip delay;
        delay.pluginId = "PG7N0003";
        delay.name = "Delay";
        delay.index = 2;
        delay.state = "loaded";
        delay.fxId = "FX7N0002";
        delay.enabled = false;

        model::FxStrip shimmer;
        shimmer.pluginId = "PG7N0004";
        shimmer.name = "Shimmer";
        shimmer.index = 3;
        shimmer.state = "missing";
        shimmer.problem = "no plugin on this machine answers VST3-0badf00d-shim";
        shimmer.fxId = "FX7N0003";
        shimmer.enabled = true;

        reading.fx.strips = { gain, verb, delay, shimmer };
        return reading;
    }

    std::vector<juce::Button*> buttonsNamed (juce::Component& from, const juce::String& text)
    {
        std::vector<juce::Button*> out;

        for (auto* button : buttonsUnder (from))
            if (button->getButtonText() == text)
                out.push_back (button);

        return out;
    }

    void press (juce::Button& button, bool state)
    {
        button.setToggleState (state, juce::dontSendNotification);
        button.onClick();
    }
}

TEST_CASE ("fx panel: the chain runs file, EQ, the set, out, and a first switch-in makes the insert")
{
    /*  The author's design, 2026-09-25: "show the chain, bypass switch and
        open the native plugin UI as a popup". A box per link in the order the
        sound goes through them, the EQ first; a switch that is fx.create the
        first time and `enabled` after; a door that opens the EQ or the
        plugin's own window. */
    std::vector<std::pair<std::string, std::string>> written, made, edited;
    std::vector<std::string> eqOpened;

    ui::FxPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.createFx = [&] (const std::string& cue, const std::string& plugin) { made.emplace_back (cue, plugin); };
    actions.edit = [&] (const std::string& cue, const std::string& plugin) { edited.emplace_back (cue, plugin); };
    actions.openEq = [&] (const std::string& cue) { eqOpened.push_back (cue); };

    ui::FxPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1400, 230);
    panel.show (chainReading ("CUE00001"));

    juce::Image canvas (juce::Image::ARGB, 1400, 230, true);
    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, true);
    }

    //  THE LINKS, in chain order: the EQ's switch first, then one per entry of the set.
    auto switches = buttonsNamed (panel, "in");
    REQUIRE (switches.size() == 5);
    CHECK (buttonsNamed (panel, "Open").size() == 1);
    REQUIRE (buttonsNamed (panel, "Edit...").size() == 4);

    CHECK (switches[0]->getToggleState());           // the EQ, in by default
    CHECK_FALSE (switches[1]->getToggleState());     // Test gain: not in this cue
    CHECK (switches[2]->getToggleState());           // Verb: in
    CHECK_FALSE (switches[3]->getToggleState());     // Delay: switched out
    CHECK (switches[4]->getToggleState());           // Shimmer: in, and missing

    //  Nothing takes the keyboard: the space bar is GO's.
    for (auto* button : buttonsUnder (panel))
        CHECK_FALSE (button->getWantsKeyboardFocus());

    SUBCASE ("the first switch-in is fx.create and nothing else, and a second press waits for it")
    {
        press (*switches[1], true);

        REQUIRE (made.size() == 1);
        CHECK (made[0] == std::pair<std::string, std::string> ("CUE00001", "PG7N0001"));
        CHECK (written.empty());

        //  The switch stays in while the tree catches up, and pressing again sends no second create.
        CHECK (switches[1]->getToggleState());
        press (*switches[1], true);
        CHECK (made.size() == 1);

        //  Once the tree has it, the next press is an ordinary write to `enabled`.
        auto arrived = chainReading ("CUE00001");
        arrived.fx.strips[0].fxId = "FX7N0009";
        arrived.fx.strips[0].enabled = true;
        panel.show (arrived);

        switches = buttonsNamed (panel, "in");
        press (*switches[1], false);
        REQUIRE (written.size() == 1);
        CHECK (written[0] == std::pair<std::string, std::string> ("/godot/fx/FX7N0009/enabled", "false"));
        CHECK (made.size() == 1);
    }

    SUBCASE ("a create in flight belongs to the cue it was pressed on")
    {
        press (*switches[1], true);
        REQUIRE (made.size() == 1);

        //  Another cue picked before the tree answered: its switch is out, and pressing it asks again.
        panel.show (chainReading ("CUE00002"));
        switches = buttonsNamed (panel, "in");
        CHECK_FALSE (switches[1]->getToggleState());

        press (*switches[1], true);
        REQUIRE (made.size() == 2);
        CHECK (made[1] == std::pair<std::string, std::string> ("CUE00002", "PG7N0001"));
    }

    SUBCASE ("an insert the cue has is switched with one write, never a second create")
    {
        press (*switches[2], false);
        press (*switches[3], true);

        REQUIRE (written.size() == 2);
        CHECK (written[0] == std::pair<std::string, std::string> ("/godot/fx/FX7N0001/enabled", "false"));
        CHECK (written[1] == std::pair<std::string, std::string> ("/godot/fx/FX7N0002/enabled", "true"));
        CHECK (made.empty());
    }

    SUBCASE ("the EQ's switch writes eqOn, and its door opens the EQ on the same cue")
    {
        press (*switches[0], false);
        REQUIRE (written.size() == 1);
        CHECK (written[0] == std::pair<std::string, std::string> ("/godot/cue/CUE00001/eqOn", "false"));

        buttonsNamed (panel, "Open")[0]->onClick();
        REQUIRE (eqOpened.size() == 1);
        CHECK (eqOpened[0] == "CUE00001");
    }

    SUBCASE ("Edit... asks for that plugin's own window on this cue")
    {
        buttonsNamed (panel, "Edit...")[1]->onClick();

        REQUIRE (edited.size() == 1);
        CHECK (edited[0] == std::pair<std::string, std::string> ("CUE00001", "PG7N0002"));
        CHECK (written.empty());
        CHECK (made.empty());
    }

    SUBCASE ("Edit... on an insert switched out switches it in, then asks for its window (§105)")
    {
        //  Delay: on this cue, switched out.
        buttonsNamed (panel, "Edit...")[2]->onClick();

        REQUIRE (written.size() == 1);
        CHECK (written[0] == std::pair<std::string, std::string> ("/godot/fx/FX7N0002/enabled", "true"));
        REQUIRE (edited.size() == 1);
        CHECK (edited[0] == std::pair<std::string, std::string> ("CUE00001", "PG7N0003"));

        //  One the cue has not got is the window's to make, which waits for it: the panel sends no create.
        buttonsNamed (panel, "Edit...")[0]->onClick();
        CHECK (made.empty());
        CHECK (edited.size() == 2);
    }

    SUBCASE ("a plugin is added from the chain's end, and loaded at once only if nothing sounds (§105)")
    {
        std::vector<std::pair<std::string, std::string>> added;
        auto loads = 0;

        ui::FxPanelComponent::Actions adding = actions;
        adding.addPlugin = [&] (const std::string& cue, const model::KnownPluginRow& row) { added.emplace_back (cue, row.identifier); };
        adding.load = [&] { ++loads; };

        ui::FxPanelComponent chain (model::Theme {}, adding);
        chain.setSize (1400, 230);

        auto reading = chainReading ("CUE00001");
        chain.show (reading);
        CHECK (buttonsNamed (chain, "Add plugin...").empty());     // not offered where the reading says not

        reading.fx.canAdd = true;
        reading.fx.known = { { "Comp", "VST3-comp", "VST3", "Maker", "" } };
        chain.show (reading);
        REQUIRE (buttonsNamed (chain, "Add plugin...").size() == 1);
        REQUIRE (buttonsNamed (chain, "Load now").size() == 1);
        CHECK_FALSE (buttonsNamed (chain, "Load now")[0]->isVisible());

        //  A pick answered for a cue no longer picked adds nothing.
        chain.add ("CUE00002", reading.fx.known[0]);
        CHECK (added.empty());

        chain.add ("CUE00001", reading.fx.known[0]);
        REQUIRE (added.size() == 1);
        CHECK (added[0] == std::pair<std::string, std::string> ("CUE00001", "VST3-comp"));

        //  The tree shows the graph lagging with nothing sounding: loaded once, at once.
        reading.fx.graphChanged = true;
        chain.show (reading);
        CHECK (loads == 1);
        chain.show (reading);
        CHECK (loads == 1);
        CHECK (buttonsNamed (chain, "Load now")[0]->isVisible());

        //  Something sounding: nothing is loaded, and Load now waits, unlit, saying why.
        chain.add ("CUE00001", reading.fx.known[0]);
        reading.fx.busy = "Bed is sounding";
        chain.show (reading);
        CHECK (loads == 1);
        auto* load = buttonsNamed (chain, "Load now")[0];
        CHECK_FALSE (load->isEnabled());
        load->onClick();
        CHECK (loads == 1);

        //  Quiet again, Load now is a hand's to press.
        reading.fx.busy.clear();
        chain.show (reading);
        CHECK (loads == 1);
        CHECK (load->isEnabled());
        load->onClick();
        CHECK (loads == 2);

        //  Not on a fade, which adds nothing.
        reading.fx.fadeId = "CUE00009";
        chain.show (reading);
        CHECK (buttonsNamed (chain, "Add plugin...").empty());
    }

    SUBCASE ("Hide unused plugins leaves out what the cue has no insert for, and is the cue's own row (§105)")
    {
        //  Not offered where the reading says the cue has no such row (an aux's chain is all its own).
        auto toggles = buttonsNamed (panel, "Hide unused plugins");
        REQUIRE (toggles.size() == 1);
        CHECK_FALSE (toggles[0]->isVisible());

        auto offered = chainReading ("CUE00001");
        offered.fx.canHide = true;
        panel.show (offered);
        CHECK (toggles[0]->isVisible());
        CHECK (buttonsNamed (panel, "in").size() == 5);

        press (*toggles[0], true);
        REQUIRE (written.size() == 1);
        CHECK (written[0] == std::pair<std::string, std::string> ("/godot/cue/CUE00001/fxHideUnused", "true"));

        //  The tree agrees: Test gain, which the cue has no insert for, goes; Delay, switched out, stays.
        offered.fx.hideUnused = true;
        panel.show (offered);
        CHECK (toggles[0]->getToggleState());
        REQUIRE (buttonsNamed (panel, "in").size() == 4);
        CHECK (buttonsNamed (panel, "Edit...").size() == 3);

        //  On a fade the chain is the target's, shown whole and never switched (§94).
        offered.fx.fadeId = "CUE00009";
        panel.show (offered);
        CHECK_FALSE (toggles[0]->isVisible());
        CHECK (buttonsNamed (panel, "in").size() == 5);
    }

    SUBCASE ("a long set scrolls sideways rather than squeezing its boxes")
    {
        auto many = chainReading ("CUE00001");

        for (int n = 4; n < 8; ++n)
        {
            auto more = many.fx.strips[0];
            more.pluginId = "PG7N000" + std::to_string (n + 1);
            more.index = n;
            many.fx.strips.push_back (more);
        }

        panel.setSize (700, 230);
        panel.show (many);

        juce::Viewport* viewport = nullptr;

        for (auto* child : panel.getChildren())
            if (auto* found = dynamic_cast<juce::Viewport*> (child))
                viewport = found;

        REQUIRE (viewport != nullptr);
        REQUIRE (viewport->getViewedComponent() != nullptr);
        CHECK (viewport->getViewedComponent()->getWidth() > panel.getWidth());
        CHECK (buttonsNamed (panel, "in").size() == 9);
    }

    SUBCASE ("a show with no plugins still has its EQ, and says how to add one")
    {
        auto bare = chainReading ("CUE00001");
        bare.fx.strips.clear();
        bare.fx.notice = "The show declares no plugins yet: Show settings, Plugins.";
        panel.show (bare);

        CHECK (buttonsNamed (panel, "in").size() == 1);
        CHECK (buttonsNamed (panel, "Open").size() == 1);
        CHECK (buttonsNamed (panel, "Edit...").empty());

        juce::Image blank (juce::Image::ARGB, 1400, 230, true);
        juce::Graphics g (blank);
        panel.paintEntireComponent (g, true);
    }

    SUBCASE ("a cue that is not media has no chain, and the panel says why")
    {
        model::FootReading memo;
        memo.subject = { model::Subject::Kind::fx, "CUE00002" };
        memo.cueKind = "memo";
        memo.fx.notice = "Inserts belong to media cues; this cue plays no file.";
        panel.show (memo);

        CHECK (buttonsNamed (panel, "in").empty());
        CHECK (buttonsNamed (panel, "Edit...").empty());

        juce::Image blank (juce::Image::ARGB, 1400, 230, true);
        juce::Graphics g (blank);
        panel.paintEntireComponent (g, true);
    }
}

TEST_CASE ("fx panel: on a media cue's own chain a plugin's box carries Remove, which takes it off that cue")
{
    /*  Namespace draft 133, the author, 2026-11-18: a cue's chain is its own.
        The model hands a media cue the inserts it has and no other entry of
        the set; each of their boxes carries Remove, which is `fx.remove` on
        that insert. Not under the lock, not on a fade - whose chain is its
        target's, shown - and not on a chain that is a channel's. */
    std::vector<std::string> removed;

    ui::FxPanelComponent::Actions actions;
    actions.removeFx = [&] (const std::string& fx) { removed.push_back (fx); };

    ui::FxPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1400, 230);

    auto own = chainReading ("CUE00001");
    own.fx.ownChain = true;
    own.fx.strips.erase (own.fx.strips.begin());         // Test gain: no insert on this cue, so not read

    const auto shown = [&panel]
    {
        std::vector<juce::Button*> out;

        for (auto* button : buttonsNamed (panel, "Remove"))
            if (button->isVisible())
                out.push_back (button);

        return out;
    };

    panel.show (own);
    REQUIRE (shown().size() == 3);
    CHECK (buttonsNamed (panel, "Edit...").size() == 3);

    for (auto* button : shown())
        CHECK_FALSE (button->getWantsKeyboardFocus());

    SUBCASE ("the one pressed, and no other")
    {
        press (*shown()[1], false);
        REQUIRE (removed.size() == 1);
        CHECK (removed[0] == "FX7N0002");                // Delay's insert, switched out as it was
    }

    SUBCASE ("not under the lock")
    {
        own.fx.locked = true;
        panel.show (own);
        CHECK (shown().empty());
    }

    SUBCASE ("not on a fade, which shows its target's chain")
    {
        own.fx.fadeId = "FADE0001";
        panel.show (own);
        CHECK (shown().empty());
    }

    SUBCASE ("not on a chain that is a channel's: a mic cue's")
    {
        own.fx.ownChain = false;
        panel.show (own);
        CHECK (shown().empty());
    }
}

TEST_CASE ("fx panel: a plugin with a sidechain carries a Key menu of what the show has, and a pick sets its insert's key")
{
    /*  Namespace draft 141 (BHL, BHV): the key is picked from what the show
        already has - no key, this cue after its level, an input, an aux. The
        menu is on a box whose plugin offers a sidechain, never on a fade; a
        key naming what the show has not got stays listed and picked. */
    std::vector<std::pair<std::string, std::string>> sets;

    ui::FxPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { sets.emplace_back (address, text); };

    ui::FxPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1400, 250);

    auto reading = chainReading ("CUE00001");
    reading.fx.keyChoices = { { "", "no key" }, { "self", "this cue, after its level" },
                              { "IN000001", "Talkback \xc2\xb7 input" } };
    reading.fx.strips[1].keyInputs = 2;                  // Verb: a stereo sidechain
    reading.fx.strips[1].key = "IN000001";

    const auto menus = [&panel]
    {
        std::vector<juce::ComboBox*> out;
        std::function<void (juce::Component&)> walk = [&out, &walk] (juce::Component& under)
        {
            for (auto* child : under.getChildren())
            {
                if (auto* box = dynamic_cast<juce::ComboBox*> (child);
                    box != nullptr && box->isVisible() && box->getTextWhenNothingSelected() == "no key")
                    out.push_back (box);

                walk (*child);
            }
        };

        walk (panel);
        return out;
    };

    panel.show (reading);
    REQUIRE (menus().size() == 1);
    CHECK (menus()[0]->getNumItems() == 3);
    CHECK (menus()[0]->getText() == juce::String::fromUTF8 ("Talkback \xc2\xb7 input"));
    CHECK_FALSE (menus()[0]->getWantsKeyboardFocus());

    SUBCASE ("a pick is the insert's row, set")
    {
        menus()[0]->setSelectedId (2, juce::sendNotificationSync);
        REQUIRE (sets.size() == 1);
        CHECK (sets[0].first == model::fxAddress ("FX7N0001", "key"));
        CHECK (sets[0].second == "self");
    }

    SUBCASE ("a key the show has not got stays listed and picked")
    {
        reading.fx.strips[1].key = "IN000009";
        panel.show (reading);
        REQUIRE (menus().size() == 1);
        CHECK (menus()[0]->getNumItems() == 4);
        CHECK (menus()[0]->getText() == juce::String::fromUTF8 (model::keyWords (reading.fx, "IN000009").c_str()));
        CHECK (sets.empty());
    }

    SUBCASE ("not on a plugin with no sidechain")
    {
        reading.fx.strips[1].keyInputs = 0;
        panel.show (reading);
        CHECK (menus().empty());
    }

    SUBCASE ("not on a fade, which switches nothing")
    {
        reading.fx.fadeId = "FADE0001";
        panel.show (reading);
        CHECK (menus().empty());
    }
}

namespace
{
    model::FootReading dynReading (bool running)
    {
        model::FootReading reading;
        reading.subject = { model::Subject::Kind::dyn, "CUE00001" };
        reading.cueName = "The bed";
        reading.cueKind = "media";
        reading.dyn.present = true;
        reading.dyn.base = "/godot/cue/CUE00001/";
        reading.dyn.settings.on = true;
        reading.dyn.settings.gateOn = true;
        reading.dyn.settings.thresholdDb = -24.0f;
        reading.dyn.key = "IN000001";
        reading.dyn.keyChoices = { { "", "this cue, before its level" }, { "self", "this cue, after its level" },
                                   { "IN000001", "Talkback \xc2\xb7 input" }, { "AX000001", "Duck bus \xc2\xb7 aux" } };
        reading.dyn.running = running;
        reading.dyn.reductionDb = -6.54;
        return reading;
    }
}

TEST_CASE ("dyn panel: every number on a knob, every turn a row, the key and the detector picked, and what it takes off said in decibels")
{
    //  Namespace draft 141, SC.8: the Dynamics panel at the foot.
    std::vector<std::pair<std::string, std::string>> sets;
    std::vector<std::string> resets;

    ui::DynPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { sets.emplace_back (address, text); };
    actions.reset = [&] (const std::string& cue) { resets.push_back (cue); };

    ui::DynPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1400, 240);

    auto reading = dynReading (true);
    panel.show (reading);

    //  Shown, and writing nothing for being shown.
    REQUIRE (panel.knobFor ("dynThreshold") != nullptr);
    CHECK (panel.knobFor ("dynThreshold")->getValue() == doctest::Approx (-24.0));
    CHECK (panel.knobFor ("dynRatio")->getValue() == doctest::Approx (4.0));
    CHECK (panel.stageSwitch().getToggleState());
    CHECK (panel.gateSwitch().getToggleState());
    CHECK (panel.detectorMenu().getSelectedId() == 1);
    CHECK (panel.keyMenuBox().getText() == juce::String::fromUTF8 ("Talkback \xc2\xb7 input"));
    CHECK (sets.empty());

    //  What it took off, in words: never the colour alone.
    CHECK (panel.meterWords() == "6.5 dB");

    SUBCASE ("a knob turned writes its row")
    {
        panel.knobFor ("dynRatio")->setValue (8.0, juce::sendNotificationSync);
        REQUIRE (sets.size() == 1);
        CHECK (sets[0].first == "/godot/cue/CUE00001/dynRatio");
        CHECK (wfg::osc::parseDouble (sets[0].second).value_or (0.0) == doctest::Approx (8.0));
    }

    SUBCASE ("the detector, the key and the switches write theirs")
    {
        panel.detectorMenu().setSelectedId (2, juce::sendNotificationSync);
        panel.keyMenuBox().setSelectedId (2, juce::sendNotificationSync);
        panel.compressorSwitch().setToggleState (false, juce::dontSendNotification);
        panel.compressorSwitch().onClick();

        REQUIRE (sets.size() == 3);
        CHECK (sets[0] == std::pair<std::string, std::string> { "/godot/cue/CUE00001/dynDetector", "rms" });
        CHECK (sets[1] == std::pair<std::string, std::string> { "/godot/cue/CUE00001/dynKey", "self" });
        CHECK (sets[2] == std::pair<std::string, std::string> { "/godot/cue/CUE00001/dynCompOn", "false" });
    }

    SUBCASE ("Reset is the command, on the cue")
    {
        panel.resetButton().onClick();
        REQUIRE (resets.size() == 1);
        CHECK (resets[0] == "CUE00001");
    }

    SUBCASE ("nothing sounding: the meter says so")
    {
        panel.show (dynReading (false));
        CHECK (panel.meterWords() == juce::String::fromUTF8 ("\xe2\x80\x93"));
    }

    SUBCASE ("a key naming what the show has not got stays listed and picked")
    {
        reading.dyn.key = "IN000009";
        panel.show (reading);
        CHECK (panel.keyMenuBox().getNumItems() == 5);
        CHECK (panel.keyMenuBox().getText().contains ("not in this show"));
    }

    //  And a picture of it, when somebody asks for one.
    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        panel.show (dynReading (true));
        const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("dyn-panel.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());
        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("dyn panel: on a fade, a turn and a tick write the fade's entry, never the target's row, and the switches take no hand (§141, BIF)")
{
    std::vector<std::pair<std::string, std::string>> sets;
    std::vector<juce::String> said;

    ui::DynPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { sets.emplace_back (address, text); };
    actions.say = [&] (const juce::String& words) { said.push_back (words); };

    ui::DynPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1400, 240);

    //  The target's stage with the fade's threshold over it.
    auto reading = dynReading (false);
    reading.dyn.fadeId = "FADE0001";
    reading.dyn.fadeMoves = { { "dynThreshold", -24.0 } };
    panel.show (reading);

    REQUIRE (panel.movesFor ("dynThreshold") != nullptr);
    CHECK (panel.movesFor ("dynThreshold")->isVisible());
    CHECK (panel.movesFor ("dynThreshold")->getToggleState());
    CHECK_FALSE (panel.movesFor ("dynRatio")->getToggleState());
    CHECK_FALSE (panel.stageSwitch().isEnabled());
    CHECK_FALSE (panel.detectorMenu().isEnabled());
    CHECK_FALSE (panel.keyMenuBox().isEnabled());
    CHECK_FALSE (panel.resetButton().isEnabled());
    CHECK (sets.empty());

    SUBCASE ("a knob turned is the fade's entry")
    {
        panel.knobFor ("dynRatio")->setValue (8.0, juce::sendNotificationSync);
        REQUIRE (sets.size() == 1);
        CHECK (sets[0].first == "/godot/cue/FADE0001/moves/dyn/dynRatio");
        CHECK (wfg::osc::parseDouble (sets[0].second).value_or (0.0) == doctest::Approx (8.0));
    }

    SUBCASE ("a tick cleared takes the entry out")
    {
        panel.movesFor ("dynThreshold")->setToggleState (false, juce::dontSendNotification);
        panel.movesFor ("dynThreshold")->onClick();
        REQUIRE (sets.size() == 1);
        CHECK (sets[0] == std::pair<std::string, std::string> { "/godot/cue/FADE0001/moves/dyn/dynThreshold", "" });
    }

    SUBCASE ("a switch is no fade's: refused in words, nothing written")
    {
        panel.compressorSwitch().onClick();
        CHECK (sets.empty());
        CHECK (said.size() == 1);
    }

    SUBCASE ("off a fade the ticks go and the switches come back")
    {
        panel.show (dynReading (false));
        CHECK_FALSE (panel.movesFor ("dynThreshold")->isVisible());
        CHECK (panel.stageSwitch().isEnabled());
    }

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        panel.show (reading);
        const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("dyn-fade.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());
        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("fx panel: a picture of it, when somebody asks for one")
{
    //  The EQ picture case's shape: with WFG_SNAPSHOT_DIR set, fx-panel.png; skipped otherwise.
    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isEmpty())
        return;

    ui::FxPanelComponent::Actions actions;
    ui::FxPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1650, 250);

    /*  A MEDIA CUE'S OWN CHAIN, as the app draws one (namespace draft 133):
        the inserts it has, numbered as its own, Remove on each, and the box
        the next plugin is added from. */
    auto reading = chainReading ("CUE00001");
    reading.eq.settings.hpf = true;
    reading.eq.settings.band[1].gain = -4.0f;
    reading.fx.ownChain = true;
    reading.fx.canAdd = true;
    reading.fx.strips.erase (reading.fx.strips.begin());

    for (std::size_t i = 0; i < reading.fx.strips.size(); ++i)
        reading.fx.strips[i].index = static_cast<int> (i);

    //  The verb with a sidechain, keyed by a talkback input (namespace draft 141).
    reading.fx.keyChoices = { { "", "no key" }, { "self", "this cue, after its level" },
                              { "IN000001", "Talkback \xc2\xb7 input" }, { "AX000001", "Duck bus \xc2\xb7 aux" } };
    reading.fx.strips[0].keyInputs = 2;
    reading.fx.strips[0].key = "IN000001";

    panel.setEditorWords ({ { "PG7N0002", "its window is open" } });
    panel.show (reading);

    const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
    const juce::File file { juce::File (dir).getChildFile ("fx-panel.png") };
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    juce::FileOutputStream out { file };
    REQUIRE (out.openedOk());

    juce::PNGImageFormat png;
    CHECK (png.writeImageToStream (picture, out));
    MESSAGE ("wrote " << file.getFullPathName().toStdString());
}

TEST_CASE ("fx panel: a mic cue's chain starts at its input, and its path is said against the budget")
{
    /*  Phase 9b (namespace draft 18.9): the chain drawn from "in" and the
        input's name where a media cue's says "file", its boxes the channel's
        plugins, and the path's delay in words - always, for a live voice. With
        WFG_SNAPSHOT_DIR set, fx-panel-mic.png as well. */
    ui::FxPanelComponent::Actions actions;
    ui::FxPanelComponent panel (model::Theme {}, actions);
    panel.setSize (2050, 250);

    auto reading = chainReading ("CUE00009");
    reading.cueName = "Voix solo";
    reading.cueKind = "mic";
    reading.fx.source = "in \xc2\xb7 Voix solo";
    reading.fx.live = true;
    reading.fx.fileChannels = 1;
    reading.fx.chainChannels = 2;
    reading.fx.sampleRate = 48000;
    reading.fx.inputLatency = 64;
    reading.fx.outputLatency = 56;
    reading.fx.insertLatency = 230;
    reading.fx.budgetMs = 5.0;

    CHECK (model::chainWords (reading.fx) == "7.3 ms from the microphone to the output: 2.5 ms the interface's,"
                                              " 4.8 ms its plugins' - within the 5 ms budget.");

    panel.show (reading);

    juce::Image canvas (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
    juce::Graphics g (canvas);
    panel.paintEntireComponent (g, false);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("fx-panel-mic.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("fx panel: on a sampling channel the recorder sits after the plugins before it, ahead of the EQ, and opens the take")
{
    /*  Phase 9c, stage 9c.4 (namespace draft 19.7): a mic cue on a sampling
        channel draws its chain as its track is built - the plugins before
        the recorder, the recorder, the EQ, the plugins after the player - and
        the recorder's box opens the take panel. With WFG_SNAPSHOT_DIR set,
        fx-panel-take.png as well. */
    std::vector<std::string> opened;

    ui::FxPanelComponent::Actions actions;
    actions.openTake = [&opened] (const std::string& cueId) { opened.push_back (cueId); };

    ui::FxPanelComponent panel (model::Theme {}, actions);
    panel.setSize (2300, 250);

    auto reading = chainReading ("CUE00009");
    reading.cueName = "Loop voice";
    reading.cueKind = "mic";
    reading.fx.source = "in \xc2\xb7 Voice";
    reading.fx.live = true;
    reading.fx.recorder = true;
    reading.fx.takeState = "looping";

    //  The second entry is printed into the take; the rest are heard after it.
    for (auto& strip : reading.fx.strips)
        strip.side = strip.pluginId == "PG7N0002" ? "before" : "after";

    panel.show (reading);

    auto* take = buttonTipped (panel, "Show the take");
    auto* eq = buttonTipped (panel, "Show this cue's EQ");
    auto* before = buttonTipped (panel, "Open Verb");
    auto* after = buttonTipped (panel, "Switch Test gain in");   // not on this cue yet (§105)

    REQUIRE (take != nullptr);
    REQUIRE (eq != nullptr);
    REQUIRE (before != nullptr);
    REQUIRE (after != nullptr);

    const auto x = [&panel] (juce::Component* control)
    {
        return panel.getLocalArea (control, control->getLocalBounds()).getX();
    };

    CHECK (x (before) < x (take));
    CHECK (x (take) < x (eq));
    CHECK (x (eq) < x (after));

    take->onClick();
    CHECK (opened == std::vector<std::string> { "CUE00009" });

    //  Moved to the other side, the entry is drawn there: a side is part of the chain's shape.
    for (auto& strip : reading.fx.strips)
        strip.side = "after";

    panel.show (reading);
    before = buttonTipped (panel, "Open Verb");
    take = buttonTipped (panel, "Show the take");
    REQUIRE (before != nullptr);
    REQUIRE (take != nullptr);
    CHECK (x (take) < x (before));

    juce::Image canvas (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, false);
    }

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        for (auto& strip : reading.fx.strips)
            strip.side = strip.pluginId == "PG7N0002" ? "before" : "after";

        panel.show (reading);

        const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("fx-panel-take.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("take panel: its five presses are the take verbs, offered only where the engine would apply them")
{
    /*  Phase 9c, stage 9c.4 (namespace draft 19.7): Rec, Loop, Overdub, Undo
        and Clear send the take verb of their name on the channel; Rec, Loop
        and a layer want a mic cue sounding there, as the engine does. The
        picture stacks a layer on the take, with the loop's edges and the
        playhead over it. With WFG_SNAPSHOT_DIR set, take-panel.png as well. */
    std::vector<std::string> presses;

    ui::TakePanelComponent::Actions actions;
    actions.press = [&presses] (const std::string& verb, const std::string& channel)
                    { presses.push_back (verb + " " + channel); };
    actions.keep = [&presses] (const std::string& channel, bool asCue, const std::string& after)
                   { presses.push_back (std::string (asCue ? "keep as cue " : "keep ") + channel + " after " + after); };

    ui::TakePanelComponent panel (model::Theme {}, actions);
    panel.setSize (1400, 240);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::take, "TK000002" };
    reading.cueName = "Loop voice";
    reading.cueKind = "mic";

    auto& take = reading.take;
    take.present = true;
    take.cueId = "TK000002";
    take.channelId = "TK000011";
    take.channelName = "Looper";
    take.state = "looping";
    take.length = 4.0;
    take.capacity = 10.0;
    take.loopIn = 1.0;
    take.loopOut = 3.25;
    take.playhead = 2.1;
    take.layers = 1;
    take.maxLayers = 2;
    take.holderRun = "RUN00001";
    take.holderName = "Loop voice";
    take.channelSounds = true;

    //  A picture: a take at about a half, and a layer at a quarter over its second half.
    auto set = std::make_shared<wfg::audio::TakePictureSet>();
    auto& picture = set->byChannel["TK000011"];
    picture.sampleRate = 48000;
    picture.binSamples = 4 * 256;
    picture.slots = 2;
    picture.bins = static_cast<int> (std::ceil (4.0 * 48000.0 / picture.binSamples));
    picture.peaks.assign (static_cast<std::size_t> (picture.slots * picture.bins), 0.0f);

    for (int bin = 0; bin < picture.bins; ++bin)
    {
        picture.peaks[static_cast<std::size_t> (bin)] = 0.3f + 0.2f * static_cast<float> (std::sin (bin * 0.15));

        if (bin >= picture.bins / 2)
            picture.peaks[static_cast<std::size_t> (picture.bins + bin)] = 0.25f;
    }

    panel.show (reading, set);

    std::map<std::string, juce::Button*> buttons;

    for (auto* button : buttonsUnder (panel))
        buttons[button->getButtonText().toStdString()] = button;

    for (const auto* name : { "Rec", "Loop", "Overdub", "Undo", "Clear", "Keep", "Keep as cue" })
        REQUIRE (buttons.count (name) == 1u);

    //  LOOPING, a cue sounding: a layer and Undo and Clear are offered; Loop has nothing to close.
    CHECK (buttons["Rec"]->isEnabled());
    CHECK_FALSE (buttons["Loop"]->isEnabled());
    CHECK (buttons["Overdub"]->isEnabled());
    CHECK (buttons["Undo"]->isEnabled());
    CHECK (buttons["Clear"]->isEnabled());

    for (const auto* name : { "Rec", "Overdub", "Undo", "Clear" })
        buttons[name]->onClick();

    CHECK (presses == std::vector<std::string> { "record TK000011", "overdub TK000011",
                                                 "undo TK000011", "clear TK000011" });

    /*  KEEP (9c.6): the take made a file, and as a cue, after this one. While
        a Keep writes, Keep, Undo and Clear wait; under the lock, the file
        alone. */
    CHECK (buttons["Keep"]->isEnabled());
    CHECK (buttons["Keep as cue"]->isEnabled());
    presses.clear();
    buttons["Keep"]->onClick();
    buttons["Keep as cue"]->onClick();
    CHECK (presses == std::vector<std::string> { "keep TK000011 after TK000002", "keep as cue TK000011 after TK000002" });

    take.keeping = true;
    panel.show (reading, set);
    CHECK_FALSE (buttons["Keep"]->isEnabled());
    CHECK_FALSE (buttons["Undo"]->isEnabled());
    CHECK_FALSE (buttons["Clear"]->isEnabled());

    take.keeping = false;
    take.locked = true;
    panel.show (reading, set);
    CHECK (buttons["Keep"]->isEnabled());
    CHECK_FALSE (buttons["Keep as cue"]->isEnabled());
    take.locked = false;
    panel.show (reading, set);

    /*  IT DRAWS, and with a picture to look at when somebody asks for one. A
        panel that threw or read past an end would take the window down rather
        than fail a check. */
    juce::Image canvas (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, false);
    }

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto snapshot = panel.createComponentSnapshot (panel.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("take-panel.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (snapshot, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }

    //  NOTHING SOUNDING ON THE CHANNEL: only Undo and Clear, which take something away.
    take.channelSounds = false;
    take.holderRun.clear();
    panel.show (reading, set);

    CHECK_FALSE (buttons["Rec"]->isEnabled());
    CHECK_FALSE (buttons["Overdub"]->isEnabled());
    CHECK (buttons["Undo"]->isEnabled());
    CHECK (buttons["Clear"]->isEnabled());

    //  RECORDING, and drawn growing across the longest take, with nothing to close a loop on yet.
    take.channelSounds = true;
    take.state = "recording";
    take.layers = 0;
    panel.show (reading, set);

    CHECK (buttons["Loop"]->isEnabled());
    CHECK (buttons["Undo"]->isEnabled());

    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, false);
    }

    //  A CUE WITH NO TAKE draws its sentence and nothing else, and offers nothing.
    reading.take = model::TakeReading {};
    reading.take.notice = "Only a mic cue on a sampling channel has a take.";
    panel.show (reading, nullptr);

    for (const auto* name : { "Rec", "Loop", "Overdub", "Undo", "Clear" })
        CHECK_FALSE (buttons[name]->isEnabled());

    {
        juce::Graphics g (canvas);
        panel.paintEntireComponent (g, false);
    }
}

TEST_CASE ("take panel: on a pad it draws the pad's slice, with Once, Repeat and For ever, and the steps a click away (181)")
{
    /*  Namespace draft 181: on a pad - a sound that plays a slice of the take
        - the panel has, in place of the presses and Keep, how the pad plays
        and Slice from loop; its edges are the pad's slice, written on its
        range; and under the picture, what to do next. With WFG_SNAPSHOT_DIR
        set, take-panel-pad.png and take-panel-steps.png as well. */
    std::vector<std::string> sent;

    ui::TakePanelComponent::Actions actions;
    actions.set = [&sent] (const std::string& address, const std::string& value)
                  { sent.push_back ("set " + address + " " + value); };
    actions.setMany = [&sent] (const std::vector<std::pair<std::string, std::string>>& writes)
                      {
                          std::string line = "many";

                          for (const auto& [address, value] : writes)
                              line += " " + address + "=" + value;

                          sent.push_back (line);
                      };
    actions.slice = [&sent] (const std::string& cue, double in, double out, bool toEnd, int passes)
                    {
                        sent.push_back ("slice " + cue + " " + wfg::osc::formatDouble (in) + " " + wfg::osc::formatDouble (out)
                                          + (toEnd ? " toEnd " : " ") + std::to_string (passes));
                    };
    actions.press = [&sent] (const std::string& verb, const std::string&) { sent.push_back ("press " + verb); };
    actions.dial = [&sent] (const std::string& address) { sent.push_back ("dial " + address); };

    ui::TakePanelComponent panel (model::Theme {}, actions);
    panel.setSize (1400, 240);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::take, "PAD00001" };
    reading.cueName = "Looper pad";
    reading.cueKind = "media";

    auto& take = reading.take;
    take.present = true;
    take.pad = true;
    take.cueId = "PAD00001";
    take.channelId = "TK000011";
    take.channelName = "Looper";
    take.state = "looping";
    take.length = 4.0;
    take.capacity = 10.0;
    take.loopIn = 1.0;
    take.loopOut = 3.25;
    take.playhead = 2.1;
    take.layers = 1;
    take.maxLayers = 2;
    take.rangeId = "RNG00001";
    take.sliceIn = 0.5;
    take.sliceOut = 2.0;
    take.sliceToEnd = false;
    take.passes = 1;

    auto set = std::make_shared<wfg::audio::TakePictureSet>();
    auto& picture = set->byChannel["TK000011"];
    picture.sampleRate = 48000;
    picture.binSamples = 4 * 256;
    picture.slots = 2;
    picture.bins = static_cast<int> (std::ceil (4.0 * 48000.0 / picture.binSamples));
    picture.peaks.assign (static_cast<std::size_t> (picture.slots * picture.bins), 0.0f);

    for (int bin = 0; bin < picture.bins; ++bin)
        picture.peaks[static_cast<std::size_t> (bin)] = 0.3f + 0.2f * static_cast<float> (std::sin (bin * 0.15));

    panel.show (reading, set);

    std::map<std::string, juce::Button*> buttons;

    for (auto* button : buttonsUnder (panel))
        buttons[button->getButtonText().toStdString()] = button;

    //  THE PAD'S ROW, and none of the presses: a pad records nothing.
    for (const auto* name : { "Once", "Repeat", "For ever", "Slice from loop", "?" })
    {
        REQUIRE (buttons.count (name) == 1u);
        CHECK (buttons[name]->isVisible());
    }

    for (const auto* name : { "Rec", "Loop", "Overdub", "Undo", "Clear", "Keep", "Keep as cue", "Pad from loop" })
        CHECK_FALSE (buttons[name]->isVisible());

    CHECK (buttons["Once"]->getToggleState());
    CHECK_FALSE (buttons["Repeat"]->getToggleState());
    CHECK_FALSE (buttons["For ever"]->getToggleState());

    //  FOR EVER AND REPEAT write the range's passes; Once, which it is, writes nothing.
    buttons["For ever"]->onClick();
    buttons["Repeat"]->onClick();
    buttons["Once"]->onClick();
    CHECK (sent == std::vector<std::string> { "set /godot/range/RNG00001/loops 0", "set /godot/range/RNG00001/loops 2" });
    sent.clear();

    //  The count typed is what Repeat means from then on, and is written at once.
    juce::Label* count = nullptr;

    for (auto* child : panel.getChildren())
        if (auto* label = dynamic_cast<juce::Label*> (child))
            count = label;

    REQUIRE (count != nullptr);
    count->setText ("5", juce::sendNotificationSync);
    buttons["Repeat"]->onClick();
    CHECK (sent == std::vector<std::string> { "set /godot/range/RNG00001/loops 5", "set /godot/range/RNG00001/loops 5" });
    sent.clear();

    take.passes = 0;
    panel.show (reading, set);
    CHECK (buttons["For ever"]->getToggleState());
    CHECK_FALSE (buttons["Once"]->getToggleState());

    //  THE LOOP'S POINTS TAKEN AS THE SLICE: both rows in one step.
    CHECK (buttons["Slice from loop"]->isEnabled());
    buttons["Slice from loop"]->onClick();
    CHECK (sent == std::vector<std::string> { "many /godot/range/RNG00001/in=1 /godot/range/RNG00001/out=3.25" });
    sent.clear();

    /*  AN EDGE DRAGGED is the slice's, on its range - never the loop's
        point, and never the dial. The picture is the panel less ten pixels
        each side, four seconds wide: the out edge stands at its middle. */
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };

    const auto mouse = [&] (float x, bool dragged)
    {
        const juce::Point<float> at { x, 120.0f };
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, left, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &panel, &panel, now, at, now, 1, dragged);
    };

    const auto xOf = [&panel] (double seconds) { return 10.0f + static_cast<float> (seconds / 4.0) * static_cast<float> (panel.getWidth() - 20); };

    panel.mouseDown (mouse (xOf (2.0), false));
    panel.mouseDrag (mouse (xOf (3.0), true));
    panel.mouseUp (mouse (xOf (3.0), true));
    REQUIRE (sent.size() == 1u);
    CHECK (sent.front().starts_with ("set /godot/range/RNG00001/out 3"));
    sent.clear();

    //  The in edge cannot cross the out: it stops a hundredth of a second short of it.
    panel.mouseDown (mouse (xOf (0.5), false));
    panel.mouseDrag (mouse (xOf (3.9), true));
    panel.mouseUp (mouse (xOf (3.9), true));
    CHECK (sent == std::vector<std::string> { "set /godot/range/RNG00001/in 1.99" });
    sent.clear();

    const auto shoot = [&panel] (const char* name)
    {
        juce::Image canvas (juce::Image::ARGB, panel.getWidth(), panel.getHeight(), true);
        {
            juce::Graphics g (canvas);
            panel.paintEntireComponent (g, false);
        }

        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        {
            const auto snapshot = panel.createComponentSnapshot (panel.getLocalBounds());
            const juce::File file { juce::File (dir).getChildFile (name) };
            file.getParentDirectory().createDirectory();
            file.deleteFile();

            juce::FileOutputStream out { file };
            REQUIRE (out.openedOk());

            juce::PNGImageFormat png;
            CHECK (png.writeImageToStream (snapshot, out));
            MESSAGE ("wrote " << file.getFullPathName().toStdString());
        }
    };

    take.passes = 3;
    panel.show (reading, set);
    shoot ("take-panel-pad.png");

    /*  A PAD WITH NO RANGE plays the whole take: For ever makes its range, to
        the take's end, born looping; and an edge let go makes it where the
        hand left it. */
    take.rangeId.clear();
    take.sliceIn = 0.0;
    take.sliceOut = 0.0;
    take.sliceToEnd = true;
    take.passes = 1;
    panel.show (reading, set);

    buttons["For ever"]->onClick();
    CHECK (sent == std::vector<std::string> { "slice PAD00001 0 4 toEnd 0" });
    sent.clear();

    panel.mouseDown (mouse (xOf (4.0), false));
    panel.mouseDrag (mouse (xOf (1.0), true));
    CHECK (sent.empty());                           // drawn, not written, until the hand lets go
    panel.mouseUp (mouse (xOf (1.0), true));
    REQUIRE (sent.size() == 1u);
    CHECK (sent.front().starts_with ("slice PAD00001 0 1"));
    CHECK (sent.front().ends_with (" 1"));
    CHECK (sent.front().find ("toEnd") == std::string::npos);
    sent.clear();

    buttons["Slice from loop"]->onClick();
    CHECK (sent == std::vector<std::string> { "slice PAD00001 1 3.25 1" });
    sent.clear();

    //  UNDER THE LOCK: read, said, and nothing offered - the slice is the show's.
    take.rangeId = "RNG00001";
    take.sliceIn = 0.5;
    take.sliceOut = 2.0;
    take.sliceToEnd = false;
    take.locked = true;
    panel.show (reading, set);

    for (const auto* name : { "Once", "Repeat", "For ever", "Slice from loop" })
        CHECK_FALSE (buttons[name]->isEnabled());

    panel.mouseDown (mouse (xOf (2.0), false));
    panel.mouseDrag (mouse (xOf (3.0), true));
    panel.mouseUp (mouse (xOf (3.0), true));
    CHECK (sent.empty());
    take.locked = false;

    //  BACK ON A MIC CUE: the presses again, and the pad's row gone.
    take.pad = false;
    take.rangeId.clear();
    take.channelSounds = true;
    take.holderRun = "RUN00001";
    take.holderName = "Loop voice";
    reading.cueKind = "mic";
    panel.show (reading, set);

    for (const auto* name : { "Rec", "Loop", "Overdub", "Undo", "Clear", "Keep", "Keep as cue", "Pad from loop", "?" })
        CHECK (buttons[name]->isVisible());

    for (const auto* name : { "Once", "Repeat", "For ever", "Slice from loop" })
        CHECK_FALSE (buttons[name]->isVisible());

    shoot ("take-panel-steps.png");

    //  THE CARD: every step, in the font it is drawn in.
    const auto card = ui::TakePanelComponent::helpText();
    CHECK (card.contains ("SAMPLING LIVE ON A CHANNEL"));
    CHECK (card.contains ("PLAYING SLICES OF THE TAKE"));
    CHECK (card.contains ("KEEPING IT"));
    CHECK (card.containsChar (juce::juce_wchar (0x2022)));      // the bullets came through as UTF-8
}

TEST_CASE ("run pane: a run at a speed other than one says so beside its name, after whatever else it says")
{
    /*  Namespace draft §22.7: "×0.5" beside a media run, and after a
        sampler member's strip. Painted, so a layout that lost it would at least
        be drawn; with WFG_SNAPSHOT_DIR set, run-pane-speed.png as well. */
    const auto media = [] (const char* runId, const char* name, double rate, const char* words)
    {
        model::RunRow row;
        row.id = runId;
        row.cueId = std::string ("CUE") + runId;
        row.cueName = name;
        row.kind = "media";
        row.state = "playing";
        row.position = "12.5";
        row.rate = rate;
        row.samplerWords = words;
        return row;
    };

    const std::vector<model::RunRow> rows { media ("RUN00001", "Slowed", 0.5, ""),
                                            media ("RUN00002", "At one", 1.0, ""),
                                            media ("RUN00003", "Pad", 2.0, "on 3") };

    ui::RunPaneComponent pane (model::Theme {}, {});
    pane.setSize (450, 200);
    pane.show (rows, {});

    juce::Image canvas (juce::Image::ARGB, 450, 200, true);
    juce::Graphics g (canvas);
    pane.paintEntireComponent (g, false);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto picture = pane.createComponentSnapshot (pane.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("run-pane-speed.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("run pane: a mic run says the channel it is on, that it waits for one, or that it rings out")
{
    /*  Phase 9b (namespace draft 18.9): the words a mic run reads beside its
        name, drawn where a sampler member's are. With WFG_SNAPSHOT_DIR set,
        run-pane-mic.png as well. */
    const auto mic = [] (const char* runId, const char* name, const char* runState, const char* words)
    {
        model::RunRow row;
        row.id = runId;
        row.cueId = std::string ("CUE") + runId;
        row.cueName = name;
        row.kind = "mic";
        row.state = runState;
        row.liveWords = words;
        return row;
    };

    const std::vector<model::RunRow> rows { mic ("MIC00001", "Voix solo", "playing", "on Vox 1"),
                                            mic ("MIC00002", "Voix deux", "armed", "waiting for Vox 1"),
                                            mic ("MIC00003", "Choeur", "stopping", "ringing out") };

    ui::RunPaneComponent pane (model::Theme {}, {});
    pane.setSize (450, 200);
    pane.show (rows, {});

    juce::Image canvas (juce::Image::ARGB, 450, 200, true);
    juce::Graphics g (canvas);
    pane.paintEntireComponent (g, false);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto picture = pane.createComponentSnapshot (pane.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("run-pane-mic.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("run pane: a timecode run shows its code's label where a sound shows its seconds, and a bar only with a length")
{
    /*  Namespace draft §59 (TC.8): "01:00:12:04" in the clock cell, the
        engine's own label; a code that runs until it is stopped has no end to
        be part-way to and draws no bar, one with a length draws its head
        across it. Painted too, and with WFG_SNAPSHOT_DIR set,
        run-pane-timecode.png. */
    const auto code = [] (const char* runId, const char* name, const char* label, double length)
    {
        model::RunRow row;
        row.id = runId;
        row.cueId = std::string ("CUE") + runId;
        row.cueName = name;
        row.kind = "timecode";
        row.state = "playing";
        row.position = "12.2";
        row.seconds = 12.16;
        row.timecode = label;
        row.length = length;
        return row;
    };

    model::RunRow sound;
    sound.id = "RUNSOUND";
    sound.cueId = "CUESOUND";
    sound.cueName = "Song";
    sound.kind = "media";
    sound.state = "playing";
    sound.position = "12.2";
    sound.seconds = 12.16;

    const std::vector<model::RunRow> rows { code ("RUNTC001", "Show code", "01:00:12:04", 0.0),
                                            code ("RUNTC002", "Song code", "10:00:12;04", 30.0),
                                            sound };

    ui::RunPaneComponent pane (model::Theme {}, {});
    pane.setSize (450, 200);
    pane.show (rows, {});

    //  The label, not the seconds - drop-frame's semicolon and all - and a sound's seconds as ever.
    CHECK (pane.clockOf (0) == "01:00:12:04");
    CHECK (pane.clockOf (1) == "10:00:12;04");
    CHECK (pane.clockOf (2) == "12.2");
    CHECK (pane.clockOf (3).isEmpty());

    //  Until stopped, no bar; with a length, a head.
    CHECK_FALSE (pane.drawsHead (0));
    CHECK (pane.drawsHead (1));
    CHECK_FALSE (pane.drawsHead (3));

    /*  AND THE PICTURE AGREES: the same rows painted with and without the
        length differ, and two labels paint two different clocks. */
    const auto painted = [] (const std::vector<model::RunRow>& drawn)
    {
        ui::RunPaneComponent one (model::Theme {}, {});
        one.setSize (450, 60);
        one.show (drawn, {});

        juce::Image canvas (juce::Image::ARGB, 450, 60, true);
        juce::Graphics g (canvas);
        one.paintEntireComponent (g, false);
        return canvas;
    };

    const auto differ = [] (const juce::Image& a, const juce::Image& b)
    {
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                    return true;

        return false;
    };

    CHECK (differ (painted ({ code ("RUNTC003", "Code", "01:00:12:04", 0.0) }),
                   painted ({ code ("RUNTC003", "Code", "01:00:12:04", 30.0) })));
    CHECK (differ (painted ({ code ("RUNTC003", "Code", "01:00:12:04", 0.0) }),
                   painted ({ code ("RUNTC003", "Code", "02:00:12:04", 0.0) })));

    juce::Image canvas (juce::Image::ARGB, 450, 200, true);
    juce::Graphics g (canvas);
    pane.paintEntireComponent (g, false);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto picture = pane.createComponentSnapshot (pane.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("run-pane-timecode.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("run pane: a timecode run is scrubbed - geared over its length or a minute, its ghost saying the label, sought once on release")
{
    /*  Namespace draft §59 (TC.8): `run.seek` moves a running code since TC.7
        and `run/seekable` says when. A code with a length is held to it; one
        that runs until it is stopped is geared a minute across the strip, as a
        scene with no known length is; the ghost's box says the label a release
        would land on; and one seek is sent, when the hand lets go - each seek
        relocates the code, and a desk chasing it with it. */
    std::vector<std::pair<std::string, double>> sought;

    ui::RunPaneComponent::Actions actions;
    actions.seek = [&sought] (const std::string& runId, double seconds) { sought.emplace_back (runId, seconds); };

    const auto code = [] (const char* runId, double seconds, double length)
    {
        model::RunRow row;
        row.id = runId;
        row.cueId = std::string ("CUE") + runId;
        row.cueName = "Show code";
        row.kind = "timecode";
        row.state = "playing";
        row.seekable = true;
        row.seconds = seconds;
        row.length = length;
        row.codeFrom = "01:00:00:00";
        row.codeRate = "25";
        row.timecode = model::labelAt (row.codeFrom, row.codeRate, seconds);
        return row;
    };

    const auto middle = static_cast<float> (juce::roundToInt (model::Theme {}.row * model::Theme {}.type)) / 2.0f;

    //  A code with a length of 30 s, 10 s in.
    ui::RunPaneComponent pane (model::Theme {}, actions);
    pane.setSize (450, 300);
    pane.show ({ code ("RUNTC010", 10.0, 30.0) }, {});

    ScrubHand hand { pane.rowsSurface() };

    hand.press (100.0f, middle);
    REQUIRE (pane.ghostX() >= 0);
    CHECK (pane.ghostSecond() == doctest::Approx (10.0));
    CHECK (pane.ghostClock() == "01:00:10:00");

    //  A hundred pixels to the right: how far that goes is the length's gearing.
    hand.drag (200.0f, middle);
    const auto overLength = pane.ghostSecond() - 10.0;
    CHECK (overLength > 0.0);
    CHECK (pane.ghostClock() == juce::String (model::labelAt ("01:00:00:00", "25", pane.ghostSecond())));

    //  Held to its length at the right; nothing sent while the hand moves.
    hand.drag (440.0f, middle);
    CHECK (pane.ghostSecond() == doctest::Approx (30.0));
    CHECK (sought.empty());

    hand.drag (150.0f, middle);
    const auto settled = pane.ghostSecond();
    REQUIRE (settled > 0.0);
    REQUIRE (settled < 30.0);

    hand.release (150.0f, middle);
    REQUIRE (sought.size() == 1u);
    CHECK (sought[0].first == "RUNTC010");
    CHECK (sought[0].second == doctest::Approx (settled));
    CHECK (pane.ghostX() == -1);
    CHECK (pane.ghostClock().isEmpty());

    //  Until stopped, 125 s in: the same hundred pixels go twice as far - a minute across the strip, not thirty seconds.
    sought.clear();
    pane.show ({ code ("RUNTC011", 125.0, 0.0) }, {});

    hand.press (100.0f, middle);
    REQUIRE (pane.ghostX() >= 0);
    CHECK (pane.ghostSecond() == doctest::Approx (125.0));
    CHECK (pane.ghostClock() == "01:02:05:00");
    const auto taken = pane.ghostX();

    hand.drag (200.0f, middle);
    const auto overMinute = pane.ghostSecond() - 125.0;
    CHECK (overMinute == doctest::Approx (2.0 * overLength));

    //  And its ghost moves under the hand, drawn over the minute around where it was taken.
    CHECK (pane.ghostX() > taken);

    hand.release (200.0f, middle);
    REQUIRE (sought.size() == 1u);
    CHECK (sought[0].second == doctest::Approx (125.0 + overMinute));

    //  One the engine says will not move - over, taken back - is not taken at all.
    sought.clear();
    auto still = code ("RUNTC012", 5.0, 0.0);
    still.seekable = false;
    pane.show ({ still }, {});

    hand.press (100.0f, middle);
    CHECK (pane.ghostX() == -1);
    hand.drag (200.0f, middle);
    hand.release (200.0f, middle);
    CHECK (sought.empty());
}

namespace
{
    /*  A TREE BY HAND: the few nodes the plugin windows read, sorted as a
        snapshot must be. Enough for a media cue with the test gain switched
        in, a memo beside it, and the set's one entry. */
    std::shared_ptr<const wfg::tree::TreeSnapshot> editorTree (bool withInsert, const std::string& bundle = {})
    {
        std::vector<wfg::tree::Node> nodes;

        const auto add = [&nodes] (const std::string& address, wfg::osc::Value value)
        {
            wfg::tree::Node node;
            node.address = address;
            node.values.push_back (std::move (value));
            nodes.push_back (std::move (node));
        };

        using wfg::osc::Value;
        add ("/godot/cue/CUE00001/kind", Value::string ("media"));
        add ("/godot/cue/CUE00001/name", Value::string ("Steady"));
        add ("/godot/cue/CUE00001/number", Value::string ("1"));
        add ("/godot/cue/CUE00002/kind", Value::string ("memo"));
        add ("/godot/cue/CUE00002/name", Value::string ("Memo"));
        add ("/godot/cue/CUE00002/number", Value::string ("2"));

        if (withInsert)
        {
            add ("/godot/fx/FX7N0001/cue", Value::string ("CUE00001"));
            add ("/godot/fx/FX7N0001/enabled", Value::boolean (true));
            add ("/godot/fx/FX7N0001/plugin", Value::string ("PG7N0001"));
            add ("/godot/fx/FX7N0001/values", Value::string ("0:0.25"));
        }

        if (! bundle.empty())
            add ("/godot/document/path", Value::string (bundle));

        add ("/godot/plugin/PG7N0001/identifier", Value::string ("godot:test-gain"));
        add ("/godot/plugin/PG7N0001/name", Value::string ("Test gain"));
        add ("/godot/plugin/PG7N0001/paramCount", Value::string ("2"));

        std::sort (nodes.begin(), nodes.end(), [] (const auto& a, const auto& b) { return a.address < b.address; });
        return std::make_shared<const wfg::tree::TreeSnapshot> (1, nullptr, nullptr, std::move (nodes));
    }

    wfg::plugin::EditorLaunch launchOfThisBinary()
    {
        wfg::plugin::EditorLaunch launch;
        launch.executable = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFullPathName().toStdString();
        launch.leadingArgs = { "plugin-editor" };
        return launch;
    }

    /** The editors' timer, turned by hand until `done` or a deadline. */
    template <typename Done>
    bool serviceUntil (ui::PluginEditors& editors, Done done, int milliseconds = 10000)
    {
        const auto until = juce::Time::getMillisecondCounter() + static_cast<juce::uint32> (milliseconds);

        while (juce::Time::getMillisecondCounter() < until)
        {
            editors.service();

            if (done())
                return true;

            juce::Thread::sleep (10);
        }

        editors.service();
        return done();
    }
}

TEST_CASE ("plugin windows: Edit... opens a helper on the cue, a turn is one write on its insert, the lock closes it")
{
    /*  The author's design, 2026-09-25: the plugin's own window, in a helper
        process, following the pick. Driven here headless - the helper is this
        test binary - with the tree built by hand, so what is pinned is the
        client's half: which helper opens, what it is told, where what it
        reports is written, and when it goes. */
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("wfg-editors-ui-" + juce::Uuid().toDashedString());

    std::vector<std::pair<std::string, std::string>> written, made;
    auto changes = 0;

    ui::PluginEditors::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.createFx = [&] (const std::string& cue, const std::string& plugin) { made.emplace_back (cue, plugin); };
    actions.changed = [&] { ++changes; };

    std::vector<std::vector<std::string>> kept;
    actions.capture = [&] (const std::string& fxId, const std::string& file, const std::string& values)
    { kept.push_back ({ fxId, file, values }); };

    {
        ui::PluginEditors editors (actions, {}, folder.getFullPathName().toStdString(), launchOfThisBinary(), true);
        const auto bundle = folder.getChildFile ("show");
        const auto tree = editorTree (true, bundle.getFullPathName().toStdString());

        editors.edit (*tree, "CUE00001", "PG7N0001", false);
        auto* host = editors.hostFor ("PG7N0001");
        REQUIRE (host != nullptr);
        CHECK (made.empty());

        //  Up, on the cue, at the cue's value - and saying so in the chain's words.
        REQUIRE (serviceUntil (editors, [&] { return host->status() == wfg::plugin::EditorHost::Status::open
                                                     && host->subjectTaken() >= 1u
                                                     && std::abs (host->currentValue (0) - 0.25f) < 1.0e-4f; }));
        CHECK (editors.words().at ("PG7N0001") == "its window is open");
        CHECK (changes > 0);
        CHECK (written.empty());

        SUBCASE ("a turn in the plugin's window is one node.set on that cue's insert")
        {
            host->poke (0, 0.7f);
            REQUIRE (serviceUntil (editors, [&] { return ! written.empty(); }));
            REQUIRE (written.size() == 1);
            CHECK (written[0] == std::pair<std::string, std::string> ("/godot/fx/FX7N0001/p0", "0.7"));
        }

        SUBCASE ("the window follows the pick, and on a memo a turn goes nowhere")
        {
            editors.follow (*tree, "CUE00002", false);
            REQUIRE (serviceUntil (editors, [&] { return host->subjectTaken() >= 2u; }));

            host->poke (0, 0.1f);
            juce::Thread::sleep (150);
            editors.service();
            CHECK (written.empty());
        }

        SUBCASE ("the plugin's whole state is kept with the cue: one fx.capture, the file in the bundle")
        {
            host->poke (-1, 0.0f);      // Pad: no parameter, only state
            REQUIRE (serviceUntil (editors, [&] { return ! kept.empty(); }, 6000));
            REQUIRE (kept.size() == 1);
            CHECK (kept[0][0] == "FX7N0001");
            CHECK (kept[0][1].rfind ("state/PG7N0001-", 0) == 0);
            CHECK (kept[0][2] == "0:0.25 1:0");
            CHECK (bundle.getChildFile ("plugins").getChildFile (juce::String (kept[0][1])).existsAsFile());
        }

        SUBCASE ("the lock closes every window and says why")
        {
            editors.follow (*tree, "CUE00001", true);
            CHECK (editors.hostFor ("PG7N0001") == nullptr);
            CHECK (editors.words().at ("PG7N0001") == "closed: the show is locked");

            //  And Edit... under the lock says why rather than opening.
            editors.edit (*tree, "CUE00001", "PG7N0001", true);
            CHECK (editors.hostFor ("PG7N0001") == nullptr);
            CHECK (editors.words().at ("PG7N0001").find ("locked") != std::string::npos);
        }

        SUBCASE ("its close button ends the helper, and the box goes quiet")
        {
            host->poke (-2, 0.0f);
            REQUIRE (serviceUntil (editors, [&] { return editors.hostFor ("PG7N0001") == nullptr; }, 5000));
            CHECK (editors.words().count ("PG7N0001") == 0);
        }
    }

    folder.deleteRecursively();
}

TEST_CASE ("plugin windows: Edit... on an insert the cue has not got switches it in, then opens")
{
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("wfg-editors-ui-" + juce::Uuid().toDashedString());

    std::vector<std::pair<std::string, std::string>> made;

    ui::PluginEditors::Actions actions;
    actions.createFx = [&] (const std::string& cue, const std::string& plugin) { made.emplace_back (cue, plugin); };

    {
        ui::PluginEditors editors (actions, {}, folder.getFullPathName().toStdString(), launchOfThisBinary(), true);

        editors.edit (*editorTree (false), "CUE00001", "PG7N0001", false);
        REQUIRE (made.size() == 1);
        CHECK (made[0] == std::pair<std::string, std::string> ("CUE00001", "PG7N0001"));
        CHECK (editors.hostFor ("PG7N0001") == nullptr);
        CHECK (editors.words().at ("PG7N0001").find ("switching it in") != std::string::npos);

        SUBCASE ("the tree shows the insert: the window opens")
        {
            editors.follow (*editorTree (true), "CUE00001", false);
            CHECK (editors.hostFor ("PG7N0001") != nullptr);
        }

        SUBCASE ("the pick moves on first: it is forgotten")
        {
            editors.follow (*editorTree (false), "CUE00002", false);
            editors.follow (*editorTree (true), "CUE00002", false);
            CHECK (editors.hostFor ("PG7N0001") == nullptr);
            CHECK (editors.words().count ("PG7N0001") == 0);
        }
    }

    folder.deleteRecursively();
}

namespace
{
    /*  AN AUX WITH A PLUGIN OF ITS OWN, and a media cue picked in the list
        that cannot have it (namespace draft §147). */
    std::shared_ptr<const wfg::tree::TreeSnapshot> auxEditorTree (bool withInsert)
    {
        std::vector<wfg::tree::Node> nodes;

        const auto add = [&nodes] (const std::string& address, wfg::osc::Value value)
        {
            wfg::tree::Node node;
            node.address = address;
            node.values.push_back (std::move (value));
            nodes.push_back (std::move (node));
        };

        using wfg::osc::Value;
        add ("/godot/cue/CUE00001/kind", Value::string ("media"));
        add ("/godot/cue/CUE00001/name", Value::string ("Steady"));
        add ("/godot/cue/CUE00001/number", Value::string ("1"));

        if (withInsert)
        {
            add ("/godot/fx/FX7N0002/cue", Value::string ("AUX00001"));
            add ("/godot/fx/FX7N0002/enabled", Value::boolean (true));
            add ("/godot/fx/FX7N0002/plugin", Value::string ("PG7N0002"));
            add ("/godot/fx/FX7N0002/values", Value::string ("0:0.25"));
        }

        add ("/godot/plugin/PG7N0002/identifier", Value::string ("godot:test-gain"));
        add ("/godot/plugin/PG7N0002/name", Value::string ("Test gain"));
        add ("/godot/plugin/PG7N0002/paramCount", Value::string ("2"));

        add ("/godot/slot/AUX00001/access", Value::string ("shared"));
        add ("/godot/slot/AUX00001/kind", Value::string ("rackChannel"));
        add ("/godot/slot/AUX00001/name", Value::string ("Reverb"));
        add ("/godot/slot/AUX00001/plugins", Value::string ("PG7N0002"));
        add ("/godot/slot/order", Value::string ("AUX00001"));

        std::sort (nodes.begin(), nodes.end(), [] (const auto& a, const auto& b) { return a.address < b.address; });
        return std::make_shared<const wfg::tree::TreeSnapshot> (1, nullptr, nullptr, std::move (nodes));
    }
}

TEST_CASE ("plugin windows: an aux's plugin opens on the aux and stays on it while a cue is picked (namespace draft §147)")
{
    /*  The author, 2026-11-23, could not reach an aux's plugins. The window
        followed the list's pick, which is never an aux: on the picked cue it
        was greyed - and since §145 hidden - the moment it opened. */
    const auto folder = juce::File::getSpecialLocation (juce::File::tempDirectory)
                            .getChildFile ("wfg-editors-ui-" + juce::Uuid().toDashedString());

    std::vector<std::pair<std::string, std::string>> written, made;

    ui::PluginEditors::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.createFx = [&] (const std::string& cue, const std::string& plugin) { made.emplace_back (cue, plugin); };

    {
        ui::PluginEditors editors (actions, {}, folder.getFullPathName().toStdString(), launchOfThisBinary(), true);

        SUBCASE ("open on the aux, a cue picked: a turn is one write on the aux's insert")
        {
            const auto tree = auxEditorTree (true);

            editors.edit (*tree, "AUX00001", "PG7N0002", false);
            auto* host = editors.hostFor ("PG7N0002");
            REQUIRE (host != nullptr);
            CHECK (made.empty());

            REQUIRE (serviceUntil (editors, [&] { return host->status() == wfg::plugin::EditorHost::Status::open
                                                         && host->subjectTaken() >= 1u
                                                         && std::abs (host->currentValue (0) - 0.25f) < 1.0e-4f; }));

            //  The pass after: the list's pick is the cue that sends into it.
            const auto taken = host->subjectTaken();
            editors.follow (*tree, "CUE00001", false);
            juce::Thread::sleep (150);
            editors.service();
            CHECK (host->subjectTaken() == taken);

            host->poke (0, 0.7f);
            REQUIRE (serviceUntil (editors, [&] { return ! written.empty(); }));
            REQUIRE (written.size() == 1);
            CHECK (written[0] == std::pair<std::string, std::string> ("/godot/fx/FX7N0002/p0", "0.7"));
        }

        SUBCASE ("not switched in on the aux yet: Edit... switches it in, and opens with a cue picked")
        {
            editors.edit (*auxEditorTree (false), "AUX00001", "PG7N0002", false);
            REQUIRE (made.size() == 1);
            CHECK (made[0] == std::pair<std::string, std::string> ("AUX00001", "PG7N0002"));
            CHECK (editors.hostFor ("PG7N0002") == nullptr);

            editors.follow (*auxEditorTree (false), "CUE00001", false);
            CHECK (editors.words().at ("PG7N0002").find ("switching it in") != std::string::npos);

            editors.follow (*auxEditorTree (true), "CUE00001", false);
            CHECK (editors.hostFor ("PG7N0002") != nullptr);
        }
    }

    folder.deleteRecursively();
}

TEST_CASE ("new-cue bar: four buttons open their list under themselves, the rest make a cue")
{
    /*  The author (2026-09-27): "+ group" and "+ transport" show a vertical
        list, and so do "+ midi" and "+ mic"; "+ start" went into the
        transport list. What a window-less test can see is which buttons
        there are, which of them ask for a list - with themselves as the place
        to show it - and that the rest still make their cue at once. */
    std::vector<std::string> created;
    std::vector<std::pair<std::string, juce::Component*>> chosen;

    ui::NewCueBarComponent::Actions actions;
    actions.create = [&created] (const std::string& kind) { created.push_back (kind); };
    actions.choose = [&chosen] (const std::string& kind, juce::Component& button)
    {
        chosen.emplace_back (kind, &button);
    };

    ui::NewCueBarComponent bar (model::Theme {}, actions);
    bar.setBounds (0, 0, 1400, bar.preferredHeight());

    const auto buttons = buttonsUnder (bar);
    REQUIRE (buttons.size() == model::cueKinds().size());

    /*  THE KIND AND NOTHING BEFORE IT (2026-09-30): "Add" is said once, at the
        head of the row, and not as a plus on every button. */
    for (auto* button : buttons)
    {
        CHECK_FALSE (button->getButtonText().startsWith ("+"));
        CHECK_FALSE (button->getButtonText().startsWith ("start"));
    }

    // A click, as the button delivers it (triggerClick posts, and this build runs no nested loop).
    for (auto* button : buttons)
        if (button->onClick)
            button->onClick();

    CHECK (chosen.size() == 7);   // group, transport, midi, mic, video (Phase 8a), media (§38) and radio (§161)
    for (const auto& [kind, anchor] : chosen)
    {
        CAPTURE (kind);
        CHECK (model::opensList (kind));

        const auto at = std::find_if (buttons.begin(), buttons.end(), [target = anchor] (juce::Button* button)
                                      { return button == target; });
        REQUIRE (at != buttons.end());
        CHECK ((*at)->getButtonText().endsWith (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xbe"))));
    }

    CHECK (created.size() == model::cueKinds().size() - 7);
    for (const auto& kind : created)
        CHECK_FALSE (model::opensList (kind));

    /*  AND THE LIST AS JUCE IS HANDED IT: every line to click answers the
        choice it names, headings and greyed sentences answer nothing. */
    const auto lines = model::transportMenu ("Rain", "after Rain");
    const auto menu = ui::newCueMenu (lines);

    int items = 0;
    int enabled = 0;

    for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
    {
        const auto& item = it.getItem();

        if (item.isSectionHeader || item.isSeparator)
            continue;

        ++items;

        if (! item.isEnabled)
            continue;

        ++enabled;
        const auto [choice, wrap] = ui::choiceOfMenuItem (item.itemID);
        REQUIRE (choice >= 0);
        REQUIRE (static_cast<std::size_t> (choice) < model::transportChoices().size());
        CHECK_FALSE (wrap);
        CHECK (item.text.startsWith (juce::String (model::transportChoices()[static_cast<std::size_t> (choice)].label)));
    }

    CHECK (enabled == static_cast<int> (model::transportChoices().size()));
    CHECK (items == enabled + 1);   // the sentence saying where it lands

    CHECK (ui::choiceOfMenuItem (0).first == -1);
    CHECK (ui::choiceOfMenuItem (1) == std::make_pair (0, false));
    CHECK (ui::choiceOfMenuItem (2) == std::make_pair (0, true));
    CHECK (ui::choiceOfMenuItem (7) == std::make_pair (3, false));

    /*  SQUEEZED, the words give way and the pictures and list marks do not
        (author, 2026-09-30: "Can the icon and arrow be visible at all
        times"). Drawn at three widths through the window's own look; with
        WFG_SNAPSHOT_DIR set, each is written out to be looked at. */
    const model::Theme theme;
    ui::Look look (theme);
    bar.setLookAndFeel (&look);

    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    for (const auto width : { 1400, 760, 420 })
    {
        bar.setBounds (0, 0, width, bar.preferredHeight());

        const auto picture = bar.createComponentSnapshot (bar.getLocalBounds());
        CHECK (picture.isValid());

        //  Every word or none: wide, all of them; squeezed, not one.
        auto wordless = 0;

        for (auto* button : buttonsUnder (bar))
            if (static_cast<bool> (button->getProperties()[ui::Look::iconOnly()]))
                ++wordless;

        if (width == 1400)
            CHECK (wordless == 0);
        else if (width == 420)
            CHECK (wordless == static_cast<int> (model::cueKinds().size()));
        else
            CHECK ((wordless == 0 || wordless == static_cast<int> (model::cueKinds().size())));

        if (dir.isNotEmpty())
        {
            const auto file = juce::File (dir).getChildFile ("new-cue-bar-" + juce::String (width) + ".png");
            file.getParentDirectory().createDirectory();
            file.deleteFile();

            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (picture, out);
        }
    }

    bar.setLookAndFeel (nullptr);
}

TEST_CASE ("osc grid: a cue's messages in a window of their own, a value typed in a cell written to its message")
{
    /*  The author, 2026-10-17: the grid of WFS-DIY's scope for a snapshot cue,
        in its own window, a cell typed in (namespace draft §80). Never opened
        here, so nothing comes up on a screen: what it holds and writes is
        asked of it hidden. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::OscGridWindow::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

    ui::OscGridWindow window (model::Theme {}, actions);

    const auto row = [] (const std::string& id, const std::string& address, const std::string& payload)
    {
        model::OscMessageRow made;
        made.id = id;
        made.base = id.empty() ? std::string ("/godot/cue/OSC00001/") : "/godot/message/" + id + "/";
        made.address = address;
        made.value = "f:" + payload;

        model::OscArgument arg;
        arg.tag = 'f';
        arg.payload = payload;
        arg.number = true;
        made.args.push_back (arg);
        return made;
    };

    model::OscMessagesReading reading;
    reading.cueId = "OSC00001";
    reading.rows = { row ({}, "/wfs/input/1/positionX", "0.5"),
                     row ("MSG00001", "/wfs/input/2/positionX", "1"),
                     row ("MSG00002", "/wfs/input/1/positionY", "2") };

    window.show (reading, "Snapshot");
    CHECK (window.cueId() == "OSC00001");

    const auto& grid = window.gridForTest();
    REQUIRE (grid.tables.size() == 1u);
    CHECK (grid.tables[0].columns.size() == 2u);
    CHECK (grid.tables[0].parameters.size() == 2u);
    CHECK (window.statusForTest().contains ("3 values"));

    //  Its cells lie in a row, left to right, the parameter's label before them.
    const auto first = window.cellBoundsForTest (0, 0, 0);
    const auto second = window.cellBoundsForTest (0, 0, 1);
    CHECK (second.getX() > first.getX());
    CHECK (second.getY() == first.getY());

    //  The cue's own message typed into: its value row, at its type.
    CHECK (window.typeIntoCellForTest (0, 0, 0, "0.75"));
    REQUIRE (written.size() == 1u);
    CHECK (written[0].first == "/godot/cue/OSC00001/value");
    CHECK (written[0].second == "f:0.75");

    //  A further message's.
    CHECK (window.typeIntoCellForTest (0, 0, 1, "3"));
    REQUIRE (written.size() == 2u);
    CHECK (written[1].first == "/godot/message/MSG00001/value");

    //  Words that are not its type: nothing written, and said.
    CHECK (window.typeIntoCellForTest (0, 1, 0, "loud"));
    CHECK (written.size() == 2u);
    CHECK (window.statusForTest().contains ("loud"));

    //  An empty cell stays empty - the grid adds nothing.
    CHECK_FALSE (window.typeIntoCellForTest (0, 1, 1, "4"));
    CHECK (written.size() == 2u);

    //  Locked: read only, and said.
    reading.locked = true;
    window.show (reading, "Snapshot");
    CHECK_FALSE (window.typeIntoCellForTest (0, 0, 0, "9"));
    CHECK (written.size() == 2u);
    CHECK (window.statusForTest().contains ("locked"));

    //  With WFG_SNAPSHOT_DIR set, osc-grid.png: the window's content, drawn without a screen.
    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        if (auto* content = window.getContentComponent())
        {
            const auto picture = content->createComponentSnapshot (content->getLocalBounds());
            const juce::File file { juce::File (dir).getChildFile ("osc-grid.png") };
            file.getParentDirectory().createDirectory();
            file.deleteFile();

            juce::FileOutputStream out { file };
            REQUIRE (out.openedOk());
            CHECK (juce::PNGImageFormat().writeImageToStream (picture, out));
            MESSAGE ("wrote " << file.getFullPathName().toStdString());
        }
}

TEST_CASE ("osc tables: a column dragged wider by its edge in the head, kept on this computer, a double click putting it back (§98)")
{
    /*  The author, 2026-10-20: "In the OSC table, could the different column
        width be user adjustable?" - both tables, his pick, and "local and not
        saved with the show". Type at 1, so a pixel dragged is a unit kept. */
    model::Theme theme;
    theme.type = 1.0;

    std::map<std::string, int> kept;
    const auto widthOf = [&kept] (const std::string& column) -> std::optional<int>
    {
        if (const auto found = kept.find (column); found != kept.end())
            return found->second;

        return std::nullopt;
    };
    const auto keepWidth = [&kept] (const std::string& column, int width)
    {
        if (width <= 0)
            kept.erase (column);
        else
            kept[column] = width;
    };

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };

    const auto mouse = [&] (juce::Component& on, juce::Point<int> at, int clicks, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at.toFloat(), left, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &on, &on, now, at.toFloat(), now, clicks, dragged);
    };

    const auto drag = [&] (juce::Component& on, juce::Point<int> from, int by)
    {
        on.mouseDown (mouse (on, from, 1, false));
        on.mouseDrag (mouse (on, from.translated (by / 2, 0), 1, true));
        on.mouseDrag (mouse (on, from.translated (by, 0), 1, true));
        on.mouseUp (mouse (on, from.translated (by, 0), 1, true));
    };

    SUBCASE ("the messages table: the address, and the values' boxes all alike")
    {
        ui::OscMessagesComponent::Actions actions;
        actions.widthOf = widthOf;
        actions.keepWidth = keepWidth;

        model::OscMessagesReading reading;
        reading.cueId = "CUE00001";

        model::OscMessageRow own;
        own.base = "/godot/cue/CUE00001/";
        own.address = "/wfs/input/1/position";
        own.value = "f:0 f:1";
        own.args = { { 'f', "0", true, {} }, { 'f', "1", true, {} } };
        reading.rows = { own };

        ui::OscMessagesComponent table (theme, actions);
        table.setSize (1100, 160);
        table.show (reading);

        REQUIRE (table.addressBox (0) != nullptr);
        REQUIRE (table.valueBox (0, 1) != nullptr);
        const auto address = table.addressBox (0)->getWidth();
        const auto value = table.valueBox (0, 0)->getWidth();
        const auto firstValue = table.valueBox (0, 0)->getX();

        //  The values one under another (§103): the second where the first is, a line down.
        REQUIRE (table.valueBox (0, 1) != nullptr);
        CHECK (table.valueBox (0, 1)->getX() == firstValue);
        CHECK (table.valueBox (0, 1)->getY() > table.valueBox (0, 0)->getBottom());

        //  An edge after the address and one after the values, however many a message has.
        CHECK (table.columnEdge (0) > 0);
        CHECK (table.columnEdge (1) > table.columnEdge (0));
        CHECK (table.columnEdge (2) < 0);

        //  The address's edge, fifty to the right: the address fifty wider, the values moved with it.
        drag (table, { table.columnEdge (0), 5 }, 50);
        CHECK (table.addressBox (0)->getWidth() == address + 50);
        CHECK (table.valueBox (0, 0)->getX() == firstValue + 50);
        CHECK (kept[ui::OscMessagesComponent::addressColumn] == 210 + 50);

        //  The values' edge, forty: every box forty wider, and the edge follows the hand.
        const auto valuesEdge = table.columnEdge (1);
        drag (table, { valuesEdge, 5 }, 40);
        CHECK (table.valueBox (0, 0)->getWidth() == value + 40);
        CHECK (table.valueBox (0, 1)->getWidth() == value + 40);
        CHECK (table.columnEdge (1) == valuesEdge + 40);
        CHECK (kept[ui::OscMessagesComponent::valueColumn] == 66 + 40);

        //  Below the head, the same place is a row's: no drag, nothing kept.
        const auto before = kept;
        drag (table, { table.columnEdge (0), 30 }, 50);
        CHECK (table.addressBox (0)->getWidth() == address + 50);
        CHECK (kept == before);

        //  Not narrower than an address with its arrow.
        drag (table, { table.columnEdge (0), 5 }, -1000);
        CHECK (kept[ui::OscMessagesComponent::addressColumn] == 80);
        drag (table, { table.columnEdge (0), 5 }, 180);

        //  Made again, as the foot makes it each time messages are shown: the widths kept.
        ui::OscMessagesComponent again (theme, actions);
        again.setSize (1100, 160);
        again.show (reading);
        REQUIRE (again.addressBox (0) != nullptr);
        CHECK (again.addressBox (0)->getWidth() == address + 50);
        CHECK (again.valueBox (0, 0)->getWidth() == value + 40);

        //  A double click on an edge: that column its own width again, and forgotten.
        again.mouseDoubleClick (mouse (again, { again.columnEdge (0), 5 }, 2, false));
        CHECK (again.addressBox (0)->getWidth() == address);
        CHECK (kept.count (ui::OscMessagesComponent::addressColumn) == 0u);
        CHECK (again.valueBox (0, 0)->getWidth() == value + 40);
    }

    SUBCASE ("the grid window: the parameters' column, and the channels' all alike")
    {
        std::vector<std::pair<std::string, std::string>> written;

        ui::OscGridWindow::Actions actions;
        actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
        actions.widthOf = widthOf;
        actions.keepWidth = keepWidth;

        const auto row = [] (const std::string& id, const std::string& address)
        {
            model::OscMessageRow made;
            made.id = id;
            made.base = id.empty() ? std::string ("/godot/cue/OSC00001/") : "/godot/message/" + id + "/";
            made.address = address;
            made.value = "f:1";
            made.args = { { 'f', "1", true, {} } };
            return made;
        };

        model::OscMessagesReading reading;
        reading.cueId = "OSC00001";
        reading.rows = { row ({}, "/wfs/input/1/positionX"), row ("MSG00001", "/wfs/input/2/positionX"),
                         row ("MSG00002", "/wfs/input/3/positionX") };

        ui::OscGridWindow window (theme, actions);
        window.show (reading, "Snapshot");
        auto& grid = window.gridViewForTest();

        const auto first = window.cellBoundsForTest (0, 0, 0);
        REQUIRE (first.getWidth() == 76);
        const auto head = first.getY() - first.getHeight() / 2;     // the head row, just above the first

        //  The rule after the parameters, thirty to the right.
        drag (grid, { first.getX(), head }, 30);
        CHECK (window.cellBoundsForTest (0, 0, 0).getX() == first.getX() + 30);
        CHECK (kept[ui::OscGridWindow::parameterColumn] == 190 + 30);

        //  The rule after the third channel, thirty: ten more each.
        drag (grid, { window.cellBoundsForTest (0, 0, 2).getRight(), head }, 30);
        CHECK (window.cellBoundsForTest (0, 0, 0).getWidth() == 76 + 10);
        CHECK (window.cellBoundsForTest (0, 0, 2).getWidth() == 76 + 10);
        CHECK (kept[ui::OscGridWindow::channelColumn] == 76 + 10);

        //  Inside the rows a rule is not taken: a drag there moves nothing.
        const auto inside = window.cellBoundsForTest (0, 0, 1);
        drag (grid, { inside.getX(), inside.getCentreY() }, 30);
        CHECK (window.cellBoundsForTest (0, 0, 0).getWidth() == 76 + 10);

        //  A cell still opens and writes.
        CHECK (window.typeIntoCellForTest (0, 0, 1, "2"));
        REQUIRE (written.size() == 1u);
        CHECK (written[0].first == "/godot/message/MSG00001/value");

        //  A window made again takes the widths kept; a double click on the first rule puts the parameters back.
        ui::OscGridWindow again (theme, actions);
        again.show (reading, "Snapshot");
        CHECK (again.cellBoundsForTest (0, 0, 0).getX() == 190 + 30);
        CHECK (again.cellBoundsForTest (0, 0, 0).getWidth() == 76 + 10);

        auto& againGrid = again.gridViewForTest();
        againGrid.mouseDoubleClick (mouse (againGrid, { again.cellBoundsForTest (0, 0, 0).getX(), head }, 2, false));
        CHECK (again.cellBoundsForTest (0, 0, 0).getX() == 190);
        CHECK (kept.count (ui::OscGridWindow::parameterColumn) == 0u);
    }
}

TEST_CASE ("network monitor: opening listens, shutting stops, and the filters choose the lines")
{
    /*  The author, 2026-09-30: a network monitor "similar to the one in
        WFS-DIY", reached from the Show menu. The engine keeps nothing while
        nobody watches, so what is asserted first is that the window switches
        the listening on and off; then that lines arrive and filter. */
    std::vector<bool> heard;

    ui::NetworkMonitorWindow::Actions actions;
    actions.listen = [&heard] (bool on) { heard.push_back (on); };

    ui::NetworkMonitorWindow window (model::Theme {}, actions);

    window.open();
    REQUIRE_FALSE (heard.empty());
    CHECK (heard.back());
    CHECK (window.listening());

    const auto midi = [] (wfg::monitor::Direction direction, std::uint8_t status)
    {
        wfg::monitor::Capture capture;
        capture.wallMicros = 1'000'000;
        capture.direction = direction;
        capture.medium = wfg::monitor::Medium::midi;
        capture.road = wfg::monitor::Road::midi;
        capture.size = 3;
        capture.fullSize = 3;
        capture.bytes[0] = status;
        capture.bytes[1] = 60;
        capture.bytes[2] = 100;
        return capture;
    };

    window.add ({ midi (wfg::monitor::Direction::in, 0x90), midi (wfg::monitor::Direction::out, 0xB0),
                  midi (wfg::monitor::Direction::in, 0x80) }, 0);

    CHECK (window.lineCount() == 3u);
    CHECK (window.shownCount() == 3u);
    CHECK (window.shownRow (0).address == "note on");

    model::TrafficFilter onlyOut;
    onlyOut.in = false;
    window.setFilter (onlyOut);
    REQUIRE (window.shownCount() == 1u);
    CHECK (window.shownRow (0).address == "control change");

    /*  WITH WFG_SNAPSHOT_DIR SET, a picture of it with some OSC beside the
        MIDI, every filter open, to be looked at. */
    const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {});

    if (dir.isNotEmpty())
    {
        window.setFilter ({});

        const auto osc = [] (wfg::monitor::Direction direction, wfg::monitor::Road road,
                             std::string_view peer, const wfg::osc::Packet& packet)
        {
            std::string error;
            const auto bytes = wfg::osc::encode (packet, error).value_or (std::vector<std::uint8_t> {});

            wfg::monitor::Capture capture;
            capture.wallMicros = 1'759'230'000'000'000;
            capture.direction = direction;
            capture.road = road;
            capture.size = static_cast<std::uint16_t> (bytes.size());
            capture.fullSize = static_cast<std::uint32_t> (bytes.size());
            capture.peerLength = static_cast<std::uint8_t> (peer.size());
            std::copy (peer.begin(), peer.end(), capture.peer);
            std::copy (bytes.begin(), bytes.end(), capture.bytes);
            return capture;
        };

        window.add ({ osc (wfg::monitor::Direction::out, wfg::monitor::Road::udp, "192.168.1.20:9000",
                           wfg::osc::Packet::message ("/desk/fader/1", { wfg::osc::Value::float32 (0.75f) })),
                      osc (wfg::monitor::Direction::in, wfg::monitor::Road::udp, "192.168.1.20:9000",
                           wfg::osc::Packet::message ("/godot/cmd/go")),
                      osc (wfg::monitor::Direction::out, wfg::monitor::Road::page, "127.0.0.1:51234",
                           wfg::osc::Packet::message ("/godot/transport/standby", { wfg::osc::Value::string ("P4MED003") })) }, 3);

        window.setSize (1180, 420);
        const auto picture = window.createComponentSnapshot (window.getLocalBounds());
        const auto file = juce::File (dir).getChildFile ("network-monitor.png");
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream out (file);
        juce::PNGImageFormat().writeImageToStream (picture, out);
    }

    //  Shut, it stops the engine recording and keeps its lines.
    const auto keptBefore = window.lineCount();
    window.closeButtonPressed();
    CHECK_FALSE (heard.back());
    CHECK_FALSE (window.listening());
    CHECK (window.lineCount() == keptBefore);
}

//==============================================================================
/*  DOH! ON THE TRANSPORT (PRD §3.32; the author, 2026-09-30, D1): its own
    button, to the left of PANIC on GO's row, and its own key, F9 - one press
    however long it is held. Both failed before D1: there was no such button,
    and nothing answered F9.

    AND APART FROM PANIC (the author, 2026-10-02, K7: more padding between the
    two "to avoid a total disaster"): a row's height of air between them, where
    D1 left four pixels - wider than GO's own air, at the widest window and at
    the narrowest one the main window allows (640). Failed before K7: the gap
    was 4. */
TEST_CASE ("transport: Doh! sits left of PANIC on GO's row with a row of air between them, and a click is a Doh! and nothing else")
{
    auto goes = 0, panics = 0, dohs = 0;

    ui::TransportComponent::Actions actions;
    actions.go = [&goes] { ++goes; };
    actions.panic = [&panics] { ++panics; };
    actions.doh = [&dohs] { ++dohs; };

    const model::Theme theme;
    const auto row = juce::roundToInt (theme.row * theme.type);

    ui::TransportComponent transport (theme, actions);

    juce::TextButton* go = nullptr;
    juce::TextButton* panic = nullptr;
    juce::TextButton* doh = nullptr;

    for (auto* child : transport.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getButtonText() == "GO")                 go = button;
            if (button->getButtonText() == "PANIC")              panic = button;
            if (button->getButtonText().startsWith ("Doh!"))     doh = button;
        }

    REQUIRE (go != nullptr);
    REQUIRE (panic != nullptr);
    REQUIRE (doh != nullptr);

    for (const auto width : { 1200, 640 })
    {
        INFO ("width " << width);
        transport.setSize (width, transport.preferredHeight());

        const auto g = go->getBounds();
        const auto d = doh->getBounds();
        const auto p = panic->getBounds();

        CHECK (d.getY() == p.getY());
        CHECK (d.getHeight() == p.getHeight());
        CHECK (d.getWidth() > row);
        CHECK (p.getWidth() > row);
        CHECK (d.getRight() <= p.getX());
        CHECK (d.getX() > g.getRight());
        CHECK (p.getRight() <= width);

        /*  THE GAP: at least a row, and wider than the air between GO and what
            stands beside it, the widest any other button on the row is given. */
        const auto gapPixels = p.getX() - d.getRight();
        CHECK (gapPixels >= row);
        CHECK (gapPixels > row / 2 + 4);

        //  Nothing in the gap between them.
        const juce::Rectangle<int> gap { d.getRight(), d.getY(), gapPixels, d.getHeight() };

        for (auto* child : transport.getChildren())
            if (child != doh && child != panic && child->isVisible() && ! gap.isEmpty())
                CHECK_FALSE (child->getBounds().intersects (gap));
    }

    doh->onClick();
    CHECK (dohs == 1);
    CHECK (goes == 0);
    CHECK (panics == 0);
}

/*  DOH! IN ITS OWN COLOUR WHILE IT CAN ACT, FADING AS ITS WINDOW RUNS OUT
    (the author, 2026-10-02: "I would display the button in a distinctive colour
    and fade out when the Doh! timer is over"; K7). The theme's `doh` while the
    window is open, part way to the idle grey while it fades, the idle grey and
    no click once it is over - and the state said by more than the colour
    (§4.8): disabled when over, the cue named and the seconds left in the
    tooltip while open. Read off a reading, so off the engine's tick. Failed
    before K7: the button wore the standby's amber whatever the window said, and
    was never disabled. */
TEST_CASE ("transport: Doh! wears its own colour while the window is open, fades, and is disabled once it is over")
{
    auto dohs = 0;

    ui::TransportComponent::Actions actions;
    actions.doh = [&dohs] { ++dohs; };

    const model::Theme theme;
    ui::TransportComponent transport (theme, actions);
    transport.setSize (1200, transport.preferredHeight());

    juce::TextButton* doh = nullptr;

    for (auto* child : transport.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
            if (button->getButtonText().startsWith ("Doh!"))
                doh = button;

    REQUIRE (doh != nullptr);

    const auto own = juce::Colour (theme.colour ("doh"));
    const auto idle = juce::Colour (theme.colour ("go-idle"));
    const auto colour = [doh] { return doh->findColour (juce::TextButton::buttonColourId); };

    //  Nothing to take back yet: idle, and no click.
    model::TransportReading reading;
    reading.tick = "900";
    reading.dohWindow = "10";
    transport.show (reading);
    CHECK_FALSE (doh->isEnabled());
    CHECK (colour() == idle);

    //  A GO on cue 12 at tick 1000: open, in its own colour, the seconds said.
    reading.doh = "7K2QM9X4 B3N8R5TW 1000";
    reading.dohCue = "12";
    reading.tick = "1100";
    transport.show (reading);
    CHECK (doh->isEnabled());
    CHECK (doh->getButtonText() == "Doh! 12");
    CHECK (colour() == own);
    CHECK (doh->getTooltip().contains ("8 s left"));

    //  Half way through the fade: still a Doh!, its colour half way to the grey.
    reading.tick = "1450";
    transport.show (reading);
    CHECK (doh->isEnabled());
    CHECK (colour() == own.interpolatedWith (idle, 0.5f));
    CHECK (colour() != own);
    CHECK (colour() != idle);

    //  Over: the idle grey, no click, the cue no longer named.
    reading.tick = "1500";
    transport.show (reading);
    CHECK_FALSE (doh->isEnabled());
    CHECK (colour() == idle);
    CHECK (doh->getButtonText() == "Doh!");
    CHECK_FALSE (doh->getTooltip().contains ("s left"));
}

TEST_CASE ("transport: F9 held sends one Doh!, through the Shell as the window delivers keys")
{
    auto dohs = 0;

    ui::TransportComponent::Actions actions;
    actions.doh = [&dohs] { ++dohs; };

    ui::Shell shell (model::Theme {}, actions, {}, {}, {}, {}, {}, {}, {});

    //  The keyboard's stand-in: the latch asks it, as it asks the real one (KeyOnce).
    juce::SharedResourcePointer<ui::KeyOnce> latch;
    auto down = true;
    latch->isDown = [&down] (int) { return down; };

    struct PutBack
    {
        ui::KeyOnce& once;
        ~PutBack() { once.isDown = nullptr; once.look(); }
    } putBack { *latch };

    //  Held: the key repeats, and one Doh! goes.
    CHECK (shell.keyPressed (juce::KeyPress (juce::KeyPress::F9Key)));
    CHECK (shell.keyPressed (juce::KeyPress (juce::KeyPress::F9Key)));
    CHECK (dohs == 1);

    //  Let go, and pressed again: a second.
    down = false;
    shell.keyStateChanged (false);
    down = true;
    CHECK (shell.keyPressed (juce::KeyPress (juce::KeyPress::F9Key)));
    CHECK (dohs == 2);

    /*  LET GO SOMEWHERE ELSE: the release went to another window - a menu, a
        dialog, another application - and never reached the Shell. The latch is
        looked at again when the focus comes back, F9 up by then, so the next
        press is not swallowed (the review, 2026-10-01). */
    down = false;
    shell.focusLost (juce::Component::focusChangedDirectly);
    shell.focusGained (juce::Component::focusChangedDirectly);
    down = true;
    CHECK (shell.keyPressed (juce::KeyPress (juce::KeyPress::F9Key)));
    CHECK (dohs == 3);
}

TEST_CASE ("transport: Space held is one GO whichever of the list and the strip takes it, and the press after it is let go is the next")
{
    /*  A49 (audit 2026-12-24; namespace draft §183). Space had no latch: every
        repeat of a held key was a GO, and the engine's debounce let one through
        each time it ran out. The keyboard here is a stand-in, so the test says
        when the key is down. */
    auto fromStrip = 0, fromList = 0;

    ui::TransportComponent::Actions strip;
    strip.go = [&fromStrip] { ++fromStrip; };

    ui::CueListComponent::Actions list;
    list.go = [&fromList] { ++fromList; };

    ui::Shell shell (model::Theme {}, strip, list, {}, {}, {}, {}, {}, {});

    juce::SharedResourcePointer<ui::KeyOnce> latch;
    auto down = false;
    latch->isDown = [&down] (int code) { return down && code == juce::KeyPress::spaceKey; };

    struct PutBack
    {
        ui::KeyOnce& once;
        ~PutBack() { once.isDown = nullptr; once.look(); }
    } putBack { *latch };

    const juce::KeyPress space { juce::KeyPress::spaceKey };

    //  Down, and repeating as a held key does: answered every time, one GO.
    down = true;
    CHECK (shell.keyPressed (space));
    CHECK (shell.keyPressed (space));
    CHECK (shell.keyPressed (space));
    CHECK (fromStrip + fromList == 1);

    //  The strip alone is asked while it is still held - the keys changed hands: still that one press.
    CHECK (shell.transport.keyPressed (space));
    CHECK (fromStrip + fromList == 1);

    //  Up, and the Shell is told: the next press is a GO.
    down = false;
    shell.keyStateChanged (false);
    down = true;
    CHECK (shell.keyPressed (space));
    CHECK (fromStrip + fromList == 2);

    /*  UP WHERE NOBODY HERE WAS TOLD - over a text box, another window: the
        latch looks at the keyboard itself, so the next press is not
        swallowed. `look` is what its timer calls. */
    down = false;
    latch->look();
    down = true;
    CHECK (shell.keyPressed (space));
    CHECK (fromStrip + fromList == 3);

    //  And a press with no key down in this process - a plugin's window handing it on - is a press each time.
    down = false;
    latch->look();
    CHECK (shell.keyPressed (space));
    CHECK (shell.keyPressed (space));
    CHECK (fromStrip + fromList == 5);
}

TEST_CASE ("transport: F8 and F9 pressed from another window work every time, their release seen by nobody here (audit 2026-12-26, B70)")
{
    std::vector<bool> paused;
    auto dohs = 0;

    ui::TransportComponent::Actions strip;
    strip.pause = [&paused] (bool hold) { paused.push_back (hold); };
    strip.doh = [&dohs] { ++dohs; };

    ui::Shell shell (model::Theme {}, strip, {}, {}, {}, {}, {}, {}, {});

    juce::SharedResourcePointer<ui::KeyOnce> latch;
    auto down = 0;
    latch->isDown = [&down] (int code) { return down != 0 && code == down; };

    struct PutBack
    {
        ui::KeyOnce& once;
        ~PutBack() { once.isDown = nullptr; once.look(); }
    } putBack { *latch };

    for (int press = 1; press <= 3; ++press)
    {
        for (const auto key : { juce::KeyPress::F8Key, juce::KeyPress::F9Key })
        {
            //  Down, and repeating while it is held: one each.
            down = key;
            CHECK (shell.keyPressed (juce::KeyPress (key)));
            CHECK (shell.keyPressed (juce::KeyPress (key)));

            //  Up over the window in front: no `keyStateChanged` comes; the latch's own timer looks.
            down = 0;
            latch->look();
        }

        CHECK (paused.size() == static_cast<std::size_t> (press));
        CHECK (dohs == press);
    }
}

TEST_CASE ("transport: the save key asks for a save though the show has nothing unsaved, and nothing under the lock (proofread 2026-12-28, 09-window W1)")
{
    /*  What is typed in a box is in no reading yet: whether there is anything to
        write is the window's to say, which writes the box first. */
    auto saves = 0;
    ui::TransportComponent::Actions actions;
    actions.save = [&saves] { ++saves; };

    ui::TransportComponent transport (model::Theme {}, actions);
    const juce::KeyPress save { 's', juce::ModifierKeys::commandModifier, 0 };

    model::TransportReading reading;
    reading.locked = model::Flag::no;
    reading.dirty = model::Flag::no;
    transport.show (reading);
    CHECK (transport.keyPressed (save));
    CHECK (saves == 1);

    reading.dirty = model::Flag::yes;
    transport.show (reading);
    CHECK (transport.keyPressed (save));
    CHECK (saves == 2);

    //  Locked: the key is taken, and asks for nothing.
    reading.locked = model::Flag::yes;
    transport.show (reading);
    CHECK (transport.keyPressed (save));
    CHECK (saves == 2);
}

TEST_CASE ("show keys: a window that has not used the save key hands it to the main one, as Space is (proofread 2026-12-28, 09-window W10)")
{
    std::vector<juce::KeyPress> heard;
    auto& hook = ui::showKeys::mainWindow();
    const auto before = hook;
    hook = [&heard] (const juce::KeyPress& key) { heard.push_back (key); return true; };

    struct PutBack
    {
        ui::showKeys::Handler& where;
        ui::showKeys::Handler was;
        ~PutBack() { where = was; }
    } putBack { hook, before };

    const juce::KeyPress save { 's', juce::ModifierKeys::commandModifier, 0 };
    CHECK (ui::showKeys::pass (save));
    REQUIRE (heard.size() == 1u);
    CHECK (heard.front() == save);

    //  A letter typed, and Save as..., are not it.
    CHECK_FALSE (ui::showKeys::pass (juce::KeyPress ('s', juce::ModifierKeys(), 0)));
    CHECK_FALSE (ui::showKeys::pass (juce::KeyPress ('s', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)));
    CHECK (heard.size() == 1u);
}

TEST_CASE ("transport: two fingers of a hand on PANIC or on GO are one press, and one finger twice is two (proofread 2026-12-28, 09-window W3)")
{
    auto goes = 0, panics = 0;
    ui::TransportComponent::Actions actions;
    actions.go = [&goes] { ++goes; };
    actions.panic = [&panics] { ++panics; };

    ui::TransportComponent transport (model::Theme {}, actions);
    transport.setSize (1200, transport.preferredHeight());

    /*  JUCE'S OWN TOUCH SOURCES, which it makes at the first event of each: two
        fingers over a window never shown, which touch nothing. */
    juce::Component nowhere;
    nowhere.setSize (8, 8);
    nowhere.addToDesktop (0);
    REQUIRE (nowhere.getPeer() != nullptr);

    for (const auto index : { 0, 1 })
        nowhere.getPeer()->handleMouseEvent (juce::MouseInputSource::InputSourceType::touch, { 2.0f, 2.0f }, {}, 0.0f,
                                             juce::MouseInputSource::defaultOrientation, juce::Time::currentTimeMillis(), {}, index);

    nowhere.removeFromDesktop();

    std::vector<juce::MouseInputSource> fingers;

    for (const auto index : { 0, 1 })
        for (const auto& source : juce::Desktop::getInstance().getMouseSources())
            if (source.isTouch() && source.getIndex() == index)
                fingers.push_back (source);

    REQUIRE (fingers.size() == 2u);

    for (auto* child : transport.getChildren())
    {
        auto* button = dynamic_cast<juce::TextButton*> (child);

        if (button == nullptr || (button->getButtonText() != "PANIC" && button->getButtonText() != "GO"))
            continue;

        INFO (button->getButtonText().toStdString());
        auto& pressed = button->getButtonText() == "PANIC" ? panics : goes;
        juce::Component& on = *button;

        const auto middle = on.getLocalBounds().getCentre().toFloat();
        const auto off = middle + juce::Point<float> (0.0f, 5000.0f);

        const auto event = [&on, &fingers] (std::size_t finger, juce::Point<float> at)
        {
            const auto now = juce::Time::getCurrentTime();
            return juce::MouseEvent (fingers[finger], at, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                     juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, &on, &on,
                                     now, at, now, 1, false);
        };

        const auto lands = [&on, &event] (std::size_t finger, juce::Point<float> at)
        {
            on.mouseEnter (event (finger, at));
            on.mouseDown (event (finger, at));
        };

        const auto lifts = [&on, &event] (std::size_t finger, juce::Point<float> at)
        {
            on.mouseUp (event (finger, at));
            on.mouseExit (event (finger, at));
        };

        //  A slap: both land, the first lifts, the second moves by a pixel and lifts.
        lands (0, middle);
        lands (1, middle);
        lifts (0, middle);
        CHECK (pressed == 1);
        on.mouseDrag (event (1, middle + juce::Point<float> (1.0f, 0.0f)));
        lifts (1, middle + juce::Point<float> (1.0f, 0.0f));
        CHECK (pressed == 1);

        //  One finger twice, straight after: two presses, which on PANIC is Esc Esc.
        lands (0, middle);
        lifts (0, middle);
        lands (0, middle);
        lifts (0, middle);
        CHECK (pressed == 3);

        //  The first of two slid off before it lifted: the other makes the press, and it is not lost.
        lands (0, middle);
        lands (1, middle);
        on.mouseDrag (event (0, off));
        lifts (0, off);
        lifts (1, middle);
        CHECK (pressed == 4);

        //  And both slid off it are none.
        lands (0, middle);
        lands (1, middle);
        on.mouseDrag (event (0, off));
        on.mouseDrag (event (1, off));
        lifts (0, off);
        lifts (1, off);
        CHECK (pressed == 4);
    }

    CHECK (goes == 4);
    CHECK (panics == 4);
}

/*  PAUSE / PLAY ON THE TRANSPORT (PRD §3.34; the author, 2026-10-25: "Next to
    Doh, can we add a pause button to hold all actions until toggled back to
    play?"): its own button, left of Doh! on GO's row and never in the air
    before PANIC, its word the state's - "Pause" while the show runs, "Play"
    while it is held, the transport line saying "Paused" in words (§4.8) - and a
    click sends what the word says. Failed before: there was no such button. */
TEST_CASE ("transport: Pause / Play sits left of Doh! on GO's row, says the state in its word and on the line, and a click sends what it says")
{
    std::vector<bool> pressed;

    ui::TransportComponent::Actions actions;
    actions.pause = [&pressed] (bool hold) { pressed.push_back (hold); };

    const model::Theme theme;
    ui::TransportComponent transport (theme, actions);

    juce::TextButton* pause = nullptr;
    juce::TextButton* doh = nullptr;
    juce::TextButton* go = nullptr;

    for (auto* child : transport.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*> (child))
        {
            if (button->getButtonText() == "Pause")              pause = button;
            if (button->getButtonText().startsWith ("Doh!"))     doh = button;
            if (button->getButtonText() == "GO")                 go = button;
        }

    REQUIRE (pause != nullptr);
    REQUIRE (doh != nullptr);
    REQUIRE (go != nullptr);

    for (const auto width : { 1200, 640 })
    {
        INFO ("width " << width);
        transport.setSize (width, transport.preferredHeight());

        const auto p = pause->getBounds();
        const auto d = doh->getBounds();

        CHECK (p.getY() == d.getY());
        CHECK (p.getHeight() == d.getHeight());
        CHECK (p.getWidth() == d.getWidth());
        CHECK (p.getRight() < d.getX());
        CHECK (p.getX() > go->getBounds().getRight());
    }

    pause->onClick();

    model::TransportReading reading;
    reading.status = "running";
    reading.paused = model::Flag::yes;
    transport.show (reading);

    CHECK (pause->getButtonText() == "Play");
    CHECK (pause->getTooltip().contains ("F8"));

    pause->onClick();
    CHECK (pressed == std::vector<bool> { true, false });

    //  The line says it in words.
    CHECK (reading.errorLine() == "Paused - press Play (F8) to go on");
    CHECK (reading.goLine() == "paused");

    reading.paused = model::Flag::no;
    transport.show (reading);
    CHECK (pause->getButtonText() == "Pause");
}

TEST_CASE ("transport: F8 held sends one Pause, through the Shell as the window delivers keys")
{
    std::vector<bool> pressed;

    ui::TransportComponent::Actions actions;
    actions.pause = [&pressed] (bool hold) { pressed.push_back (hold); };

    ui::Shell shell (model::Theme {}, actions, {}, {}, {}, {}, {}, {}, {});

    //  The keyboard's stand-in: the latch asks it, as it asks the real one (KeyOnce).
    juce::SharedResourcePointer<ui::KeyOnce> latch;
    auto down = true;
    latch->isDown = [&down] (int) { return down; };

    struct PutBack
    {
        ui::KeyOnce& once;
        ~PutBack() { once.isDown = nullptr; once.look(); }
    } putBack { *latch };

    CHECK (shell.keyPressed (juce::KeyPress (juce::KeyPress::F8Key)));
    CHECK (shell.keyPressed (juce::KeyPress (juce::KeyPress::F8Key)));
    CHECK (pressed == std::vector<bool> { true });

    down = false;
    shell.keyStateChanged (false);
    down = true;
    CHECK (shell.keyPressed (juce::KeyPress (juce::KeyPress::F8Key)));
    CHECK (pressed.size() == 2u);
}

/*  THE DOH NOTICE ON THE TRANSPORT'S LINE (2026-10-03, Doh! D4, namespace draft
    §24.14): the last Doh's report, shown in front of the line ONCE, when it
    arrives - another sentence put there since keeps it, until the next report
    - its whole text one hover away, and a refusal newer than the report takes
    the line back. Failed before D4: nothing showed the report. */
TEST_CASE ("transport: the Doh notice is shown once when the report arrives, whole on hover, and a newer refusal takes the line")
{
    const model::Theme theme;
    ui::TransportComponent transport (theme, ui::TransportComponent::Actions {});
    transport.setSize (1200, transport.preferredHeight());

    //  The visible sentence on the top line - the notice, or the error behind it.
    const auto shown = [&transport] () -> juce::Label*
    {
        juce::Label* found = nullptr;

        for (auto* child : transport.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child))
                if (label->isVisible() && (label->getText().startsWith ("Doh!") || label->getText().contains ("refused")
                                             || label->getText() == "Esc now"))
                    found = label;

        return found;
    };

    model::TransportReading reading;
    reading.tick = "1100";
    reading.listId = "7K2QM9X4";
    reading.listName = "Show";
    reading.status = "running";
    transport.show (reading);
    CHECK (shown() == nullptr);

    //  The report arrives: in front of the line, in words, whole on hover.
    reading.tick = "1201";
    reading.dohReport = "7K2QM9X4 1200 Lighting desk: Q12, Q13 - left to its operator, not sent again";
    reading.dohReportList = "Show";
    transport.show (reading);
    REQUIRE (shown() != nullptr);
    CHECK (shown()->getText() == "Doh!: Lighting desk: Q12, Q13 - left to its operator, not sent again");
    CHECK (shown()->getTooltip() == shown()->getText());

    //  Once: another sentence put there since is not pushed aside by the same report.
    transport.setNotice ("Esc now");
    reading.tick = "1250";
    transport.show (reading);
    REQUIRE (shown() != nullptr);
    CHECK (shown()->getText() == "Esc now");
    CHECK (shown()->getTooltip().isEmpty());

    //  A later report - a relaunch's - is shown again.
    reading.dohReport = "7K2QM9X4 1300 Scene: put back at 0:12";
    transport.show (reading);
    REQUIRE (shown() != nullptr);
    CHECK (shown()->getText() == "Doh!: Scene: put back at 0:12");

    //  A refusal newer than it: the error has the line.
    reading.lastError = "1350 31 window not-a-stop standby.set";
    transport.show (reading);
    REQUIRE (shown() != nullptr);
    CHECK (shown()->getText() == "standby.set refused: not-a-stop");
}

TEST_CASE ("transport: a refusal that comes after a notice is seen - the notice gives way to it")
{
    /*  A48 (audit 2026-12-24; namespace draft §184). A notice stands in front
        of the error line. Only the Doh! report gave way to a newer sentence;
        "1 cue copied" did not, so the refusal of the second of two quick GOs
        - or a write that failed - was said behind it and never seen. */
    const model::Theme theme;
    ui::TransportComponent transport (theme, ui::TransportComponent::Actions {});
    transport.setSize (1200, transport.preferredHeight());

    const auto labelSaying = [&transport] (const juce::String& words) -> juce::Label*
    {
        for (auto* child : transport.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child))
                if (label->getText().contains (words))
                    return label;

        return nullptr;
    };

    model::TransportReading reading;
    reading.tick = "1000";
    reading.status = "running";
    transport.show (reading);

    transport.setNotice ("1 cue copied");
    REQUIRE (labelSaying ("1 cue copied") != nullptr);
    CHECK (labelSaying ("1 cue copied")->isVisible());

    //  A reading that says nothing new leaves the notice where it is.
    reading.tick = "1050";
    transport.show (reading);
    REQUIRE (labelSaying ("1 cue copied") != nullptr);

    //  A refusal arrives: it is what the line shows, and the notice is gone.
    reading.tick = "1100";
    reading.lastError = "1100 31 window not-a-stop standby.set";
    transport.show (reading);

    CHECK (labelSaying ("1 cue copied") == nullptr);
    REQUIRE (labelSaying ("refused") != nullptr);
    CHECK (labelSaying ("refused")->isVisible());

    //  A notice set after it is the newer sentence again, and stands in front.
    transport.setNotice ("2 cues copied");
    REQUIRE (labelSaying ("2 cues copied") != nullptr);
    CHECK (labelSaying ("2 cues copied")->isVisible());

    //  And a write that fails takes the line from that one too.
    reading.tick = "1200";
    reading.writeError = "document.save at tick 1190: could not write show.xml";
    transport.show (reading);

    CHECK (labelSaying ("2 cues copied") == nullptr);
    REQUIRE (labelSaying ("write failed") != nullptr);
    CHECK (labelSaying ("write failed")->isVisible());
}

TEST_CASE ("shell: keys held for clips are let go of when the window loses the keyboard altogether")
{
    /*  A56 (audit 2026-12-24; namespace draft §184): the key's own let-go
        goes to whatever took the keys, and the keyboard still reads it down. */
    auto letGo = 0, asked = 0;

    ui::Shell shell (model::Theme {}, {}, {}, {}, {}, {}, {}, {}, {});
    shell.triggerKeysUp = [&asked] { ++asked; };
    shell.triggerKeysLetGo = [&letGo] { ++letGo; };

    //  Not on a screen, so nothing of it holds the keyboard: the loss is the window's.
    shell.focusLost (juce::Component::focusChangedDirectly);
    CHECK (letGo == 1);

    //  The keys coming back asks the keyboard, as before, and forces nothing.
    shell.focusGained (juce::Component::focusChangedDirectly);
    CHECK (letGo == 1);
    CHECK (asked == 1);
}

TEST_CASE ("transport: a refusal beside the show's name fades after a while and goes; the same one again is said afresh; a failed save stays")
{
    /*  The author, 2026-10-24: "Can the errors reported next to the session
        name fade out after a while. There are some that stay for a while and
        you can['t] tell what caused them or if they're stale." */
    const model::Theme theme;
    ui::TransportComponent transport (theme, ui::TransportComponent::Actions {});
    transport.setSize (1200, transport.preferredHeight());

    const auto line = [&transport] () -> juce::Label*
    {
        for (auto* child : transport.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child))
                if (label->getText().contains ("refused") || label->getText().startsWith ("write failed"))
                    return label;

        return nullptr;
    };

    model::TransportReading reading;
    reading.tick = "1100";
    reading.status = "running";
    reading.lastError = "1100 31 window not-a-stop standby.set";
    transport.show (reading);
    REQUIRE (line() != nullptr);
    auto* label = line();
    CHECK (label->getText() == "standby.set refused: not-a-stop");
    CHECK (label->getAlpha() == doctest::Approx (1.0));

    //  Whole for a while; the engine's next readings do not start it again.
    transport.ageErrorForTest (ui::TransportComponent::errorHoldMs - 1000);
    reading.tick = "1400";
    transport.show (reading);
    CHECK (label->getText() == "standby.set refused: not-a-stop");
    CHECK (label->getAlpha() == doctest::Approx (1.0));

    //  Then fading...
    transport.ageErrorForTest (1000 + ui::TransportComponent::errorFadeMs / 2);
    CHECK (label->getAlpha() > 0.2f);
    CHECK (label->getAlpha() < 0.8f);
    CHECK (label->getText() == "standby.set refused: not-a-stop");

    //  ...and gone, and still gone as the readings go on.
    transport.ageErrorForTest (ui::TransportComponent::errorFadeMs);
    CHECK (label->getText().isEmpty());
    CHECK (label->getTooltip().isEmpty());
    reading.tick = "1900";
    transport.show (reading);
    CHECK (label->getText().isEmpty());

    //  The same refusal again - a newer record - is said afresh.
    reading.lastError = "1950 40 window not-a-stop standby.set";
    transport.show (reading);
    CHECK (label->getText() == "standby.set refused: not-a-stop");
    CHECK (label->getAlpha() == doctest::Approx (1.0));

    //  A save that failed is not news but a state: it stays.
    reading.writeError = "disk full";
    transport.show (reading);
    CHECK (label->getText() == "write failed: disk full");
    transport.ageErrorForTest (ui::TransportComponent::errorHoldMs + ui::TransportComponent::errorFadeMs + 5000);
    reading.tick = "2600";
    transport.show (reading);
    CHECK (label->getText() == "write failed: disk full");
    CHECK (label->getAlpha() == doctest::Approx (1.0));
}

/*  THE DOH NOTICE GIVES WAY, AND FOLLOWS THE FOCUS (2026-10-03, D4's review):
    standing in front of the line, it hid every later sentence the line has
    besides a refusal - a write that failed, the audio gone - for as long as it
    stood; now any change of what the line says takes the line back from it.
    And its opening - "Doh! on <list>" - follows a focus moved, or a list
    renamed, while it is shown. Failed on 204ac69: the notice stood over both,
    and kept its old opening. */
TEST_CASE ("transport: the Doh notice gives way to any newer sentence on the line, and follows the focus while shown")
{
    const model::Theme theme;
    ui::TransportComponent transport (theme, ui::TransportComponent::Actions {});
    transport.setSize (1200, transport.preferredHeight());

    const auto visibleText = [&transport] (const juce::String& start) -> juce::String
    {
        for (auto* child : transport.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child))
                if (label->isVisible() && label->getText().startsWith (start))
                    return label->getText();

        return {};
    };

    model::TransportReading reading;
    reading.tick = "1201";
    reading.listId = "7K2QM9X4";
    reading.listName = "Show";
    reading.status = "running";
    reading.dohReport = "LQ4X8MZT 1200 Lighting desk: Q12 - left to its operator, not sent again";
    reading.dohReportList = "Act 2";
    transport.show (reading);
    CHECK (visibleText ("Doh!") == "Doh! on Act 2: Lighting desk: Q12 - left to its operator, not sent again");

    //  Renamed while shown: the opening follows.
    reading.dohReportList = "Second half";
    transport.show (reading);
    CHECK (visibleText ("Doh!") == "Doh! on Second half: Lighting desk: Q12 - left to its operator, not sent again");

    //  The focus moved onto the report's list: no list's name.
    reading.listId = "LQ4X8MZT";
    reading.listName = "Second half";
    transport.show (reading);
    CHECK (visibleText ("Doh!") == "Doh!: Lighting desk: Q12 - left to its operator, not sent again");

    SUBCASE ("a write that failed takes the line")
    {
        reading.writeError = "disk full";
        transport.show (reading);
        CHECK (visibleText ("Doh!").isEmpty());
        CHECK (visibleText ("write failed") == "write failed: disk full");
    }

    SUBCASE ("the audio gone takes the line")
    {
        reading.status = "noClock";
        transport.show (reading);
        CHECK (visibleText ("Doh!").isEmpty());
        CHECK (visibleText ("Audio disconnected").isNotEmpty());
    }
}

TEST_CASE ("transport: a long Doh report is cut on the row at a whole character, and whole on hover")
{
    /*  Doh! D4's review: the row is one line high, so a long report is cut
        there - by characters, never inside one, a lighting desk named "Éclairage"
        included - and the whole of it is the tooltip. A net: juce::String
        counts characters, and the cut was already safe on 204ac69. */
    const model::Theme theme;
    ui::TransportComponent transport (theme, ui::TransportComponent::Actions {});
    transport.setSize (1200, transport.preferredHeight());

    juce::String cues;

    for (int n = 0; n < 90; ++n)
        cues << (n == 0 ? "" : ", ") << "Q" << n;

    const auto desk = juce::String (juce::CharPointer_UTF8 ("\xc3\x89" "clairage \xc3\xa9t\xc3\xa9"));
    const auto sentence = desk + ": " + cues + " - left to its operator, not sent again";

    model::TransportReading reading;
    reading.tick = "1201";
    reading.listId = "7K2QM9X4";
    reading.listName = "Show";
    reading.status = "running";
    reading.dohReport = "7K2QM9X4 1200 " + sentence.toStdString();
    reading.dohReportList = "Show";
    transport.show (reading);

    juce::Label* notice = nullptr;

    for (auto* child : transport.getChildren())
        if (auto* label = dynamic_cast<juce::Label*> (child))
            if (label->isVisible() && label->getText().startsWith ("Doh!"))
                notice = label;

    REQUIRE (notice != nullptr);
    CHECK (notice->getText().length() == 303);
    CHECK (notice->getText().endsWith ("..."));
    CHECK (notice->getText().startsWith ("Doh!: " + desk));
    CHECK (notice->getTooltip() == "Doh!: " + sentence);
}

TEST_CASE ("import window: the named scenes that do something are ticked, and Import hands back the ticks")
{
    /*  Namespace draft §29, QS: a scene a tick box, the ones the host ticked
        ticked to start, one that does nothing listed and greyed; Import hands
        back what is ticked and the folder the show is made in - a new folder of
        the name typed, in the folder shown. */
    wfg::ImportScenes scenes;
    scenes.scenes = { { 0, "top d\xc3\xa9" "but spec", "MISE : Fader 1", true, true },
                      { 1, "", "", true, false },
                      { 2, "rien", "", false, false } };

    std::vector<int> handed;
    juce::File into;

    ui::ImportWindow::Actions actions;
    actions.import = [&] (const std::vector<int>& ticked, const juce::File& where, const std::vector<std::string>&,
                          const std::vector<wfg::ImportOutput>&)
    {
        handed = ticked;
        into = where;
    };

    const auto parent = juce::File::getSpecialLocation (juce::File::tempDirectory);
    ui::ImportWindow window (model::Theme {}, juce::StringArray { juce::String::fromUTF8 ("Lazzi r\xc3\xa9gie Pau") },
                             scenes, parent,
                             "Lazzi", actions);

    std::vector<juce::ToggleButton*> boxes;
    juce::TextButton* importButton = nullptr;

    std::function<void (juce::Component&)> find = [&] (juce::Component& component)
    {
        for (auto* child : component.getChildren())
        {
            if (auto* box = dynamic_cast<juce::ToggleButton*> (child))
                boxes.push_back (box);

            if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "Import")
                importButton = button;

            find (*child);
        }
    };

    find (window);

    REQUIRE (boxes.size() == 3u);
    CHECK (boxes[0]->getToggleState());
    CHECK_FALSE (boxes[1]->getToggleState());   // no name: not ticked to start
    CHECK (boxes[1]->isEnabled());
    CHECK_FALSE (boxes[2]->isEnabled());        // does nothing: listed, greyed
    CHECK (boxes[0]->getButtonText().startsWith ("1 "));

    /*  The unnamed scene ticked by hand comes back with the first. */
    boxes[1]->setToggleState (true, juce::dontSendNotification);
    REQUIRE (importButton != nullptr);
    REQUIRE (importButton->onClick != nullptr);
    importButton->onClick();

    CHECK (handed == std::vector<int> { 0, 1 });
    CHECK (into == parent.getChildFile ("Lazzi"));
}

TEST_CASE ("import window: Select all ticks every line that does something, Select none unticks them")
{
    /*  The author, 2026-12-04, with a set most of whose scenes have no name:
        "Can we add a 'select all' button on the import list?" All is every
        line that does something - the greyed one stays out - and the outputs
        are asked for once, not once a line. */
    wfg::ImportScenes scenes;
    scenes.scenes = { { 0, "mise", "", true, true },
                      { 1, "", "", true, false },
                      { 2, "", "", true, false },
                      { 3, "rien", "", false, false } };

    std::vector<int> handed;
    auto asked = 0;

    ui::ImportWindow::Actions actions;
    actions.import = [&] (const std::vector<int>& ticked, const juce::File&, const std::vector<std::string>&,
                          const std::vector<wfg::ImportOutput>&) { handed = ticked; };
    actions.findOutputs = [&] (const std::vector<int>&, const std::vector<std::string>&,
                               std::function<void (const wfg::ImportOutputs&)> answer)
    {
        ++asked;
        answer ({});
    };

    const model::Theme theme {};        // the window keeps it by reference, and reads it again when the outputs come back
    ui::ImportWindow window (theme, juce::StringArray { "2PF" }, scenes,
                             juce::File::getSpecialLocation (juce::File::tempDirectory), "2PF", actions);

    std::map<juce::String, juce::TextButton*> buttons;

    std::function<void (juce::Component&)> find = [&] (juce::Component& component)
    {
        for (auto* child : component.getChildren())
        {
            if (auto* button = dynamic_cast<juce::TextButton*> (child))
                buttons[button->getButtonText()] = button;

            find (*child);
        }
    };

    find (window);

    REQUIRE (buttons.count ("Select all") == 1u);
    REQUIRE (buttons.count ("Select none") == 1u);
    REQUIRE (buttons.count ("Import") == 1u);

    const auto before = asked;
    buttons["Select all"]->onClick();
    CHECK (asked == before + 1);
    buttons["Import"]->onClick();
    CHECK (handed == std::vector<int> { 0, 1, 2 });

    buttons["Select none"]->onClick();
    buttons["Import"]->onClick();
    CHECK (handed.empty());
}

TEST_CASE ("import window: a QLab workspace's files counted, the missing listed, a folder offered; a window given no file search has none of it (§100)")
{
    /*  The author, 2026-10-20: "Could we have a stage where we can point to a
        folder if there are missing files?" The window asks for the files as
        it opens, says how many were found, lists the rest, and offers a
        folder to look in - and Import hands back the folders added. */
    wfg::ImportScenes lists;
    lists.title = "Import QLab workspace";
    lists.scenes = { { 0, "Main Cue List", "593 cue(s)", true, true } };

    std::vector<std::vector<std::string>> asked;
    std::vector<std::string> foldersHanded { "something" };

    ui::ImportWindow::Actions actions;
    actions.import = [&] (const std::vector<int>&, const juce::File&, const std::vector<std::string>& folders,
                          const std::vector<wfg::ImportOutput>&)
    {
        foldersHanded = folders;
    };
    actions.findFiles = [&] (const std::vector<std::string>& folders, std::function<void (const wfg::ImportFiles&)> answer)
    {
        asked.push_back (folders);
        wfg::ImportFiles files;
        files.total = 25;
        files.missing = { "audio/ambiances_19.WAV", "audio/AmIHuman.wav" };
        answer (files);
    };

    const auto parent = juce::File::getSpecialLocation (juce::File::tempDirectory);
    ui::ImportWindow window (model::Theme {}, juce::StringArray { "LoveDoll_Siegen" }, lists, parent, "LoveDoll", actions);

    juce::TextButton* importButton = nullptr;
    juce::TextButton* addFolder = nullptr;
    juce::TextEditor* missing = nullptr;
    std::vector<juce::Label*> labels;

    std::function<void (juce::Component&)> find = [&] (juce::Component& component)
    {
        for (auto* child : component.getChildren())
        {
            if (auto* button = dynamic_cast<juce::TextButton*> (child))
            {
                if (button->getButtonText() == "Import")
                    importButton = button;
                else if (button->getButtonText() == "Add a folder to search...")
                    addFolder = button;
            }

            if (auto* editor = dynamic_cast<juce::TextEditor*> (child); editor != nullptr && editor->isReadOnly())
                missing = editor;

            if (auto* label = dynamic_cast<juce::Label*> (child))
                labels.push_back (label);

            find (*child);
        }
    };

    find (window);

    REQUIRE (asked.size() == 1u);
    CHECK (asked.front().empty());
    REQUIRE (addFolder != nullptr);
    CHECK (addFolder->isEnabled());

    CHECK (std::any_of (labels.begin(), labels.end(), [] (const juce::Label* label)
                        { return label->getText() == "2 of its 25 files were not found - imported, they play nothing:"; }));

    REQUIRE (missing != nullptr);
    CHECK (missing->isVisible());
    CHECK (missing->getText() == "audio/ambiances_19.WAV\naudio/AmIHuman.wav");

    REQUIRE (importButton != nullptr);
    importButton->onClick();
    CHECK (foldersHanded.empty());

    //  A Live set's window: no files asked, no folder offered.
    wfg::ImportScenes scenes;
    scenes.scenes = { { 0, "one", "", true, true } };
    ui::ImportWindow::Actions live;
    live.import = [] (const std::vector<int>&, const juce::File&, const std::vector<std::string>&,
                     const std::vector<wfg::ImportOutput>&) {};
    ui::ImportWindow liveWindow (model::Theme {}, juce::StringArray { "set" }, scenes, parent, "set", live);

    addFolder = nullptr;
    find (liveWindow);
    CHECK ((addFolder == nullptr || ! addFolder->isVisible()));
}

TEST_CASE ("import window: a Live set's files are counted and the missing listed too, in a set's words (namespace draft 163)")
{
    /*  The author, 2026-12-04, with a set that plays files of two other
        projects: "This other one is missing some files". The Files part a
        workspace's window has, given a set's search: the sentence says "set",
        the missing are listed, and Import hands back the folders added. */
    wfg::ImportScenes scenes;
    scenes.scenes = { { 0, "ELECTRIC", "", true, true } };

    std::vector<std::vector<std::string>> asked;

    ui::ImportWindow::Actions actions;
    actions.import = [] (const std::vector<int>&, const juce::File&, const std::vector<std::string>&,
                         const std::vector<wfg::ImportOutput>&) {};
    actions.findFiles = [&] (const std::vector<std::string>& folders, std::function<void (const wfg::ImportFiles&)> answer)
    {
        asked.push_back (folders);
        wfg::ImportFiles files;
        files.total = 3;
        files.missing = { "3 Court Circuit.wav" };
        answer (files);
    };

    const model::Theme theme {};
    ui::ImportWindow window (theme, juce::StringArray { "Sturbzep Angers" }, scenes,
                             juce::File::getSpecialLocation (juce::File::tempDirectory), "Sturbzep", actions);

    REQUIRE (asked.size() == 1u);
    CHECK (asked[0].empty());

    std::vector<juce::String> said;
    juce::TextEditor* list = nullptr;
    bool offered = false;

    std::function<void (juce::Component&)> find = [&] (juce::Component& component)
    {
        for (auto* child : component.getChildren())
        {
            if (auto* label = dynamic_cast<juce::Label*> (child))
                said.push_back (label->getText());

            if (auto* editor = dynamic_cast<juce::TextEditor*> (child); editor != nullptr && editor->isReadOnly())
                list = editor;

            if (auto* button = dynamic_cast<juce::TextButton*> (child))
                offered = offered || button->getButtonText() == "Add a folder to search...";

            find (*child);
        }
    };

    find (window);

    CHECK (offered);
    CHECK (std::find (said.begin(), said.end(), juce::String ("1 of its 3 files was not found - imported, they play nothing:"))
             != said.end());
    REQUIRE (list != nullptr);
    CHECK (list->isVisible());
    CHECK (list->getText().contains ("3 Court Circuit.wav"));
}

TEST_CASE ("import window: a QLab workspace's outputs listed with what each becomes and why, changed by hand, handed back (namespace draft 157)")
{
    /*  The author, 2026-12-01: outputs named after a processor are probably
        direct outs, a left and a right a stereo mix, a C a mono mix - "When
        importing it might be good to clarify this with the user." The window
        asks for the outputs as it opens, a row each with a menu, the doubtful
        marked (?) in words; Import hands back what the menus say. With
        WFG_SNAPSHOT_DIR set, import-outputs.png. */
    wfg::ImportScenes lists;
    lists.title = "Import QLab workspace";
    lists.scenes = { { 0, "Main Cue List", "12 cue(s)", true, true } };

    std::vector<std::vector<int>> asked;
    std::vector<wfg::ImportOutput> handed;

    ui::ImportWindow::Actions actions;
    actions.findOutputs = [&] (const std::vector<int>& ticked, const std::vector<std::string>&,
                               std::function<void (const wfg::ImportOutputs&)> answer)
    {
        asked.push_back (ticked);
        wfg::ImportOutputs found;
        found.outputs = { { "A", { 1, 2 }, true, "Face L / Face R", "a left and a right of one name", false },
                          { "A", { 3 }, true, "Face C", "C taken for Centre - it may be Cour, its Jardin not named", true },
                          { "A", { 5, 6 }, false, "WFS L / WFS R", "named after a processor (WFS), a left and a right", false } };
        answer (found);
    };
    actions.findFiles = [] (const std::vector<std::string>&, std::function<void (const wfg::ImportFiles&)> answer)
    {
        wfg::ImportFiles files;
        files.total = 12;
        answer (files);
    };
    actions.import = [&] (const std::vector<int>&, const juce::File&, const std::vector<std::string>&,
                          const std::vector<wfg::ImportOutput>& outputs) { handed = outputs; };

    const auto parent = juce::File::getSpecialLocation (juce::File::tempDirectory);
    const model::Theme theme {};        // the window keeps it by reference, and paints with it
    ui::ImportWindow window (theme, juce::StringArray { "Show" }, lists, parent, "Show", actions);

    REQUIRE (asked.size() == 1);
    CHECK (asked[0] == std::vector<int> { 0 });

    std::vector<juce::ComboBox*> menus;
    std::vector<juce::Label*> labels;
    juce::TextButton* importButton = nullptr;

    std::function<void (juce::Component&)> find = [&] (juce::Component& component)
    {
        for (auto* child : component.getChildren())
        {
            if (auto* menu = dynamic_cast<juce::ComboBox*> (child))
                menus.push_back (menu);

            if (auto* label = dynamic_cast<juce::Label*> (child))
                labels.push_back (label);

            if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "Import")
                importButton = button;

            find (*child);
        }
    };

    find (window);

    REQUIRE (menus.size() == 3u);
    CHECK (menus[0]->getText() == "Stereo mix");
    CHECK (menus[1]->getText() == "Mono mix");
    CHECK (menus[2]->getText() == "Stereo direct out");
    CHECK (std::any_of (labels.begin(), labels.end(), [] (const juce::Label* l) { return l->getText().startsWith ("(?) C taken"); }));
    CHECK (std::any_of (labels.begin(), labels.end(), [] (const juce::Label* l) { return l->getText().contains ("check the 1 marked (?)"); }));

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        auto* content = window.getContentComponent();
        REQUIRE (content != nullptr);
        juce::Image picture (juce::Image::ARGB, content->getWidth(), content->getHeight(), true);
        {
            juce::Graphics g (picture);
            content->paintEntireComponent (g, false);
        }
        const juce::File file { juce::File (dir).getChildFile ("import-outputs.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());
        CHECK (juce::PNGImageFormat().writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }

    //  The WFS pair split into two direct outs, Face C kept as it was offered.
    menus[2]->setSelectedItemIndex (3, juce::dontSendNotification);

    REQUIRE (importButton != nullptr);
    importButton->onClick();

    REQUIRE (handed.size() == 4u);
    CHECK (handed[0].outputs == std::vector<int> { 1, 2 });
    CHECK (handed[0].mix);
    CHECK (handed[1].outputs == std::vector<int> { 3 });
    CHECK (handed[1].mix);
    CHECK (handed[1].why.find ("Centre") != std::string::npos);
    CHECK (handed[2].outputs == std::vector<int> { 5 });
    CHECK_FALSE (handed[2].mix);
    CHECK (handed[2].why == "chosen at the import");
    CHECK (handed[3].outputs == std::vector<int> { 6 });
    CHECK_FALSE (handed[3].mix);
}

//==============================================================================
/*  AN OSC CUE'S MESSAGES, AS A TABLE (namespace draft 45, O.5): every gesture
    on it is the one write or command the model names - a value list rewritten
    whole, a curve made or taken off, a message added or the second made the
    cue's own. */
TEST_CASE ("osc messages: a value typed, a type changed, a curve and a message each send what the model names")
{
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::vector<std::pair<std::string, std::string>>> many;
    std::vector<std::string> said, removed, promoted;
    std::vector<std::pair<std::string, int>> curved;
    std::vector<std::tuple<std::string, std::string, std::string>> made;

    ui::OscMessagesComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value) { written.emplace_back (address, value); };
    actions.setMany = [&] (const std::vector<std::pair<std::string, std::string>>& writes) { many.push_back (writes); };
    actions.createMessage = [&] (const std::string& cue, const std::string& address, const std::string& value)
    { made.emplace_back (cue, address, value); };
    actions.promoteMessage = [&] (const std::string& id) { promoted.push_back (id); };
    actions.createCurve = [&] (const std::string& parent, int arg) { curved.emplace_back (parent, arg); };
    actions.removeObject = [&] (const std::string& id) { removed.push_back (id); };
    actions.say = [&] (const juce::String& sentence) { said.push_back (sentence.toStdString()); };

    model::OscMessagesReading reading;
    reading.cueId = "CUE00001";

    model::OscMessageRow own;
    own.base = "/godot/cue/CUE00001/";
    own.address = "/wfs/source/1/gain";
    own.value = "f:0.5 i:2";
    own.args = { { 'f', "0.5", true, {} }, { 'i', "2", true, {} } };

    model::OscMessageRow further;
    further.id = "M3SS4G01";
    further.base = "/godot/message/M3SS4G01/";
    further.address = "/wfs/source/2/xyz";
    further.value = "f:1 f:2 f:3";
    further.args = { { 'f', "1", true, {} }, { 'f', "2", true, {} }, { 'f', "3", true, "C0RVE001" } };

    reading.rows = { own, further };

    ui::OscMessagesComponent table (model::Theme {}, actions);
    table.setSize (1100, 160);
    table.show (reading);

    {
        juce::Image picture (juce::Image::ARGB, 1100, 160, true);
        juce::Graphics g (picture);
        table.paintEntireComponent (g, false);
    }

    SUBCASE ("a value typed rewrites the list, and one that cannot be the type is put back")
    {
        REQUIRE (table.valueBox (0, 0) != nullptr);
        table.valueBox (0, 0)->setText ("0.75", juce::sendNotificationSync);
        REQUIRE (written.size() == 1u);
        CHECK (written.front() == std::pair<std::string, std::string> { "/godot/cue/CUE00001/value", "f:0.75 i:2" });

        table.valueBox (0, 1)->setText ("2.5", juce::sendNotificationSync);
        CHECK (written.size() == 1u);
        CHECK (table.valueBox (0, 1)->getText() == "2");
        CHECK_FALSE (said.empty());
    }

    SUBCASE ("a type changed keeps what the value said")
    {
        REQUIRE (table.typeMenu (0, 1) != nullptr);
        table.typeMenu (0, 1)->setSelectedId (1, juce::sendNotificationSync);    // float
        REQUIRE (written.size() == 1u);
        CHECK (written.front().second == "f:0.5 f:2");
    }

    SUBCASE ("a curve is put on a number, and taken off")
    {
        table.curveSwitch (0, 0)->onClick();
        REQUIRE (curved.size() == 1u);
        CHECK (curved.front() == std::pair<std::string, int> { "CUE00001", 0 });

        table.curveSwitch (1, 2)->onClick();
        REQUIRE (removed.size() == 1u);
        CHECK (removed.front() == "C0RVE001");
    }

    SUBCASE ("a value with a curve after it is taken away with the curve moved down one")
    {
        //  The value carrying the curve cannot go until the curve does.
        CHECK_FALSE (table.removeValue (1, 2)->isEnabled());

        table.removeValue (1, 0)->onClick();
        REQUIRE (many.size() == 1u);
        CHECK (many.front() == std::vector<std::pair<std::string, std::string>> {
                                   { "/godot/message/M3SS4G01/value", "f:2 f:3" },
                                   { "/godot/curve/C0RVE001/arg", "1" } });
    }

    SUBCASE ("a message is added after the last, and the first taken away makes the second the cue's own")
    {
        table.addMessage()->onClick();
        REQUIRE (made.size() == 1u);
        CHECK (made.front() == std::make_tuple (std::string ("CUE00001"), std::string ("/wfs/source/2/xyz"),
                                                std::string ("f:1 f:2 f:3")));

        table.removeMessage (0)->onClick();
        REQUIRE (promoted.size() == 1u);
        CHECK (promoted.front() == "M3SS4G01");

        table.removeMessage (1)->onClick();
        REQUIRE (removed.size() == 1u);
        CHECK (removed.front() == "M3SS4G01");
    }

    SUBCASE ("locked, nothing can be pressed")
    {
        reading.locked = true;
        table.show (reading);

        CHECK_FALSE (table.addMessage()->isEnabled());
        CHECK_FALSE (table.addValue (0)->isEnabled());
        CHECK_FALSE (table.curveSwitch (0, 0)->isEnabled());
        CHECK_FALSE (table.typeMenu (0, 0)->isEnabled());
    }
}

//==============================================================================
/*  AN OSC CUE'S CURVES, EDITED (namespace draft 45, O.7): the level lane's
    gestures on the cue's own time - a point dragged and written once when the
    hand lets go, one added with a double click on the line and taken away with
    one on it, typed in the head's boxes, the ruler moving a playing cue's clock -
    each a whole curve, held to the judge's rules. */
TEST_CASE ("curve lane: a point dragged, added, taken away and typed each write the whole curve once")
{
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::pair<std::string, double>> sought;

    ui::CurveLaneComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value) { written.emplace_back (address, value); };
    actions.seek = [&] (const std::string& run, double seconds) { sought.emplace_back (run, seconds); };

    ui::CurveLaneComponent lane (model::Theme {}, actions);
    lane.setSize (800, 220);

    model::OscCurvesReading reading;
    reading.cueId = "CUE00001";
    reading.duration = 4.0;
    reading.drawn = 4.0;

    model::CurveView x;
    x.id = "C0RVE001";
    x.parentId = "CUE00001";
    x.label = "positionX";
    x.points = { { 0.0, 0.0 }, { 2.0, 5.0 }, { 4.0, 0.0 } };
    x.axis = { -10.0, 10.0, true };

    model::CurveView y = x;
    y.id = "C0RVE002";
    y.label = "positionY";
    y.points = { { 0.0, 1.0 } };

    reading.curves = { x, y };
    lane.show (reading, false, 0.0, {});

    {
        juce::Image picture (juce::Image::ARGB, 800, 220, true);
        juce::Graphics g (picture);
        lane.paintEntireComponent (g, false);
    }

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };

    const auto mouse = [&] (juce::Point<int> at, int clicks, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        const auto where = at.toFloat();
        return juce::MouseEvent (source, where, left, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &lane, &lane, now, where, now, clicks, dragged);
    };

    const auto judged = [] (const std::string& text)
    {
        const auto curve = wfg::doc::readLane (text, wfg::doc::LaneRange { -10.0, 10.0 });
        CHECK (curve.problem.empty());
        return curve.points;
    };

    SUBCASE ("a drag writes once, when the hand lets go, held between its neighbours")
    {
        const auto from = lane.pointPosition (1);
        lane.mouseDown (mouse (from, 1, false));
        lane.mouseDrag (mouse (lane.positionAt (2.5, 8.0), 1, true));
        lane.mouseDrag (mouse (lane.positionAt (3.0, 9.0), 1, true));
        CHECK (written.empty());

        lane.mouseUp (mouse (lane.positionAt (3.0, 9.0), 1, true));
        REQUIRE (written.size() == 1u);
        CHECK (written.front().first == "/godot/curve/C0RVE001/points");

        const auto points = judged (written.front().second);
        REQUIRE (points.size() == 3u);
        CHECK (points[1].seconds == doctest::Approx (3.0).epsilon (0.02));
        CHECK (points[1].levelDb == doctest::Approx (9.0).epsilon (0.03));
    }

    SUBCASE ("a double click on the line adds a point on it, and one on a point takes it away")
    {
        lane.mouseDoubleClick (mouse (lane.positionAt (1.0, 2.5), 2, false));
        REQUIRE (written.size() == 1u);
        CHECK (judged (written.back().second).size() == 4u);

        lane.show (reading, false, 0.0, {});
        lane.mouseDoubleClick (mouse (lane.pointPosition (2), 2, false));
        REQUIRE (written.size() == 2u);
        CHECK (judged (written.back().second).size() == 2u);
    }

    SUBCASE ("a picked point typed")
    {
        lane.mouseDown (mouse (lane.pointPosition (1), 1, false));
        lane.mouseUp (mouse (lane.pointPosition (1), 1, false));
        CHECK (written.empty());
        CHECK (lane.pointAtBox().getText() == "2");

        lane.pointValueBox().setText ("-3.5", juce::sendNotificationSync);
        REQUIRE (written.size() == 1u);
        CHECK (judged (written.back().second)[1].levelDb == doctest::Approx (-3.5));
    }

    SUBCASE ("the other curve is picked from the menu, and the ruler moves a playing cue's clock")
    {
        lane.pickCurve (1);
        CHECK (lane.pickedCurve() == 1u);

        lane.show (reading, true, 1.0, "RUN00001");
        lane.mouseDown (mouse ({ lane.positionAt (2.0, 0.0).x, lane.getHeight() - 6 }, 1, false));
        REQUIRE (sought.size() == 1u);
        CHECK (sought.front().first == "RUN00001");
        CHECK (sought.front().second == doctest::Approx (2.0).epsilon (0.05));
    }
}

TEST_CASE ("curve lane: the recorder arms the cue, starts a pass at the playhead and ends it; REC arms the picked curve")
{
    std::vector<std::string> said;

    ui::CurveLaneComponent::Actions actions;
    actions.arm = [&] (const std::string& cueId) { said.push_back ("arm " + cueId); };
    actions.free = [&] { said.push_back ("free"); };
    actions.rec = [&] (const std::string& curveId, bool on) { said.push_back ("rec " + curveId + (on ? " on" : " off")); };
    actions.record = [&] (double from) { said.push_back ("record " + juce::String (from, 1).toStdString()); };
    actions.stopPass = [&] { said.push_back ("stop"); };

    ui::CurveLaneComponent lane (model::Theme {}, actions);
    lane.setSize (800, 220);

    model::OscCurvesReading reading;
    reading.cueId = "CUE00001";
    reading.duration = 4.0;
    reading.drawn = 4.0;

    model::CurveView x;
    x.id = "C0RVE001";
    x.parentId = "CUE00001";
    x.label = "positionX";
    x.points = { { 0.0, 0.0 }, { 4.0, 4.0 } };
    x.axis = { -10.0, 10.0, true };
    reading.curves = { x };

    //  At rest the button says the recorder's name, and a click arms the cue.
    lane.show (reading, false, 0.0, {});
    CHECK (lane.recordButton().getButtonText() == juce::String (model::laneRecorderName));
    CHECK_FALSE (lane.freeArmingButton().isVisible());
    lane.recordButton().onClick();
    REQUIRE (said.size() == 1u);
    CHECK (said.back() == "arm CUE00001");

    //  REC on a cue nobody armed arms the cue first, then the curve.
    lane.curveRecButton().onClick();
    REQUIRE (said.size() == 3u);
    CHECK (said[1] == "arm CUE00001");
    CHECK (said[2] == "rec C0RVE001 on");

    //  Armed: a pass starts where the playhead is; REC again disarms.
    reading.armedHere = true;
    reading.curves[0].armed = true;
    lane.show (reading, true, 1.5, "RUN00001");
    CHECK (lane.curveRecButton().getToggleState());
    CHECK (lane.freeArmingButton().isVisible());
    lane.recordButton().onClick();
    CHECK (said.back() == "record 1.5");
    lane.curveRecButton().onClick();
    CHECK (said.back() == "rec C0RVE001 off");

    //  Recording: the button ends the pass, and the ride is drawn as a trail.
    reading.recording = true;
    reading.curves[0].ride = 2.0;
    lane.show (reading, true, 1.6, "RUN00001");
    reading.curves[0].ride = 2.5;
    lane.show (reading, true, 1.7, "RUN00001");
    CHECK_FALSE (lane.freeArmingButton().isVisible());

    const auto* trail = lane.trailOf ("C0RVE001");
    REQUIRE (trail != nullptr);
    REQUIRE (trail->size() == 2u);
    CHECK (trail->back().levelDb == doctest::Approx (2.5));

    {
        juce::Image picture (juce::Image::ARGB, 800, 220, true);
        juce::Graphics g (picture);
        lane.paintEntireComponent (g, false);
    }

    lane.recordButton().onClick();
    CHECK (said.back() == "stop");

    //  A pass begun again starts its trail afresh; the cross lets go of the cue.
    reading.recording = false;
    lane.show (reading, false, 0.0, {});
    lane.freeArmingButton().onClick();
    CHECK (said.back() == "free");

    reading.recording = true;
    lane.show (reading, true, 0.1, "RUN00002");
    REQUIRE (lane.trailOf ("C0RVE001") != nullptr);
    CHECK (lane.trailOf ("C0RVE001")->size() == 1u);
}

TEST_CASE ("curve lane: the picked curve's puck - its axis, speed and turn - each one node.set of its row")
{
    std::vector<std::pair<std::string, std::string>> written;

    ui::CurveLaneComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value) { written.emplace_back (address, value); };

    ui::CurveLaneComponent lane (model::Theme {}, actions);
    lane.setSize (900, 220);

    model::OscCurvesReading reading;
    reading.cueId = "CUE00001";
    reading.drawn = 4.0;

    model::CurveView x;
    x.id = "C0RVE001";
    x.parentId = "CUE00001";
    x.label = "positionX";
    x.puckAxis = "tx";
    x.puckSpeed = 2.0;
    reading.curves = { x };
    lane.show (reading, false, 0.0, {});

    CHECK (lane.puckAxisMenu().getText() == "tx");
    CHECK (lane.puckSpeedBox().getText() == "2");
    CHECK_FALSE (lane.puckInvertButton().getToggleState());

    lane.puckAxisMenu().setSelectedId (3, juce::sendNotificationSync);       // ty
    REQUIRE (written.size() == 1u);
    CHECK (written.back() == std::pair<std::string, std::string> { "/godot/curve/C0RVE001/axis", "ty" });

    lane.puckSpeedBox().setText ("0.5", juce::sendNotificationSync);
    REQUIRE (written.size() == 2u);
    CHECK (written.back() == std::pair<std::string, std::string> { "/godot/curve/C0RVE001/speed", "0.5" });

    //  A speed that is not a number is put back, and nothing written.
    lane.puckSpeedBox().setText ("fast", juce::sendNotificationSync);
    CHECK (written.size() == 2u);
    CHECK (lane.puckSpeedBox().getText() == "2");

    lane.puckInvertButton().onClick();
    REQUIRE (written.size() == 3u);
    CHECK (written.back() == std::pair<std::string, std::string> { "/godot/curve/C0RVE001/invert", "true" });

    //  On one row at its width; narrower, the puck's three take a row of their own rather than overlap.
    CHECK (lane.puckAxisMenu().getY() == lane.pointValueBox().getY());

    lane.setSize (600, 220);
    CHECK (lane.puckAxisMenu().getY() > lane.pointValueBox().getBottom());
    CHECK_FALSE (lane.puckInvertButton().getBounds().intersects (lane.pointValueBox().getBounds()));
    CHECK (lane.puckInvertButton().getRight() <= lane.getWidth());
}

TEST_CASE ("waveform: a movie's pictures stay inside their strip and end where the movie does (§47)")
{
    /*  The author, 2026-10-09: "The thumbnails on a resized time line tend to
        over flow on the loop/section list to the right." A picture is scaled to
        cover its slot in the movie's shape; drawn unclipped, the last ran on
        past the bar onto the range table. A movie of thirty seconds drawn over a
        file of sixty, its pictures pure red: nothing red right of the middle.
        With WFG_SNAPSHOT_DIR set, waveform-movie-strip.png as well. */
    ui::WaveformEditorComponent editor (model::Theme {}, {});
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 220);

    auto strip = std::make_shared<wfg::video::strip::MovieStrip>();
    strip->duration = 30.0;
    strip->width = 1920;
    strip->height = 1080;

    for (int n = 0; n < 4; ++n)
    {
        wfg::video::strip::Thumbnail picture;
        picture.seconds = 7.5 * n;
        picture.width = wfg::video::strip::thumbnailWidth;
        picture.height = 45;

        for (int pixel = 0; pixel < picture.width * picture.height; ++pixel)
            picture.rgb.insert (picture.rgb.end(), { 255, 0, 0 });

        strip->thumbnails.push_back (std::move (picture));
    }

    strip->cuts = { { 7.5, 0.5, false }, { 15.0, 0.4, true } };

    auto records = std::make_shared<wfg::audio::MediaRecords>();
    wfg::audio::MediaRecord record;
    record.seconds = 60.0;
    record.strip = strip;
    (*records)["movie.mov"] = record;

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "Movie";
    reading.cueKind = "video";
    reading.movie = true;
    reading.file = "movie.mov";
    reading.fileLength = 60.0;

    editor.show (reading, records);

    juce::Image canvas (juce::Image::RGB, 1000, 220, true, juce::SoftwareImageType());
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, false);
    }

    auto rightmostRed = -1;
    auto red = 0;

    for (int y = 0; y < canvas.getHeight(); ++y)
        for (int x = 0; x < canvas.getWidth(); ++x)
        {
            const auto colour = canvas.getPixelAt (x, y);

            if (colour.getRed() > 240 && colour.getGreen() < 20 && colour.getBlue() < 20)
            {
                ++red;
                rightmostRed = std::max (rightmostRed, x);
            }
        }

    INFO ("rightmost red pixel at " << rightmostRed);
    CHECK (red > 1000);                                  // the pictures were drawn
    CHECK (rightmostRed < (1000 - 360 - 12) / 2 + 2);    // and stop at the movie's end, mid-bar

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const juce::File file { juce::File (dir).getChildFile ("waveform-movie-strip.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (canvas, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("waveform: a movie's scene changes are shown or not, and the playhead and edges snap to them or not (§47.10)")
{
    /*  The author, 2026-10-10: "a toggle to show the scene changes and another
        toggle to snap the cursor to the scene changes markers". A movie of
        sixty seconds, a cut at 7.5 and a dissolve at 15, one range over 2 to
        12: a press in the ruler four pixels past the cut puts the head on it,
        Alt or either tick off leaves it where the hand is, the marks go when
        their tick does, and a sound has neither tick. With WFG_SNAPSHOT_DIR
        set, waveform-movie-cuts.png as well. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::WaveformEditorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value)
    { written.emplace_back (address, value); };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 220);

    auto strip = std::make_shared<wfg::video::strip::MovieStrip>();
    strip->duration = 60.0;
    strip->width = 1920;
    strip->height = 1080;

    for (int n = 0; n < 4; ++n)
    {
        wfg::video::strip::Thumbnail picture;
        picture.seconds = 15.0 * n;
        picture.width = wfg::video::strip::thumbnailWidth;
        picture.height = 45;

        for (int pixel = 0; pixel < picture.width * picture.height; ++pixel)
            picture.rgb.insert (picture.rgb.end(), { 40, static_cast<std::uint8_t> (60 * n), 90 });

        strip->thumbnails.push_back (std::move (picture));
    }

    strip->cuts = { { 7.5, 0.5, false }, { 15.0, 0.4, true } };

    auto records = std::make_shared<wfg::audio::MediaRecords>();
    wfg::audio::MediaRecord record;
    record.seconds = 60.0;
    record.strip = strip;
    (*records)["movie.mov"] = record;

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "Movie";
    reading.cueKind = "video";
    reading.movie = true;
    reading.file = "movie.mov";
    reading.fileLength = 60.0;

    model::RangeRow range;
    range.id = "RNG00001";
    range.in = 2.0;
    range.out = 12.0;
    reading.ranges = { range };

    editor.show (reading, records);

    auto& scenes = editor.sceneChangesButton();
    auto& snap = editor.snapButton();

    //  BOTH TICKS, ON, side by side at the right of the head row and clear of the range table.
    REQUIRE (scenes.isVisible());
    REQUIRE (snap.isVisible());
    CHECK (scenes.getToggleState());
    CHECK (snap.getToggleState());
    CHECK (snap.isEnabled());
    CHECK (scenes.getRight() <= snap.getX());
    CHECK (snap.getRight() <= 1000 - 360 - 12);
    CHECK (scenes.getY() < 40);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();

    const auto mouse = [&] (juce::Point<float> at, bool dragged, juce::ModifierKeys mods)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, mods, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now,
                                 1, dragged);
    };

    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const juce::ModifierKeys leftAlt { juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::altModifier };

    const auto cutX = editor.pointPosition ({ 7.5, 0.0 }).x;
    const auto nearCut = juce::Point<float> (cutX + 4.0f, static_cast<float> (editor.getHeight() - 3));

    const auto pressRuler = [&] (juce::ModifierKeys mods)
    {
        editor.mouseDown (mouse (nearCut, false, mods));
        editor.mouseUp (mouse (nearCut, false, mods));
        return editor.playhead();
    };

    //  NEAR THE CUT, ONTO IT; with Alt, where the hand is.
    CHECK (pressRuler (left) == doctest::Approx (7.5).epsilon (1.0e-9));
    CHECK (pressRuler (leftAlt) > 7.6);

    //  AN EDGE DRAGGED NEAR THE DISSOLVE LANDS ON IT while the snap is on.
    const auto dragOut = [&]
    {
        written.clear();
        const auto from = juce::Point<float> (editor.pointPosition ({ 12.0, 0.0 }).x, 100.0f);
        const auto to = juce::Point<float> (editor.pointPosition ({ 15.0, 0.0 }).x - 4.0f, 100.0f);

        editor.mouseDown (mouse (from, false, left));
        editor.mouseDrag (mouse (to, true, left));
        editor.mouseUp (mouse (to, true, left));

        REQUIRE_FALSE (written.empty());
        CHECK (written.back().first == "/godot/range/RNG00001/out");
        return wfg::osc::parseDouble (written.back().second).value_or (-1.0);
    };

    CHECK (dragOut() == doctest::Approx (15.0).epsilon (1.0e-9));

    //  THE SNAP OFF: the head and the edge stay where the hand put them.
    snap.setToggleState (false, juce::sendNotificationSync);

    CHECK (pressRuler (left) > 7.6);
    CHECK (dragOut() < 14.9);

    const auto render = [&]
    {
        juce::Image canvas (juce::Image::RGB, 1000, 220, true, juce::SoftwareImageType());
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, false);
        return canvas;
    };

    snap.setToggleState (true, juce::sendNotificationSync);
    const auto shown = render();

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const juce::File file { juce::File (dir).getChildFile ("waveform-movie-cuts.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (shown, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }

    /*  THE MARKS HIDDEN: gone from the bar, and the snap greyed and let go of
        though its tick is kept for when they come back. */
    scenes.setToggleState (false, juce::sendNotificationSync);

    CHECK_FALSE (snap.isEnabled());
    CHECK (snap.getToggleState());
    CHECK (pressRuler (left) > 7.6);

    const auto hidden = render();
    const auto column = juce::roundToInt (cutX);
    auto differ = 0;

    for (int y = 40; y < 180; ++y)
        if (shown.getPixelAt (column, y) != hidden.getPixelAt (column, y))
            ++differ;

    CHECK (differ > 20);

    scenes.setToggleState (true, juce::sendNotificationSync);
    CHECK (snap.isEnabled());
    CHECK (pressRuler (left) == doctest::Approx (7.5).epsilon (1.0e-9));

    //  A SOUND HAS NO CUTS, AND NO TICKS.
    model::FootReading sound;
    sound.subject = { model::Subject::Kind::waveform, "CUE00002" };
    sound.cueKind = "media";
    sound.file = "bed.wav";
    sound.fileLength = 10.0;

    editor.show (sound, records);

    CHECK_FALSE (scenes.isVisible());
    CHECK_FALSE (snap.isVisible());
}

TEST_CASE ("warps: the editor over Show settings goes from output to output on its bar, and back to the tab (§47.12)")
{
    /*  The author, 2026-10-09: "Could the warp&zone window become an overlay
        taking up the whole window of the Show parameters", and "a way to select
        which output we're working on in the warp&zone panel". The panel alone,
        as Show settings lays it over its tabs: its bar's menu lists the
        outputs and moves to another, "Copy to..." is there, and "← Video"
        asks to be put away. With WFG_SNAPSHOT_DIR set, warp-overlay.png. */
    wfg::Engine engine;
    wfg::doc::ShowDocument document;
    wfg::tree::MountTable mounts;
    wfg::cue::RunTable runs;
    wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
    wfg::tree::EngineState state;

    const auto canvas = document.createCanvas ("Stage");
    REQUIRE (canvas.ok);
    const auto front = document.createVideoOutput ("Front", canvas.id);
    REQUIRE (front.ok);
    const auto back = document.createVideoOutput ("Back", canvas.id);
    REQUIRE (back.ok);
    REQUIRE (document.createZone (back.id, canvas.id).ok);

    const auto snapshot = parameters.publish (1, state);

    std::vector<wfg::Event> sent;
    auto backPressed = false;
    ui::WarpEditorPanel panel (model::Theme {}, [&sent] (wfg::Event event) { sent.push_back (std::move (event)); },
                               [&backPressed] { backPressed = true; });
    panel.setSize (1100, 700);
    panel.open (front.id, *snapshot);

    juce::ComboBox* outputs = nullptr;
    juce::Button* toVideo = nullptr;
    juce::Button* copyTo = nullptr;

    std::function<void (juce::Component&)> find = [&] (juce::Component& at)
    {
        if (auto* box = dynamic_cast<juce::ComboBox*> (&at); box != nullptr && box->getTooltip() == "The output whose warps are drawn")
            outputs = box;

        if (auto* button = dynamic_cast<juce::Button*> (&at))
        {
            if (button->getButtonText() == juce::String::fromUTF8 ("\xe2\x86\x90 Video"))
                toVideo = button;
            else if (button->getButtonText() == "Copy to...")
                copyTo = button;
        }

        for (auto* child : at.getChildren())
            find (*child);
    };

    find (panel);

    REQUIRE (outputs != nullptr);
    REQUIRE (toVideo != nullptr);
    REQUIRE (copyTo != nullptr);
    CHECK (outputs->getNumItems() == 2);
    CHECK (outputs->getText() == "Front");
    CHECK (copyTo->isEnabled());

    //  Another output from the bar, opened on the next pass's snapshot.
    outputs->setSelectedItemIndex (1, juce::sendNotificationSync);
    panel.refresh (*snapshot);
    CHECK (outputs->getText() == "Back");

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto picture = panel.createComponentSnapshot (panel.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("warp-overlay.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }

    toVideo->onClick();
    CHECK (backPressed);
    CHECK (sent.empty());       // looking and moving between outputs edits nothing
}

TEST_CASE ("warps: a picked point goes with its zone, and an arrow key writes nothing past the warp that is left (audit 2026-12-26, B69)")
{
    wfg::Engine engine;
    wfg::doc::ShowDocument document;
    wfg::tree::MountTable mounts;
    wfg::cue::RunTable runs;
    wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
    wfg::tree::EngineState state;

    const auto canvas = document.createCanvas ("Stage");
    REQUIRE (canvas.ok);
    const auto front = document.createVideoOutput ("Front", canvas.id);
    REQUIRE (front.ok);
    const auto base = "/godot/videoOutput/" + front.id + "/";
    const auto fine = model::regridded (model::readWarp (*parameters.publish (1, state), base), 4, 4);
    REQUIRE (document.setAttribute (base + "meshColumns", "4").ok);
    REQUIRE (document.setAttribute (base + "meshRows", "4").ok);
    REQUIRE (document.setAttribute (base + "mesh", model::warpText (fine)).ok);
    parameters.markStale();

    std::vector<wfg::Event> sent;
    ui::WarpEditorPanel panel (model::Theme {}, [&sent] (wfg::Event event) { sent.push_back (std::move (event)); }, [] {});
    panel.setSize (1100, 700);
    panel.open (front.id, *parameters.publish (2, state));

    juce::Component* editor = nullptr;

    for (auto* child : panel.getChildren())
        if (dynamic_cast<juce::Label*> (child) == nullptr && dynamic_cast<juce::ComboBox*> (child) == nullptr
              && dynamic_cast<juce::Button*> (child) == nullptr)
            editor = child;

    REQUIRE (editor != nullptr);

    auto area = editor->getLocalBounds().reduced (10);
    area.removeFromLeft (310);
    area = area.reduced (40);
    const auto picture = (area.getWidth() > area.getHeight() * 16 / 9
                              ? area.withSizeKeepingCentre (area.getHeight() * 16 / 9, area.getHeight())
                              : area.withSizeKeepingCentre (area.getWidth(), area.getWidth() * 9 / 16)).toFloat();

    //  The last of sixteen points, which an arrow moves.
    ScrubHand hand { *editor };
    hand.press (picture.getRight() - 6.0f, picture.getBottom() - 6.0f);
    hand.release (picture.getRight() - 6.0f, picture.getBottom() - 6.0f);
    CHECK (editor->keyPressed (juce::KeyPress (juce::KeyPress::leftKey)));
    REQUIRE (sent.size() == 1);

    //  The grid undone from the main window: four points, and the one picked is none of them.
    REQUIRE (document.setAttribute (base + "meshColumns", "2").ok);
    REQUIRE (document.setAttribute (base + "meshRows", "2").ok);
    REQUIRE (document.setAttribute (base + "mesh", "").ok);
    parameters.markStale();
    panel.refresh (*parameters.publish (3, state));

    CHECK_FALSE (editor->keyPressed (juce::KeyPress (juce::KeyPress::leftKey)));
    CHECK (sent.size() == 1);
}

TEST_CASE ("warps: a click picks a point and moves nothing, a press on the picked point drags it from where it was held")
{
    /*  The author, 2026-10-16: "the handles are difficult to catch", and "the
        first click selects the handles but doesn't move it. The next click on
        the selected handle allows the change in geometry". */
    wfg::Engine engine;
    wfg::doc::ShowDocument document;
    wfg::tree::MountTable mounts;
    wfg::cue::RunTable runs;
    wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
    wfg::tree::EngineState state;

    const auto canvas = document.createCanvas ("Stage");
    REQUIRE (canvas.ok);
    const auto front = document.createVideoOutput ("Front", canvas.id);
    REQUIRE (front.ok);

    const auto snapshot = parameters.publish (1, state);

    std::vector<wfg::Event> sent;
    ui::WarpEditorPanel panel (model::Theme {}, [&sent] (wfg::Event event) { sent.push_back (std::move (event)); }, [] {});
    panel.setSize (1100, 700);
    panel.open (front.id, *snapshot);

    //  The editor is the panel's one child that is not a word, a menu or a button.
    juce::Component* editor = nullptr;

    for (auto* child : panel.getChildren())
        if (dynamic_cast<juce::Label*> (child) == nullptr && dynamic_cast<juce::ComboBox*> (child) == nullptr
              && dynamic_cast<juce::Button*> (child) == nullptr)
            editor = child;

    REQUIRE (editor != nullptr);

    std::vector<juce::Label*> typed;     // opacity, then the point's x and y

    for (auto* child : editor->getChildren())
        if (auto* label = dynamic_cast<juce::Label*> (child); label != nullptr && label->isEditableOnSingleClick())
            typed.push_back (label);

    REQUIRE (typed.size() == 3);

    //  The picture as the editor lays it: beside a 300-pixel side, 40 in, 16 by 9.
    auto area = editor->getLocalBounds().reduced (10);
    area.removeFromLeft (310);
    area = area.reduced (40);
    const auto picture = (area.getWidth() > area.getHeight() * 16 / 9
                              ? area.withSizeKeepingCentre (area.getHeight() * 16 / 9, area.getHeight())
                              : area.withSizeKeepingCentre (area.getWidth(), area.getWidth() * 9 / 16)).toFloat();

    ScrubHand hand { *editor };

    //  Fifteen pixels off the top-left corner: out of the old reach of twelve, in the new one.
    const auto x0 = picture.getX() + 12.0f, y0 = picture.getY() + 9.0f;
    hand.press (x0, y0);
    hand.drag (x0 + 40.0f, y0 + 30.0f);
    hand.release (x0 + 40.0f, y0 + 30.0f);
    CHECK (sent.empty());
    CHECK (typed[1]->getText().getDoubleValue() == doctest::Approx (0.0));
    CHECK (typed[2]->getText().getDoubleValue() == doctest::Approx (0.0));

    //  Pressed again without moving the hand: still nothing.
    hand.press (x0, y0);
    hand.surface.mouseDrag (hand.at (x0 + 1.0f, y0 + 1.0f, true, false));
    hand.release (x0 + 1.0f, y0 + 1.0f);
    CHECK (sent.empty());

    //  Pressed and dragged: the point goes as far as the hand did, not to under it.
    hand.press (x0, y0);
    hand.drag (x0 + 40.0f, y0 + 30.0f);
    hand.release (x0 + 40.0f, y0 + 30.0f);
    CHECK (sent.size() == 1);
    CHECK (typed[1]->getText().getDoubleValue() == doctest::Approx (40.0 / picture.getWidth()).epsilon (0.001));
    CHECK (typed[2]->getText().getDoubleValue() == doctest::Approx (30.0 / picture.getHeight()).epsilon (0.001));

    //  Another point is only picked by its first click.
    hand.press (picture.getRight() - 5.0f, picture.getY() + 5.0f);
    hand.drag (picture.getRight() - 60.0f, picture.getY() + 60.0f);
    hand.release (picture.getRight() - 60.0f, picture.getY() + 60.0f);
    CHECK (sent.size() == 1);
    CHECK (typed[1]->getText().getDoubleValue() == doctest::Approx (1.0));
    CHECK (typed[2]->getText().getDoubleValue() == doctest::Approx (0.0));
}

//==============================================================================
/*  THE SCRIPT EDITOR (namespace draft §66, AMT): typing writes nothing until
    the edit is finished, then one write of the whole source; a change made
    elsewhere is shown when nothing typed waits; the lock writes nothing; a
    problem's line is marked. */
#include <wfg/client/ui/ScriptEditorComponent.h>

TEST_CASE ("script editor: typing is one write when finished, an edit elsewhere is shown, the lock writes nothing")
{
    std::vector<std::pair<std::string, std::string>> written;
    wfg::client::ui::ScriptEditorComponent::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.say = [] (const juce::String&) {};

    auto editor = std::make_unique<wfg::client::ui::ScriptEditorComponent> (wfg::client::model::Theme {}, std::move (actions));
    editor->setSize (600, 300);

    wfg::client::model::CodeReading reading;
    reading.cueId = "SCRP0001";
    reading.language = "javascript";
    reading.text = "print(1);\n";
    editor->show (reading);
    CHECK (editor->documentForTest().getAllContent() == "print(1);\n");
    CHECK (written.empty());

    //  TYPED: nothing written until the edit is finished.
    auto& document = editor->documentForTest();
    document.insertText (document.getNumCharacters(), "print(2);\n");
    document.insertText (document.getNumCharacters(), "print(3);\n");
    CHECK (written.empty());

    //  The tree still holds the old text: what was typed stays.
    editor->show (reading);
    CHECK (document.getAllContent() == "print(1);\nprint(2);\nprint(3);\n");

    editor->commit();
    REQUIRE (written.size() == 1u);
    CHECK (written[0].first == "/godot/cue/SCRP0001/source");
    CHECK (written[0].second == "print(1);\nprint(2);\nprint(3);\n");

    //  Committed again with nothing new: nothing written.
    editor->commit();
    CHECK (written.size() == 1u);

    //  The tree catches up, then a change made elsewhere is shown.
    reading.text = written[0].second;
    editor->show (reading);
    reading.text = "print('elsewhere');\n";
    editor->show (reading);
    CHECK (document.getAllContent() == "print('elsewhere');\n");

    //  A PROBLEM ON A LINE is marked there and said under the code.
    reading.state = "running";
    reading.runId = "SCRRUN01";
    reading.said = "'x' is not defined (line 1)";
    editor->show (reading);
    CHECK (editor->markedLine() == 1);
    CHECK (editor->statusForTest().contains ("JavaScript - running"));
    CHECK (editor->statusForTest().contains ("(line 1)"));

    //  UNDER THE LOCK: read-only, and nothing written.
    reading.locked = true;
    editor->show (reading);
    CHECK (editor->editorForTest().isReadOnly());
    document.insertText (0, "x");
    editor->commit();
    CHECK (written.size() == 1u);

    //  ANOTHER CUE PICKED writes what was typed for the last one, first.
    reading.locked = false;
    editor->show (reading);
    document.replaceAllContent ("godot.tick(() => {});\n");
    wfg::client::model::CodeReading other;
    other.cueId = "SCRP0002";
    other.language = "lua";
    other.text = "print(1)\n";
    editor->show (other);
    REQUIRE (written.size() == 2u);
    CHECK (written[1].first == "/godot/cue/SCRP0001/source");
    CHECK (written[1].second == "godot.tick(() => {});\n");
    CHECK (document.getAllContent() == "print(1)\n");
    CHECK (editor->statusForTest().startsWith ("Lua"));

    //  AND THE PANEL SHUT writes what waits.
    document.replaceAllContent ("print(2)\n");
    editor.reset();
    REQUIRE (written.size() == 3u);
    CHECK (written[2].first == "/godot/cue/SCRP0002/source");
}

TEST_CASE ("script editor: Open in your editor writes first and asks for this cue; a cue dropped types the line that fires it")
{
    std::vector<std::pair<std::string, std::string>> written;
    std::vector<std::string> openedFor;
    wfg::client::ui::ScriptEditorComponent::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.openInEditor = [&openedFor] (const std::string& cueId) { openedFor.push_back (cueId); };

    wfg::client::ui::ScriptEditorComponent editor (wfg::client::model::Theme {}, std::move (actions));
    editor.setSize (600, 300);
    wfg::client::model::CodeReading reading;
    reading.cueId = "SCRP0001";
    reading.language = "javascript";
    reading.text = "print(1);\nprint(2);\n";
    editor.show (reading);

    editor.documentForTest().insertText (0, "// typed\n");
    editor.openButtonForTest().onClick();
    REQUIRE (written.size() == 1u);
    CHECK (written[0].second == "// typed\nprint(1);\nprint(2);\n");
    CHECK (openedFor == std::vector<std::string> { "SCRP0001" });

    //  A CUE DROPPED on the first line: the line that fires it, typed there, and written.
    reading.text = written[0].second;
    editor.show (reading);
    const juce::DragAndDropTarget::SourceDetails dropped (juce::var ("B3NK0001"), nullptr, juce::Point<int> (60, 4));
    CHECK (editor.isInterestedInDragSource (dropped));
    editor.itemDropped (dropped);
    REQUIRE (written.size() == 2u);
    CHECK (written[1].second == "godot.fire('B3NK0001');\n// typed\nprint(1);\nprint(2);\n");

    //  Not an id, or under the lock: not taken.
    CHECK_FALSE (editor.isInterestedInDragSource (
        juce::DragAndDropTarget::SourceDetails (juce::var ("preset line"), nullptr, juce::Point<int> (60, 4))));
    reading.locked = true;
    editor.show (reading);
    CHECK_FALSE (editor.isInterestedInDragSource (dropped));
    CHECK_FALSE (editor.openButtonForTest().isEnabled());
}

TEST_CASE ("script editor: the ? shows the help card read-only and the ready-made scripts, and goes back to the script")
{
    std::vector<std::pair<std::string, std::string>> written;
    wfg::client::ui::ScriptEditorComponent::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

    wfg::client::ui::ScriptEditorComponent editor (wfg::client::model::Theme {}, std::move (actions));
    editor.setSize (700, 300);
    editor.setReadyMadeFolder (std::string (WFG_REPO_ROOT) + "/js");

    wfg::client::model::CodeReading reading;
    reading.cueId = "SCRP0001";
    reading.language = "javascript";
    reading.text = "print(1);\n";
    editor.show (reading);
    editor.documentForTest().insertText (0, "// typed\n");

    editor.helpButtonForTest().onClick();
    CHECK (editor.showingHelp());
    REQUIRE (written.size() == 1u);       // what was typed is written first
    CHECK (editor.helpTextForTest().contains ("How a script hears and sends"));
    CHECK (editor.cardsForTest().getNumItems() >= 5);
    CHECK (editor.cardsForTest().getItemText (0) == "godot-help.js");
    CHECK_FALSE (editor.editorForTest().isVisible());

    //  A ready-made script, picked.
    for (int i = 0; i < editor.cardsForTest().getNumItems(); ++i)
        if (editor.cardsForTest().getItemText (i) == "average.js")
            editor.cardsForTest().setSelectedItemIndex (i, juce::sendNotificationSync);
    CHECK (editor.helpTextForTest().contains ("xAverage"));

    //  Back to the script, as it was.
    editor.helpButtonForTest().onClick();
    CHECK_FALSE (editor.showingHelp());
    CHECK (editor.editorForTest().isVisible());
    CHECK (editor.documentForTest().getAllContent() == "// typed\nprint(1);\n");
    CHECK (written.size() == 1u);
}

TEST_CASE ("script editor: a Lua script's ? shows Lua's card and Lua's ready-made scripts")
{
    wfg::client::ui::ScriptEditorComponent editor (wfg::client::model::Theme {}, {});
    editor.setSize (700, 300);
    editor.setReadyMadeFolder (std::string (WFG_REPO_ROOT) + "/lua");

    wfg::client::model::CodeReading reading;
    reading.cueId = "SCRP0001";
    reading.language = "lua";
    reading.text = "print(1)\n";
    editor.show (reading);
    editor.helpButtonForTest().onClick();
    CHECK (editor.helpTextForTest().contains ("How a script hears and sends - a script cue in Go.dot, in Lua"));
    CHECK (editor.cardsForTest().getItemText (0) == "godot-help.lua");
}

TEST_CASE ("script editor: Esc goes on to the PANIC, and Ctrl+S writes and goes on to save the show")
{
    std::vector<std::pair<std::string, std::string>> written;
    wfg::client::ui::ScriptEditorComponent::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };

    wfg::client::ui::ScriptEditorComponent editor (wfg::client::model::Theme {}, std::move (actions));
    editor.setSize (600, 300);
    wfg::client::model::CodeReading reading;
    reading.cueId = "SCRP0001";
    reading.language = "javascript";
    reading.text = "print(1);\n";
    editor.show (reading);

    auto& code = editor.editorForTest();
    CHECK_FALSE (code.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));

    editor.documentForTest().insertText (0, "// a\n");
    CHECK_FALSE (code.keyPressed (juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0)));
    REQUIRE (written.size() == 1u);
    CHECK (written[0].second == "// a\nprint(1);\n");

    //  Space and Return type, as in any editor.
    CHECK (code.keyPressed (juce::KeyPress (juce::KeyPress::returnKey)));
}

//==============================================================================
/*  THE PATCH CANVAS (namespace draft §51, PC.5): a drag is one write of the
    whole patch when the hand lets go, Delete takes the picked boxes and their
    lines, a band picks what it touches, and the lock writes nothing. */
TEST_CASE ("patch canvas: a drag is one write, Delete takes boxes with their lines, a band picks, the lock writes nothing")
{
    std::vector<std::pair<std::string, std::string>> written;
    wfg::client::ui::PatchCanvasComponent::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.say = [] (const juce::String&) {};

    wfg::client::ui::PatchCanvasComponent canvas (wfg::client::model::Theme {}, std::move (actions));
    canvas.setSize (600, 300);

    wfg::client::model::PatchReading reading;
    reading.cueId = "PRCS0001";
    reading.text = "#N canvas 0 50 450 300 12;\n"
                   "#X obj 10 20 metro 100;\n"
                   "#X msg 10 60 bang;\n"
                   "#X obj 200 200 print;\n"
                   "#X connect 0 0 1 0;\n"
                   "#X connect 1 0 2 0;\n";
    canvas.show (reading);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const auto mouse = [&] (juce::Point<float> at, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, left, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &canvas, &canvas, now, at, now, 1, dragged);
    };

    //  A DRAG OF [metro 100]: nothing written until the hand lets go, then the whole patch.
    const auto onMetro = canvas.onScreen (40.0, 30.0);
    canvas.mouseDown (mouse (onMetro, false));
    canvas.mouseDrag (mouse (onMetro.translated (10.0f, 5.0f), true));
    canvas.mouseDrag (mouse (onMetro.translated (20.0f, 10.0f), true));
    CHECK (written.empty());
    canvas.mouseUp (mouse (onMetro.translated (20.0f, 10.0f), true));

    REQUIRE (written.size() == 1u);
    CHECK (written[0].first == "/godot/cue/PRCS0001/patch");
    CHECK (written[0].second.find ("#X obj 30 30 metro 100;\n") != std::string::npos);
    CHECK (written[0].second.find ("#X msg 10 60 bang;\n") != std::string::npos);
    CHECK (canvas.pickedBoxes() == std::set<std::size_t> { 0u });

    //  The tree has not caught up: what was sent is drawn, not the old text.
    canvas.show (reading);
    reading.text = written[0].second;
    canvas.show (reading);

    //  DELETE takes the box and both its lines go with it... the one into [bang( at least.
    CHECK (canvas.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey)));
    REQUIRE (written.size() == 2u);
    const auto left1 = wfg::process::parsePatch (written[1].second);
    CHECK (left1.boxesOn (0).size() == 2u);
    REQUIRE (left1.lines.size() == 1u);
    CHECK (left1.lines[0].fromBox == 0);     // [bang( is now box 0
    CHECK (left1.lines[0].toBox == 1);
    reading.text = written[1].second;
    canvas.show (reading);

    //  A BAND from an empty corner picks what it touches.
    canvas.mouseDown (mouse (canvas.onScreen (150.0, 150.0), false));
    canvas.mouseDrag (mouse (canvas.onScreen (260.0, 240.0), true));
    canvas.mouseUp (mouse (canvas.onScreen (260.0, 240.0), true));
    CHECK (canvas.pickedBoxes() == std::set<std::size_t> { 1u });   // [print]

    //  SPACE AND ESC ARE NOT THE CANVAS'S: GO and the PANIC still have them.
    CHECK_FALSE (canvas.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK_FALSE (canvas.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));

    //  LOCKED, a drag and a Delete write nothing.
    reading.locked = true;
    canvas.show (reading);
    const auto onPrint = canvas.onScreen (210.0, 205.0);
    canvas.mouseDown (mouse (onPrint, false));
    canvas.mouseDrag (mouse (onPrint.translated (30.0f, 0.0f), true));
    canvas.mouseUp (mouse (onPrint.translated (30.0f, 0.0f), true));
    canvas.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey));
    CHECK (written.size() == 2u);
}

TEST_CASE ("patch canvas: Ctrl+1 places a box to type into, a drag from an outlet draws a line, Ctrl+D duplicates")
{
    std::vector<std::pair<std::string, std::string>> written;
    wfg::client::ui::PatchCanvasComponent::Actions actions;
    actions.set = [&written] (const std::string& address, const std::string& text) { written.emplace_back (address, text); };
    actions.say = [] (const juce::String&) {};

    wfg::client::ui::PatchCanvasComponent canvas (wfg::client::model::Theme {}, std::move (actions));
    canvas.setSize (600, 300);

    wfg::client::model::PatchReading reading;
    reading.cueId = "PRCS0001";
    reading.text = "#N canvas 0 50 450 300 12;\n"
                   "#X obj 10 20 metro 100;\n"
                   "#X obj 10 100 print;\n";
    canvas.show (reading);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const auto mouse = [&] (juce::Point<float> at, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, left, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &canvas, &canvas, now, at, now, 1, dragged);
    };
    const auto moveTo = [&] (juce::Point<float> at)
    {
        const auto now = juce::Time::getCurrentTime();
        canvas.mouseMove (juce::MouseEvent (source, at, juce::ModifierKeys(), juce::MouseInputSource::defaultPressure,
                                            0.0f, 0.0f, 0.0f, 0.0f, &canvas, &canvas, now, at, now, 0, false));
    };

    //  A DRAG FROM [metro]'s OUTLET TO [print]'s INLET: one line.
    const auto outlet = canvas.onScreen (12.0, 40.0);
    const auto inlet = canvas.onScreen (12.0, 101.0);
    canvas.mouseDown (mouse (outlet, false));
    canvas.mouseDrag (mouse (inlet, true));
    canvas.mouseUp (mouse (inlet, true));
    REQUIRE (written.size() == 1u);
    CHECK (written[0].second.find ("#X connect 0 0 1 0;\n") != std::string::npos);
    reading.text = written[0].second;
    canvas.show (reading);

    //  CTRL+1 where the pointer is: an object, and its words typed in.
    moveTo (canvas.onScreen (200.0, 30.0));
    CHECK (canvas.keyPressed (juce::KeyPress ('1', juce::ModifierKeys::commandModifier, 0)));
    REQUIRE (written.size() == 2u);
    CHECK (written[1].second.find ("#X obj 200 30;\n") != std::string::npos);
    REQUIRE (canvas.typingBox().has_value());
    /*  A SAVE IN THE MIDDLE OF IT (audit 2026-12-27, window-1): the words so far
        are written and the box stays open, or the space typed next is GO. With
        none typed yet nothing is written, and the new box is not taken away. */
    canvas.writeTyping();
    CHECK (written.size() == 2u);
    canvas.typingEditor().setText ("*", juce::dontSendNotification);
    canvas.writeTyping();
    REQUIRE (written.size() == 3u);
    CHECK (written[2].second.find ("#X obj 200 30 *;\n") != std::string::npos);
    CHECK (canvas.typingBox().has_value());
    CHECK (canvas.typingEditor().isVisible());
    reading.text = written[2].second;
    canvas.show (reading);
    CHECK (canvas.typingBox().has_value());
    CHECK (canvas.typingEditor().getText() == "*");
    written.pop_back();

    canvas.typingEditor().setText ("* 2", juce::dontSendNotification);
    canvas.commitTyping();
    REQUIRE (written.size() == 3u);
    CHECK (written[2].second.find ("#X obj 200 30 * 2;\n") != std::string::npos);
    reading.text = written[2].second;
    canvas.show (reading);

    //  CTRL+D on the picked box: a copy beside it.
    CHECK (canvas.keyPressed (juce::KeyPress ('D', juce::ModifierKeys::commandModifier, 0)));
    REQUIRE (written.size() == 4u);
    CHECK (wfg::process::parsePatch (written[3].second).boxesOn (0).size() == 4u);
    CHECK (written[3].second.find ("#X obj 210 40 * 2;\n") != std::string::npos);

    //  Esc, typing or not, is the PANIC's.
    CHECK_FALSE (canvas.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
}

TEST_CASE ("patch canvas: its door opens the patch in plugdata or Pd, or offers Pd where neither is there")
{
    std::vector<std::string> opened;
    int offered = 0;
    wfg::client::ui::PatchCanvasComponent::Actions actions;
    actions.set = [] (const std::string&, const std::string&) {};
    actions.say = [] (const juce::String&) {};
    actions.openInEditor = [&opened] (const std::string& cue) { opened.push_back (cue); };
    actions.getEditor = [&offered] { ++offered; };

    wfg::client::ui::PatchCanvasComponent canvas (wfg::client::model::Theme {}, std::move (actions));
    canvas.setSize (600, 300);

    wfg::client::model::PatchReading reading;
    reading.cueId = "PRCS0001";
    reading.text = "#N canvas 0 50 450 300 12;\n";
    reading.editor = "plugdata";
    canvas.show (reading);

    CHECK (canvas.editorButton().getButtonText() == "Open in plugdata");
    canvas.editorButton().onClick();
    CHECK (opened == std::vector<std::string> { "PRCS0001" });

    reading.editor.clear();
    canvas.show (reading);
    CHECK (canvas.editorButton().getButtonText() == "Get Pd...");
    canvas.editorButton().onClick();
    CHECK (offered == 1);

    reading.editorInstall = "downloading\t40\t\tmsp.ucsd.edu";
    canvas.show (reading);
    CHECK (canvas.editorButton().getButtonText() == "Getting Pd...");

    reading.locked = true;
    canvas.show (reading);
    CHECK_FALSE (canvas.editorButton().isEnabled());
}

TEST_CASE ("patch canvas: its ? opens Go.dot's help patch, even locked, or offers Pd where neither is there (the author, 2026-10-15)")
{
    int helped = 0;
    int offered = 0;
    wfg::client::ui::PatchCanvasComponent::Actions actions;
    actions.set = [] (const std::string&, const std::string&) {};
    actions.say = [] (const juce::String&) {};
    actions.openHelp = [&helped] { ++helped; };
    actions.getEditor = [&offered] { ++offered; };

    wfg::client::ui::PatchCanvasComponent canvas (wfg::client::model::Theme {}, std::move (actions));
    canvas.setSize (600, 300);

    wfg::client::model::PatchReading reading;
    reading.cueId = "PRCS0001";
    reading.text = "#N canvas 0 50 450 300 12;\n";
    reading.editor = "Pd";
    reading.locked = true;
    canvas.show (reading);

    //  In the corner, right of the door, and read only: the lock leaves it alone.
    auto& help = canvas.helpButtonForTest();
    CHECK (help.isVisible());
    CHECK (help.isEnabled());
    CHECK (help.getX() > canvas.editorButton().getRight() - 1);
    help.onClick();
    CHECK (helped == 1);

    reading.editor.clear();
    canvas.show (reading);
    help.onClick();
    CHECK (offered == 1);
    CHECK (helped == 1);
}

TEST_CASE ("patch canvas: words pasted are boxes where the pointer is, and a cue dropped from the list is a box that fires it (§65)")
{
    std::vector<std::string> written;
    wfg::client::ui::PatchCanvasComponent::Actions actions;
    actions.set = [&written] (const std::string&, const std::string& text) { written.push_back (text); };
    actions.say = [] (const juce::String&) {};

    wfg::client::ui::PatchCanvasComponent canvas (wfg::client::model::Theme {}, std::move (actions));
    canvas.setSize (600, 300);

    wfg::client::model::PatchReading reading;
    reading.cueId = "PRCS0001";
    reading.text = "#N canvas 0 50 450 300 12;\n";
    canvas.show (reading);

    //  "Copy for a patch" on a serial port, pasted at a point on the canvas (AMJ).
    canvas.pasteAt ("r /godot/serial/K7Q2M9X4/in", canvas.onScreen (100.0, 80.0));
    REQUIRE (written.size() == 1u);
    CHECK (written.back().find ("#X obj 100 80 r /godot/serial/K7Q2M9X4/in;") != std::string::npos);
    reading.text = written.back();
    canvas.show (reading);

    //  A cue's row dragged from the list and let go (AMK); a dragged preset line or a file is not a cue.
    juce::Component list;
    const juce::DragAndDropTarget::SourceDetails cue (juce::var ("B3NK0001"), &list, canvas.onScreen (200.0, 150.0).toInt());
    const juce::DragAndDropTarget::SourceDetails preset (juce::var ("preset:B3NK0001"), &list, {});
    CHECK (canvas.isInterestedInDragSource (cue));
    CHECK_FALSE (canvas.isInterestedInDragSource (preset));
    canvas.itemDropped (cue);
    REQUIRE (written.size() == 2u);
    CHECK (written.back().find ("#X msg 200 150 \\; /godot/cmd/cue/fire B3NK0001;") != std::string::npos);

    //  Locked: nothing taken.
    reading.text = written.back();
    reading.locked = true;
    canvas.show (reading);
    CHECK_FALSE (canvas.isInterestedInDragSource (cue));
    canvas.pasteAt ("print", canvas.onScreen (10.0, 10.0));
    CHECK (written.size() == 2u);
}

TEST_CASE ("patch canvas: Ctrl+E plays the patch - a toggle and a slider reach their names, nothing is written")
{
    std::vector<std::string> written;
    std::vector<std::pair<std::string, std::string>> sent;
    wfg::client::ui::PatchCanvasComponent::Actions actions;
    actions.set = [&written] (const std::string&, const std::string& text) { written.push_back (text); };
    actions.say = [] (const juce::String&) {};
    actions.send = [&sent] (const std::string& run, const std::string& name, const wfg::process::Atoms& atoms)
    {
        std::string words;
        for (const auto& atom : atoms)
            words += (words.empty() ? "" : " ") + (atom.isNumber ? wfg::osc::formatDouble (atom.number) : atom.word);
        sent.emplace_back (run + " " + name, words);
    };

    wfg::client::ui::PatchCanvasComponent canvas (wfg::client::model::Theme {}, std::move (actions));
    canvas.setSize (600, 300);

    wfg::client::model::PatchReading reading;
    reading.cueId = "PRCS0001";
    reading.runId = "R4NID001";
    reading.text = "#N canvas 0 50 450 300 12;\n"
                   "#X obj 10 10 tgl 15 0 /lit /light empty 17 7 0 10 #fcfcfc #000000 #000000 0 1;\n"
                   "#X obj 10 70 hsl 128 15 0 10 0 0 empty /level empty -2 -8 0 10 #fcfcfc #000000 #000000 0 1;\n"
                   "#X obj 200 10 r /light;\n";
    reading.ports = "/light 0\n";
    canvas.show (reading);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const auto mouse = [&] (juce::Point<float> at, bool dragged)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, left, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &canvas, &canvas, now, at, now, 1, dragged);
    };
    const auto click = [&] (juce::Point<float> at)
    {
        canvas.mouseDown (mouse (at, false));
        canvas.mouseUp (mouse (at, false));
    };

    //  CTRL+E: playing.
    CHECK_FALSE (canvas.isPlaying());
    CHECK (canvas.keyPressed (juce::KeyPress ('E', juce::ModifierKeys::commandModifier, 0)));
    CHECK (canvas.isPlaying());

    //  A CLICK ON THE TOGGLE turns it on, through its receive name.
    const auto onToggle = canvas.onScreen (17.0, 17.0);
    click (onToggle);
    REQUIRE (sent.size() == 1u);
    CHECK (sent[0].first == "R4NID001 /light");
    CHECK (sent[0].second == "1");

    //  The patch says it is on: the next click turns it off.
    reading.ports = "/light 1\n";
    canvas.show (reading);
    click (onToggle);
    REQUIRE (sent.size() == 2u);
    CHECK (sent[1].second == "0");

    //  THE SLIDER takes the place under the hand, and follows a drag.
    canvas.mouseDown (mouse (canvas.onScreen (42.0, 77.0), false));
    REQUIRE (sent.size() == 3u);
    CHECK (sent[2].first == "R4NID001 /level");
    CHECK (sent[2].second == "2.5");
    canvas.mouseDrag (mouse (canvas.onScreen (74.0, 77.0), true));
    canvas.mouseUp (mouse (canvas.onScreen (74.0, 77.0), true));
    REQUIRE (sent.size() == 4u);
    CHECK (sent[3].second == "5");

    //  Playing writes nothing to the patch.
    CHECK (written.empty());

    //  A CUE THAT IS NOT RUNNING has no patch to reach.
    reading.runId.clear();
    canvas.show (reading);
    click (onToggle);
    CHECK (sent.size() == 4u);

    //  CTRL+E AGAIN: editing - a drag moves the toggle and sends nothing.
    CHECK (canvas.keyPressed (juce::KeyPress ('E', juce::ModifierKeys::commandModifier, 0)));
    CHECK_FALSE (canvas.isPlaying());
    canvas.mouseDown (mouse (onToggle, false));
    canvas.mouseDrag (mouse (onToggle.translated (20.0f, 0.0f), true));
    canvas.mouseUp (mouse (onToggle.translated (20.0f, 0.0f), true));
    CHECK (written.size() == 1u);
    CHECK (sent.size() == 4u);
}

TEST_CASE ("M59: the patch canvas draws two hundred boxes and their lines")
{
    /*  PC.12, namespace draft §51.6: a patch of two hundred boxes, a hundred
        objects and a hundred messages in a grid, each joined to the next,
        drawn whole into an image twenty times. */
    wfg::client::ui::PatchCanvasComponent::Actions actions;
    actions.set = [] (const std::string&, const std::string&) {};
    actions.say = [] (const juce::String&) {};
    wfg::client::ui::PatchCanvasComponent canvas (wfg::client::model::Theme {}, std::move (actions));
    canvas.setSize (1400, 900);

    std::string text = "#N canvas 0 50 1400 900 12;\n";
    for (int i = 0; i < 200; ++i)
        text += (i % 2 == 0 ? std::string ("#X obj ") : std::string ("#X msg ")) + std::to_string (20 + (i % 20) * 68) + " "
                  + std::to_string (20 + (i / 20) * 80) + (i % 2 == 0 ? " + 1;\n" : " set \\$1;\n");
    for (int i = 0; i + 1 < 200; ++i)
        text += "#X connect " + std::to_string (i) + " 0 " + std::to_string (i + 1) + " 0;\n";

    wfg::client::model::PatchReading reading;
    reading.cueId = "PRCS0001";
    reading.text = text;
    canvas.show (reading);

    juce::Image image (juce::Image::ARGB, 1400, 900, true);
    constexpr int draws = 20;
    const auto start = std::chrono::steady_clock::now();
    for (int i = 0; i < draws; ++i)
    {
        juce::Graphics g (image);
        canvas.paintEntireComponent (g, false);
    }
    const auto ms = std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - start).count() / draws;

    MESSAGE ("M59: two hundred boxes and a hundred and ninety-nine lines drawn in " << ms << " ms");
    CHECK (ms < 250.0);
}

TEST_CASE ("patch canvas: a box's words stay inside the box, at Pd's width (the author, 2026-10-15)")
{
    /*  "The content of Pd boxes in Go.dot go beyond the edge": the face was
        sized by Pd's line height alone, and Consolas at that height is wider
        than Pd's seven pixels a character, so [r /dev/in] ran a character
        past its box. Each size Pd has, at the canvas's own scale and zoomed. */
    wfg::client::ui::PatchCanvasComponent::Actions actions;
    actions.set = [] (const std::string&, const std::string&) {};
    actions.say = [] (const juce::String&) {};
    wfg::client::ui::PatchCanvasComponent canvas (wfg::client::model::Theme {}, std::move (actions));
    canvas.setSize (900, 400);

    for (const auto size : { 10, 12, 16 })
    {
        wfg::client::model::PatchReading reading;
        reading.cueId = "PRCS0001";
        reading.text = "#N canvas 0 50 600 300 " + std::to_string (size) + ";\n#X obj 20 20 r /dev/in;\n";
        canvas.show (reading);

        const auto view = wfg::client::model::viewPatch (wfg::process::parsePatch (reading.text));
        const auto* box = view.viewOf (0);
        REQUIRE (box != nullptr);

        juce::Image image (juce::Image::ARGB, canvas.getWidth(), canvas.getHeight(), true);
        {
            juce::Graphics g (image);
            canvas.paintEntireComponent (g, false);
        }

        const auto panel = image.getPixelAt (canvas.getWidth() - 2, canvas.getHeight() - 2);
        const auto topLeft = canvas.onScreen (box->x, box->y).toInt();
        const auto bottomRight = canvas.onScreen (box->x + box->w, box->y + box->h).toInt();

        //  Nothing past the box's right edge, along the box's height.
        int outside = 0;
        for (int x = bottomRight.x + 2; x < bottomRight.x + 40; ++x)
            for (int y = topLeft.y + 2; y < bottomRight.y - 2; ++y)
                if (image.getPixelAt (x, y) != panel)
                    ++outside;
        CHECK_MESSAGE (outside == 0, "size " << size << ": " << outside << " pixels drawn past the box");

        //  And its words are still drawn inside it: the middle third, clear of the ports.
        const auto third = (bottomRight.y - topLeft.y) / 3;
        int inside = 0;
        for (int x = topLeft.x + 3; x < bottomRight.x - 3; ++x)
            for (int y = topLeft.y + third; y < bottomRight.y - third; ++y)
                if (image.getPixelAt (x, y) != panel)
                    ++inside;
        CHECK_MESSAGE (inside > 20, "size " << size << ": the words are not drawn");
    }
}

TEST_CASE ("waveform: a sound's sections row - the blocks, a pick, a drag into a new order, a join's crossfade, and the buttons (namespace draft §55)")
{
    /*  A thirty-second sound in three pieces. A press on the verse picks it
        and wakes Remove and Join; Split sends the playhead's second and
        refuses a cut in words; the chorus dragged before the intro is one
        move on release; a join handle dragged a quarter of a second is one
        fade from the bar's top handle (55.9) - its partner with it, or alone
        with Shift - an edge rolled from the foot and a volume dragged down;
        Freeze then Unfreeze in its place; frozen
        or locked, nothing is sent and the buttons are greyed; a movie has no
        row. With WFG_SNAPSHOT_DIR set, waveform-sections.png as well. */
    std::vector<std::pair<std::string, std::string>> written;
    std::string splitCue, joined, removed, moved, frozen, unfrozen, fadedId, edgedId;
    double splitAt = -1.0, fadedSeconds = -1.0, edgedSeconds = -1.0;
    bool fadedIn = false, fadedAlone = false, edgedIn = false;
    int movedTo = -1;
    juce::String said;

    ui::WaveformEditorComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value) { written.emplace_back (address, value); };
    actions.say = [&] (const juce::String& sentence) { if (sentence.isNotEmpty()) said = sentence; };
    actions.splitSection = [&] (const std::string& cue, double at) { splitCue = cue; splitAt = at; };
    actions.joinSection = [&] (const std::string& id) { joined = id; };
    actions.moveSection = [&] (const std::string& id, int index) { moved = id; movedTo = index; };
    actions.removeSection = [&] (const std::string& id, bool) { removed = id; };
    actions.freezeEdit = [&] (const std::string& cue) { frozen = cue; };
    actions.unfreezeEdit = [&] (const std::string& cue) { unfrozen = cue; };
    actions.fadeSection = [&] (const std::string& id, bool inSide, double seconds, bool alone)
    { fadedId = id; fadedIn = inSide; fadedSeconds = seconds; fadedAlone = alone; };
    actions.edgeSection = [&] (const std::string& id, bool inSide, double seconds)
    { edgedId = id; edgedIn = inSide; edgedSeconds = seconds; };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 260);

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 30.0;
    reading.editable = true;
    reading.sections = { { "SEC00001", 0, 0.0, 10.0, 0.0, 0.01 },
                         { "SEC00002", 1, 10.0, 20.0, 0.0, 0.01 },
                         { "SEC00003", 2, 20.0, 30.0, -6.0, 0.2 } };
    editor.show (reading, nullptr);

    auto* split = buttonTipped (editor, "Splits the sound");
    auto* remove = buttonTipped (editor, "Removes the picked");
    auto* join = buttonTipped (editor, "Joins the picked");
    auto* freeze = buttonTipped (editor, "Freezes the edit");
    REQUIRE (split != nullptr);
    REQUIRE (remove != nullptr);
    REQUIRE (join != nullptr);
    REQUIRE (freeze != nullptr);

    CHECK (split->isVisible());
    CHECK (split->isEnabled());
    CHECK_FALSE (remove->isEnabled());    // nothing picked
    CHECK_FALSE (join->isEnabled());
    CHECK_FALSE (freeze->isEnabled());    // the render is not there yet
    CHECK (freeze->getButtonText() == "Freeze");
    CHECK (editor.pickedSectionIndex() == static_cast<std::size_t> (-1));

    const auto row = editor.sectionsRow();
    REQUIRE_FALSE (row.isEmpty());
    CHECK (row.getRight() <= 1000 - 360 - 12);

    reading.render.state = "done";
    editor.show (reading, nullptr);
    CHECK (freeze->isEnabled());

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto mouse = [&] (juce::Point<float> at, int clicks, bool dragged, juce::ModifierKeys mods)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, mods, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now,
                                 clicks, dragged);
    };
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const auto xOf = [&] (double seconds) { return editor.pointPosition ({ seconds, 0.0 }).x; };
    const auto rowY = static_cast<float> (row.getCentreY());
    const auto rulerY = static_cast<float> (editor.getHeight() - 3);

    //  A press on the verse picks it: Remove and Join wake - the verse and the chorus are still one in the file.
    editor.mouseDown (mouse ({ xOf (15.0), rowY }, 1, false, left));
    editor.mouseUp (mouse ({ xOf (15.0), rowY }, 1, false, left));
    CHECK (editor.pickedSectionIndex() == 1u);
    CHECK (remove->isEnabled());
    CHECK (join->isEnabled());
    join->onClick();
    CHECK (joined == "SEC00002");
    remove->onClick();
    CHECK (removed == "SEC00002");

    //  Split at the playhead, placed by a press in the ruler at five seconds; on a cut, a word and nothing sent.
    editor.mouseDown (mouse ({ xOf (5.0), rulerY }, 1, false, left));
    editor.mouseUp (mouse ({ xOf (5.0), rulerY }, 1, false, left));
    split->onClick();
    CHECK (splitCue == "CUE00001");
    CHECK (splitAt == doctest::Approx (5.0).epsilon (0.02));

    splitCue.clear();
    editor.mouseDown (mouse ({ xOf (10.0), rulerY }, 1, false, left));
    editor.mouseUp (mouse ({ xOf (10.0), rulerY }, 1, false, left));
    split->onClick();
    CHECK (splitCue.empty());
    CHECK (said.contains ("already a cut"));

    /*  The chorus carried before the intro from the LOWER HALF of the bar with
        Ctrl/Cmd: one move, on release (§82, AUE - a plain drag slides). Away
        from its middle, where its volume is held. */
    const auto lowerY = static_cast<float> (editor.barBounds().getBottom() - editor.barBounds().getHeight() / 4);
    const juce::ModifierKeys leftCommand { juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier };
    editor.mouseDown (mouse ({ xOf (22.0), lowerY }, 1, false, leftCommand));
    editor.mouseDrag (mouse ({ xOf (12.0), lowerY }, 1, true, leftCommand));
    editor.mouseDrag (mouse ({ xOf (1.0), lowerY }, 1, true, leftCommand));
    editor.mouseUp (mouse ({ xOf (1.0), lowerY }, 1, true, leftCommand));
    CHECK (moved == "SEC00003");
    CHECK (movedTo == 0);

    //  The row above selects time now, and moves nothing.
    moved.clear();
    editor.mouseDown (mouse ({ xOf (25.0), rowY }, 1, false, left));
    editor.mouseDrag (mouse ({ xOf (12.0), rowY }, 1, true, left));
    editor.mouseUp (mouse ({ xOf (12.0), rowY }, 1, true, left));
    CHECK (moved.empty());
    CHECK (said.contains ("selection"));

    /*  THE BAR'S HANDLES (55.9): the chorus's fade in dragged from its top
        handle a third of a second into it - one section.fade of two thirds
        on release, centred on the join, its partner with it; with Shift,
        alone. */
    {
        const auto at = editor.gripPosition (model::Grip::fadeIn, 2);
        editor.mouseDown (mouse (at, 1, false, left));
        editor.mouseDrag (mouse ({ xOf (20.35), at.y }, 1, true, left));
        CHECK (said.contains ("fade in"));
        editor.mouseUp (mouse ({ xOf (20.35), at.y }, 1, true, left));
        CHECK (fadedId == "SEC00003");
        CHECK (fadedIn);
        CHECK (fadedSeconds == doctest::Approx (0.7).epsilon (0.15));
        CHECK_FALSE (fadedAlone);

        const juce::ModifierKeys leftShift { juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier };
        editor.mouseDown (mouse (at, 1, false, leftShift));
        editor.mouseDrag (mouse ({ xOf (20.5), at.y }, 1, true, leftShift));
        editor.mouseUp (mouse ({ xOf (20.5), at.y }, 1, true, leftShift));
        CHECK (fadedAlone);
    }

    //  The cut between the verse and the chorus rolled a second later from the foot.
    {
        const auto at = editor.gripPosition (model::Grip::edgeIn, 2);
        editor.mouseDown (mouse (at, 1, false, left));
        editor.mouseDrag (mouse ({ xOf (21.0), at.y }, 1, true, left));
        editor.mouseUp (mouse ({ xOf (21.0), at.y }, 1, true, left));
        CHECK (edgedId == "SEC00003");
        CHECK (edgedIn);
        CHECK (edgedSeconds == doctest::Approx (21.0).epsilon (0.01));
    }

    //  The intro's volume dragged down to six decibels under: a trim, written once.
    {
        const auto at = editor.gripPosition (model::Grip::volume, 0);
        const auto bar = editor.barBounds();
        const auto y = static_cast<float> (bar.getBottom())
                         - static_cast<float> (model::laneHeightFor (-6.0) * bar.getHeight());
        written.clear();
        editor.mouseDown (mouse (at, 1, false, left));
        editor.mouseDrag (mouse ({ at.x, y }, 1, true, left));
        editor.mouseUp (mouse ({ at.x, y }, 1, true, left));
        REQUIRE (written.size() == 1u);
        CHECK (written.back().first == "/godot/section/SEC00001/trim");
        CHECK (wfg::osc::parseDouble (written.back().second).value_or (0.0) == doctest::Approx (-6.0).epsilon (0.1));
    }

    //  Freeze; frozen, Unfreeze in its place, and a drag sends nothing and says why.
    freeze->onClick();
    CHECK (frozen == "CUE00001");

    reading.frozen = true;
    reading.editable = false;
    reading.editSource = "bed.wav";
    editor.show (reading, nullptr);
    CHECK (freeze->getButtonText() == "Unfreeze");
    CHECK (freeze->isEnabled());
    CHECK_FALSE (split->isEnabled());

    moved.clear();
    editor.mouseDown (mouse ({ xOf (22.0), lowerY }, 1, false, left));
    editor.mouseDrag (mouse ({ xOf (1.0), lowerY }, 1, true, left));
    editor.mouseUp (mouse ({ xOf (1.0), lowerY }, 1, true, left));
    CHECK (moved.empty());
    CHECK (said.contains ("frozen"));

    freeze->onClick();
    CHECK (unfrozen == "CUE00001");

    //  Locked: everything greyed.
    reading.frozen = false;
    reading.editSource.clear();
    reading.locked = true;
    editor.show (reading, nullptr);
    CHECK_FALSE (split->isEnabled());
    CHECK_FALSE (freeze->isEnabled());

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        reading.locked = false;
        reading.editable = true;
        editor.show (reading, nullptr);
        editor.mouseDown (mouse ({ xOf (15.0), rowY }, 1, false, left));
        editor.mouseUp (mouse ({ xOf (15.0), rowY }, 1, false, left));

        juce::Image canvas (juce::Image::ARGB, editor.getWidth(), editor.getHeight(), true);
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, true);

        const auto file = juce::File (dir).getChildFile ("waveform-sections.png");
        file.getParentDirectory().createDirectory();
        file.deleteFile();
        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());
        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (canvas, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }

    /*  A HAP MOVIE HAS THE ROW, live (§55.5); a preview has it greyed, its
        buttons answering with the words to convert it; one not read yet says
        so; a still has none. */
    model::FootReading movie;
    movie.subject = { model::Subject::Kind::waveform, "CUE00002" };
    movie.cueKind = "video";
    movie.movie = true;
    movie.file = "movie.mov";
    movie.fileLength = 60.0;
    movie.codec = "Hap1";
    movie.frameRate = 25.0;
    movie.hapMovie = true;
    movie.editable = true;
    editor.show (movie, nullptr);
    CHECK_FALSE (editor.sectionsRow().isEmpty());
    CHECK (split->isVisible());
    CHECK (split->isEnabled());
    CHECK (freeze->getButtonText() == "Freeze");

    movie.codec = "avc1";
    movie.hapMovie = false;
    movie.editable = false;
    movie.editWords = "Convert the movie to HAP to edit it (Show > Convert the movie to HAP)";
    editor.show (movie, nullptr);
    CHECK_FALSE (editor.sectionsRow().isEmpty());
    CHECK (split->isVisible());
    CHECK_FALSE (split->isEnabled());
    CHECK_FALSE (freeze->isEnabled());
    said.clear();
    split->onClick();
    CHECK (said == juce::String (movie.editWords));
    CHECK (splitCue != "CUE00002");   // nothing sent for the movie

    movie.codec.clear();
    movie.editWords = "Reading the movie - the row wakes once Go.dot has read its frames";
    editor.show (movie, nullptr);
    said.clear();
    split->onClick();
    CHECK (said == juce::String (movie.editWords));

    model::FootReading still;
    still.subject = { model::Subject::Kind::waveform, "CUE00003" };
    still.cueKind = "video";
    still.notice = "Nothing to show here for a picture: only an audio cue or a movie has a waveform and ranges.";
    editor.show (still, nullptr);
    CHECK (editor.sectionsRow().isEmpty());
    CHECK_FALSE (split->isVisible());
}

TEST_CASE ("waveform: a frozen edit draws its bounce whole, once the analyser has read it")
{
    /*  The author, 2026-10-17: "Freezing the file doesn't show the frozen
        audio's waveform and spectral colours." The bounce had no analysis yet
        when the panel first drew it, and that empty answer was kept; and the
        sections kept for Unfreeze laid the bounce's picture at their SOURCE
        seconds - here twenty to thirty, past the bounce's end. */
    ui::WaveformEditorComponent editor (model::Theme {}, {});
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 260);

    auto pyramid = std::make_shared<wfg::audio::TimbrePyramid>();
    pyramid->sampleRate = 48000;
    pyramid->samples = 48000ull * 20ull;

    for (const auto count : { 512, 256, 128, 64 })
    {
        std::vector<wfg::audio::timbre::Frame> level;

        for (auto at = 0; at < count; ++at)
        {
            wfg::audio::timbre::Frame frame;
            frame.peak = 220;
            frame.saturation = 180;
            frame.lightness = 160;
            level.push_back (frame);
        }

        pyramid->levels.push_back (std::move (level));
    }

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed (edit).wav";
    reading.editSource = "bed.wav";
    reading.frozen = true;
    reading.fileLength = 20.0;
    reading.sections = { { "SEC00001", 0, 0.0, 10.0, 0.0, 0.01 },
                         { "SEC00002", 1, 20.0, 30.0, 0.0, 0.01 } };

    const auto paint = [&editor]
    {
        juce::Image canvas (juce::Image::RGB, 1000, 260, true, juce::SoftwareImageType());
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, false);
        return canvas;
    };

    //  Not analysed yet.
    auto noBounce = std::make_shared<wfg::audio::MediaRecords>();
    editor.show (reading, noBounce);
    const auto before = paint();

    //  Analysed: the same panel, nothing else moved.
    auto withBounce = std::make_shared<wfg::audio::MediaRecords>();
    wfg::audio::MediaRecord record;
    record.seconds = 20.0;
    record.contentHash = "bounce";
    record.pyramid = pyramid;
    withBounce->emplace ("bed (edit).wav", record);

    editor.show (reading, withBounce);
    const auto after = paint();

    const auto bar = editor.barBounds();
    const auto changedIn = [&] (int fromX, int toX)
    {
        int changed = 0;

        for (int y = bar.getY(); y < bar.getBottom(); ++y)
            for (int x = fromX; x < toX; ++x)
                if (before.getPixelAt (x, y) != after.getPixelAt (x, y))
                    ++changed;

        return changed;
    };

    //  The wave is drawn, and across the whole bar - its second half too, which the source's seconds missed.
    const auto quarter = bar.getWidth() / 4;
    CHECK (changedIn (bar.getX(), bar.getX() + quarter) > 100);
    CHECK (changedIn (bar.getRight() - quarter, bar.getRight()) > 100);
}

TEST_CASE ("waveform: the top half selects time and the lower half a section; x splits, Backspace leaves silence, Shift+Backspace closes up; the wheel bends a fade (namespace draft §55.9)")
{
    std::string splitCue, spanCue, removed, curvedId;
    double splitAt = -1.0, spanFrom = -1.0, spanTo = -1.0, curve = 99.0;
    bool ripple = false, leftGap = false, curvedIn = false, curvedAlone = false;
    int deletes = 0;
    juce::String said;

    ui::WaveformEditorComponent::Actions actions;
    actions.say = [&] (const juce::String& sentence) { if (sentence.isNotEmpty()) said = sentence; };
    actions.splitSection = [&] (const std::string& cue, double at) { splitCue = cue; splitAt = at; };
    actions.splitSpan = [&] (const std::string& cue, double from, double to) { spanCue = cue; spanFrom = from; spanTo = to; };
    actions.deleteSpan = [&] (const std::string& cue, double from, double to, bool closeUp)
    { spanCue = cue; spanFrom = from; spanTo = to; ripple = closeUp; ++deletes; };
    actions.removeSection = [&] (const std::string& id, bool leaveGap) { removed = id; leftGap = leaveGap; };
    actions.curveSection = [&] (const std::string& id, bool inSide, double value, bool alone)
    { curvedId = id; curvedIn = inSide; curve = value; curvedAlone = alone; };

    std::string movedId;
    int movedTo = -1;
    actions.moveSection = [&] (const std::string& id, int index) { movedId = id; movedTo = index; };

    std::string slidId;
    double slidBy = 0.0;
    actions.slideSection = [&] (const std::string& id, double seconds) { slidId = id; slidBy = seconds; };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 260);

    //  The intro, then the chorus at a real join at ten seconds, then the verse.
    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 30.0;
    reading.editable = true;
    reading.sections = { { "SEC00001", 0, 0.0, 10.0, 0.0, 0.0, 0.4 },
                         { "SEC00003", 1, 20.0, 30.0, 0.0, 0.4, 0.01 },
                         { "SEC00002", 2, 10.0, 20.0, 0.0, 0.01, 0.0 } };
    editor.show (reading, nullptr);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto mouse = [&] (juce::Point<float> at, bool dragged, juce::ModifierKeys mods)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, mods, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now, 1, dragged);
    };
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const auto xOf = [&] (double seconds) { return editor.pointPosition ({ seconds, 0.0 }).x; };
    const auto bar = editor.barBounds();
    const auto topY = static_cast<float> (bar.getY() + bar.getHeight() / 3);
    const auto lowY = static_cast<float> (bar.getBottom() - bar.getHeight() / 3);

    //  A SELECTION across the top half, from twelve to eighteen seconds.
    editor.mouseDown (mouse ({ xOf (12.0), topY }, false, left));
    editor.mouseDrag (mouse ({ xOf (15.0), topY }, true, left));
    editor.mouseDrag (mouse ({ xOf (18.0), topY }, true, left));
    editor.mouseUp (mouse ({ xOf (18.0), topY }, true, left));
    REQUIRE (editor.selectionShown().has_value());
    CHECK (editor.selectionShown()->first == doctest::Approx (12.0).epsilon (0.01));
    CHECK (editor.selectionShown()->second == doctest::Approx (18.0).epsilon (0.01));
    CHECK (said.contains ("selection"));

    //  x splits at both ends in one step; Backspace deletes it, leaving silence, and lets it go.
    CHECK (editor.keyPressed (juce::KeyPress ('x')));
    CHECK (spanCue == "CUE00001");
    CHECK (spanFrom == doctest::Approx (12.0).epsilon (0.01));
    CHECK (spanTo == doctest::Approx (18.0).epsilon (0.01));
    CHECK (deletes == 0);

    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::backspaceKey)));
    CHECK (deletes == 1);
    CHECK_FALSE (ripple);
    CHECK_FALSE (editor.selectionShown().has_value());

    //  Shift+Backspace on a new one closes up.
    editor.mouseDown (mouse ({ xOf (22.0), topY }, false, left));
    editor.mouseDrag (mouse ({ xOf (26.0), topY }, true, left));
    editor.mouseUp (mouse ({ xOf (26.0), topY }, true, left));
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::backspaceKey, juce::ModifierKeys::shiftModifier, 0)));
    CHECK (deletes == 2);
    CHECK (ripple);

    //  A press in the top half that does not drag: no selection, the playhead there; x then splits at it.
    editor.mouseDown (mouse ({ xOf (23.0), topY }, false, left));
    editor.mouseUp (mouse ({ xOf (23.0), topY }, false, left));
    CHECK_FALSE (editor.selectionShown().has_value());
    CHECK (editor.playhead() == doctest::Approx (23.0).epsilon (0.01));
    CHECK (editor.keyPressed (juce::KeyPress ('x')));
    CHECK (splitAt == doctest::Approx (23.0).epsilon (0.01));

    /*  A DRAG IN THE LOWER HALF SLIDES, WHAT FOLLOWS WITH IT (the author,
        2026-10-18; §82, AUD): the last section four seconds later, one
        section.slide on release; the first three seconds later, the two after
        it pushed on; the middle one three seconds earlier, beneath the first. */
    editor.mouseDown (mouse ({ xOf (27.0), lowY }, false, left));
    editor.mouseDrag (mouse ({ xOf (29.0), lowY }, true, left));
    editor.mouseDrag (mouse ({ xOf (31.0), lowY }, true, left));
    CHECK (said.contains ("what follows with it"));
    editor.mouseUp (mouse ({ xOf (31.0), lowY }, true, left));
    CHECK (slidId == "SEC00002");
    CHECK (slidBy == doctest::Approx (4.0).epsilon (0.01));

    editor.mouseDown (mouse ({ xOf (3.0), lowY }, false, left));
    editor.mouseDrag (mouse ({ xOf (6.0), lowY }, true, left));
    editor.mouseUp (mouse ({ xOf (6.0), lowY }, true, left));
    CHECK (slidId == "SEC00001");
    CHECK (slidBy == doctest::Approx (3.0).epsilon (0.01));

    editor.mouseDown (mouse ({ xOf (16.0), lowY }, false, left));
    editor.mouseDrag (mouse ({ xOf (14.0), lowY }, true, left));
    editor.mouseDrag (mouse ({ xOf (13.0), lowY }, true, left));
    CHECK (said.contains ("beneath section 1"));
    editor.mouseUp (mouse ({ xOf (13.0), lowY }, true, left));
    CHECK (slidId == "SEC00003");
    CHECK (slidBy == doctest::Approx (-3.0).epsilon (0.01));

    /*  AND WITH CTRL/CMD, CARRIED PAST ITS NEIGHBOUR'S MIDDLE IT TAKES THAT
        PLACE (§82, AUE): the first carried to the end is one move. */
    const juce::ModifierKeys leftCommand { juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier };
    slidId.clear();
    editor.mouseDown (mouse ({ xOf (3.0), lowY }, false, leftCommand));
    editor.mouseDrag (mouse ({ xOf (20.0), lowY }, true, leftCommand));
    editor.mouseDrag (mouse ({ xOf (29.0), lowY }, true, leftCommand));
    CHECK (said.contains ("to place 3 of 3"));
    editor.mouseUp (mouse ({ xOf (29.0), lowY }, true, leftCommand));
    CHECK (slidId.empty());
    CHECK (movedId == "SEC00001");
    CHECK (movedTo == 2);

    //  THE LOWER HALF picks the section under it; Backspace leaves its silence, Shift+Backspace closes up.
    editor.mouseDown (mouse ({ xOf (13.0), lowY }, false, left));
    editor.mouseUp (mouse ({ xOf (13.0), lowY }, false, left));
    CHECK (editor.pickedSectionIndex() == 1u);
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::deleteKey)));
    CHECK (removed == "SEC00003");
    CHECK (leftGap);

    editor.mouseDown (mouse ({ xOf (27.0), lowY }, false, left));
    editor.mouseUp (mouse ({ xOf (27.0), lowY }, false, left));
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::backspaceKey, juce::ModifierKeys::shiftModifier, 0)));
    CHECK (removed == "SEC00002");
    CHECK_FALSE (leftGap);

    //  Nothing picked and nothing selected: a word.
    said.clear();
    CHECK (editor.keyPressed (juce::KeyPress (juce::KeyPress::backspaceKey)));
    CHECK (said.contains ("pick a section"));

    //  The window's keys go on to the window: Space for GO, Ctrl with anything.
    CHECK_FALSE (editor.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK_FALSE (editor.keyPressed (juce::KeyPress ('x', juce::ModifierKeys::commandModifier, 0)));

    /*  THE WHEEL over the chorus's fade in, just after the join: a notch a
        tenth, both sides, one write once it settles; with Shift, this side alone. */
    juce::MouseWheelDetails wheel {};
    wheel.deltaY = 0.5f;
    editor.mouseWheelMove (mouse ({ xOf (10.15), topY }, false, {}), wheel);
    editor.mouseWheelMove (mouse ({ xOf (10.15), topY }, false, {}), wheel);
    CHECK (said.contains ("curve"));
    CHECK (curvedId.empty());   // nothing until it settles
    editor.settleWheel();
    CHECK (curvedId == "SEC00003");
    CHECK (curvedIn);
    CHECK (curve == doctest::Approx (0.2));
    CHECK_FALSE (curvedAlone);

    wheel.deltaY = -0.5f;
    editor.mouseWheelMove (mouse ({ xOf (9.85), topY }, false, juce::ModifierKeys::shiftModifier), wheel);
    editor.settleWheel();
    CHECK (curvedId == "SEC00001");
    CHECK_FALSE (curvedIn);
    CHECK (curve == doctest::Approx (-0.1));
    CHECK (curvedAlone);

    /*  A CURVE BENT AND ANOTHER CUE SHOWN before it settles is written, not
        thrown away (audit 2026-12-02); and one bent as the panel closes. */
    curvedId.clear();
    wheel.deltaY = 0.5f;
    editor.mouseWheelMove (mouse ({ xOf (10.15), topY }, false, {}), wheel);
    REQUIRE (curvedId.empty());
    auto another = reading;
    another.subject = { model::Subject::Kind::waveform, "CUE00002" };

    /*  The other cue's sections are its own (proofread 2026-12-02): with the
        same identifiers under both, this passed just the same when the curve
        was written to the cue shown AFTER - the mistake it is here to catch. */
    for (auto& section : another.sections)
        section.id = "OTH" + section.id.substr (3);

    editor.show (another, nullptr);
    CHECK (curvedId == "SEC00003");
    CHECK (curvedIn);
    editor.show (reading, nullptr);

    {
        ui::WaveformEditorComponent closing (model::Theme {}, actions);
        closing.setRightColumn (360, 12);
        closing.setSize (1000, 260);
        closing.show (reading, nullptr);
        curvedId.clear();
        closing.mouseWheelMove (mouse ({ xOf (10.15), topY }, false, {}), wheel);
        REQUIRE (curvedId.empty());
    }

    CHECK (curvedId == "SEC00003");

    //  Under the lock, the keys refuse in words and send nothing.
    reading.editable = false;
    reading.locked = true;
    editor.show (reading, nullptr);
    spanCue.clear();
    said.clear();
    editor.mouseDown (mouse ({ xOf (12.0), topY }, false, left));
    editor.mouseDrag (mouse ({ xOf (18.0), topY }, true, left));
    editor.mouseUp (mouse ({ xOf (18.0), topY }, true, left));
    CHECK (editor.keyPressed (juce::KeyPress ('x')));
    CHECK (spanCue.empty());
    CHECK (said.contains ("locked"));
}

TEST_CASE ("waveform: the right-click menus - the playhead's, a selection's, a marker's; a double click selects between marks and Shift takes in more (namespace draft §81)")
{
    /*  The author, 2026-10-18: on the playhead "Set to start; Set to end; Add
        marker; Add new slice; Split", on a range "Set start and end; Make new
        slices; Trim; Remove", and a double click between markers selecting.
        A menu cannot be clicked here, so what a right click offers is asked of
        `menuFor` and a line done by `choose`, as `pickLaneAt` stands in for the
        lane's menu. */
    std::string spanCue, sliceCue, markerCue, markerName, removedMarker, setAddress, setValue, cutCue, deleteCue;
    double spanStart = 99.0, spanEnd = 99.0, sliceFrom = -1.0, sliceTo = -1.0, sliceLength = -1.0;
    double markerAt = -1.0, splitAt = -1.0, sectionAt = -1.0, wholeAt = -1.0, wholeLength = -1.0;
    double cutFrom = -1.0, cutTo = -1.0, deleteFrom = -1.0, deleteTo = -1.0;
    int sliceCount = 0, spans = 0;
    bool ripple = false;
    juce::String said;

    ui::WaveformEditorComponent::Actions actions;
    actions.say = [&] (const juce::String& sentence) { if (sentence.isNotEmpty()) said = sentence; };
    actions.set = [&] (const std::string& address, const std::string& value) { setAddress = address; setValue = value; };
    actions.spanRanges = [&] (const std::string& cue, double start, double end) { spanCue = cue; spanStart = start; spanEnd = end; ++spans; };
    actions.sliceSpan = [&] (const std::string& cue, double from, double to, int count, double length)
    { sliceCue = cue; sliceFrom = from; sliceTo = to; sliceCount = count; sliceLength = length; };
    actions.createMarker = [&] (const std::string& cue, double at, const std::string& name) { markerCue = cue; markerAt = at; markerName = name; };
    actions.removeMarker = [&] (const std::string& id) { removedMarker = id; };
    actions.splitRange = [&] (const std::string&, double at) { splitAt = at; };
    actions.splitWhole = [&] (const std::string&, double at, double length) { wholeAt = at; wholeLength = length; };
    actions.splitSection = [&] (const std::string&, double at) { sectionAt = at; };
    actions.splitSpan = [&] (const std::string& cue, double from, double to) { cutCue = cue; cutFrom = from; cutTo = to; };
    actions.deleteSpan = [&] (const std::string& cue, double from, double to, bool closeUp)
    { deleteCue = cue; deleteFrom = from; deleteTo = to; ripple = closeUp; };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 260);

    //  Two slices, ten seconds each, and a marker at fifteen.
    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 30.0;
    reading.editable = true;
    reading.launcherSlots = 8;
    reading.ranges = { { "RNG00001", "", 0.0, 10.0, 1, false, 0 }, { "RNG00002", "", 10.0, 20.0, 1, false, 1 } };
    reading.markers = { { "MRK00001", "Marker 1", 15.0 } };
    editor.show (reading, nullptr);

    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto mouse = [&] (juce::Point<float> at, bool dragged, juce::ModifierKeys mods, int clicks)
    {
        const auto now = juce::Time::getCurrentTime();
        return juce::MouseEvent (source, at, mods, juce::MouseInputSource::defaultPressure,
                                 0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now, clicks, dragged);
    };
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };
    const juce::ModifierKeys shifted { juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::shiftModifier };
    const auto xOf = [&] (double seconds) { return editor.pointPosition ({ seconds, 0.0 }).x; };
    const auto bar = editor.barBounds();

    //  In the top half, well away from the lane's unity line, where a double click would add a point.
    const auto unityY = editor.pointPosition ({ 0.0, 0.0 }).y;
    const auto highY = static_cast<float> (bar.getY()) + static_cast<float> (bar.getHeight()) * 0.22f;
    const auto lowerTopY = static_cast<float> (bar.getY()) + static_cast<float> (bar.getHeight()) * 0.42f;
    const auto topY = std::abs (highY - unityY) > std::abs (lowerTopY - unityY) ? highY : lowerTopY;

    using Line = ui::WaveformEditorComponent::MenuLine;
    using Lines = std::vector<Line>;
    const auto at = [&] (double seconds) { return juce::Point<int> (juce::roundToInt (xOf (seconds)), juce::roundToInt (topY)); };

    //  THE PLAYHEAD'S MENU, the playhead brought to the click first (ATV).
    //  Over a slice, that slice's lines after the playhead's (namespace draft §173).
    CHECK (editor.menuFor (at (5.0)) == Lines { Line::setToStart, Line::setToEnd, Line::addMarker, Line::addSlice, Line::split,
                                                Line::cutSlice, Line::nextSameLength, Line::loopForever, Line::pingPong,
                                                Line::repeats });
    CHECK (editor.playhead() == doctest::Approx (5.0).epsilon (0.01));
    CHECK (ui::WaveformEditorComponent::wordsFor (Line::addSlice) == "Add new slice");

    editor.choose (Line::setToStart);
    CHECK (spanCue == "CUE00001");
    CHECK (spanStart == doctest::Approx (5.0).epsilon (0.01));
    CHECK (spanEnd < 0.0);

    editor.choose (Line::setToEnd);
    CHECK (spanStart < 0.0);
    CHECK (spanEnd == doctest::Approx (5.0).epsilon (0.01));

    editor.choose (Line::addMarker);
    CHECK (markerCue == "CUE00001");
    CHECK (markerAt == doctest::Approx (5.0).epsilon (0.01));
    CHECK (markerName == "Marker 2");

    editor.choose (Line::addSlice);
    CHECK (splitAt == doctest::Approx (5.0).epsilon (0.01));

    editor.choose (Line::split);
    CHECK (sectionAt == doctest::Approx (5.0).epsilon (0.01));

    //  Past the last slice, Set to start would leave nothing: said, and not sent.
    spans = 0;
    editor.menuFor (at (25.0));
    editor.choose (Line::setToStart);
    CHECK (spans == 0);
    CHECK (said.contains ("nothing would be left"));

    //  A DOUBLE CLICK in the top half selects between the marks either side: the join at ten, the marker at fifteen.
    editor.mouseDown (mouse (at (12.0).toFloat(), false, left, 1));
    editor.mouseUp (mouse (at (12.0).toFloat(), false, left, 1));
    editor.mouseDown (mouse (at (12.0).toFloat(), false, left, 2));
    editor.mouseDoubleClick (mouse (at (12.0).toFloat(), false, left, 2));
    editor.mouseUp (mouse (at (12.0).toFloat(), false, left, 2));
    REQUIRE (editor.selectionShown().has_value());
    CHECK (editor.selectionShown()->first == doctest::Approx (10.0));
    CHECK (editor.selectionShown()->second == doctest::Approx (15.0));

    //  Shift+click on an interval further on takes in everything to it.
    editor.mouseDown (mouse (at (25.0).toFloat(), false, shifted, 1));
    editor.mouseUp (mouse (at (25.0).toFloat(), false, shifted, 1));
    REQUIRE (editor.selectionShown().has_value());
    CHECK (editor.selectionShown()->first == doctest::Approx (10.0));
    CHECK (editor.selectionShown()->second == doctest::Approx (30.0));

    //  THE SELECTION'S MENU, inside it.
    CHECK (editor.menuFor (at (12.0)) == Lines { Line::setStartAndEnd, Line::makeSlices, Line::trim, Line::remove });

    editor.choose (Line::setStartAndEnd);
    CHECK (spanStart == doctest::Approx (10.0));
    CHECK (spanEnd == doctest::Approx (30.0));

    editor.makeSlices (4);
    CHECK (sliceCue == "CUE00001");
    CHECK (sliceFrom == doctest::Approx (10.0));
    CHECK (sliceTo == doctest::Approx (30.0));
    CHECK (sliceCount == 4);
    CHECK (sliceLength == doctest::Approx (30.0));
    CHECK (said.contains ("4 slices"));

    //  More than the audio was built with room for: made, and said.
    editor.makeSlices (12);
    CHECK (sliceCount == 12);
    CHECK (said.contains ("Apply while stopped"));

    //  Nought, or slices under a hundredth of a second: said, not sent.
    sliceCount = 0;
    editor.makeSlices (0);
    CHECK (sliceCount == 0);

    editor.choose (Line::trim);
    CHECK (cutCue == "CUE00001");
    CHECK (cutFrom == doctest::Approx (10.0));
    CHECK (cutTo == doctest::Approx (30.0));

    //  Remove closes the gap (the author's pick, ATU), and lets the selection go.
    editor.choose (Line::remove);
    CHECK (deleteCue == "CUE00001");
    CHECK (deleteFrom == doctest::Approx (10.0));
    CHECK (deleteTo == doctest::Approx (30.0));
    CHECK (ripple);
    CHECK_FALSE (editor.selectionShown().has_value());

    //  A MARKER'S MENU, on its diamond: renamed, taken away.
    const auto flag = editor.markerFlag ("MRK00001");
    REQUIRE (flag.has_value());
    CHECK (editor.menuFor (*flag) == Lines { Line::renameMarker, Line::removeMarker });
    editor.renameMarker ("The slam");
    CHECK (setAddress == "/godot/marker/MRK00001/name");
    CHECK (setValue == "The slam");
    editor.choose (Line::removeMarker);
    CHECK (removedMarker == "MRK00001");

    //  Dragged by its diamond, written once, on release.
    setAddress.clear();
    editor.mouseDown (mouse (flag->toFloat(), false, left, 1));
    editor.mouseDrag (mouse ({ xOf (17.0), static_cast<float> (flag->y) }, true, left, 1));
    CHECK (setAddress.empty());
    editor.mouseUp (mouse ({ xOf (17.0), static_cast<float> (flag->y) }, true, left, 1));
    CHECK (setAddress == "/godot/marker/MRK00001/at");
    CHECK (wfg::osc::parseDouble (setValue).value_or (-1.0) == doctest::Approx (17.0).epsilon (0.01));

    //  A CUE WITH NO RANGES: Add new slice cuts the whole of it in two; an end before its start is refused.
    reading.ranges.clear();
    reading.markers.clear();
    reading.startOffset = 2.0;
    editor.show (reading, nullptr);
    editor.menuFor (at (8.0));
    editor.choose (Line::addSlice);
    CHECK (wholeAt == doctest::Approx (8.0).epsilon (0.01));
    CHECK (wholeLength == doctest::Approx (30.0));

    spans = 0;
    editor.menuFor (at (1.0));
    editor.choose (Line::setToEnd);
    CHECK (spans == 0);
    CHECK (said.contains ("before where the cue starts"));

    //  Under the lock, nothing is sent and the words say why.
    reading.locked = true;
    reading.editable = false;
    editor.show (reading, nullptr);
    markerCue.clear();
    editor.menuFor (at (6.0));
    editor.choose (Line::addMarker);
    CHECK (markerCue.empty());
    CHECK (said.contains ("locked"));
}

TEST_CASE ("waveform: one curve copied from the picker goes onto a curve of its own kind, on this cue or another; every curve goes as the foot's part (namespace draft 174)")
{
    /*  The author, 2026-12-19: "Can we also copy/paste an automation curve
        from one send to another send and also all curves from one cue to
        another cue." The one curve is kept by the panel, past this editor -
        here by the test, as the panel keeps it. */
    std::optional<model::CurveClip> kept;
    std::vector<std::pair<std::string, std::string>> sets;
    std::string copiedPart, pastedPart;
    juce::String said;

    ui::WaveformEditorComponent::Actions actions;
    actions.say = [&] (const juce::String& sentence) { if (sentence.isNotEmpty()) said = sentence; };
    actions.set = [&] (const std::string& address, const std::string& value) { sets.emplace_back (address, value); };
    actions.keepCurve = [&] (const model::CurveClip& clip) { kept = clip; };
    actions.keptCurve = [&] { return kept; };
    actions.copyPart = [&] (const std::string& part) { copiedPart = part; };
    actions.pastePart = [&] (const std::string& part) { pastedPart = part; };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 260);

    //  Two sends: the reverb's level has a curve, the delay's has none; the delay has a pan lane.
    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "Rain";
    reading.cueKind = "media";
    reading.file = "rain.wav";
    reading.fileLength = 30.0;
    reading.editable = true;
    reading.sendLanes = { { "SND00001", "Reverb", { { 0.0, -6.0 }, { 4.0, -20.0 } }, "MIX00001", 0.0, {}, "", 0.0 },
                          { "SND00002", "Delay", {}, "MIX00002", 0.0, {}, "pan", 0.0 } };
    editor.show (reading, nullptr);

    //  The reverb's level copied: a level curve, said by name.
    editor.pickLaneAt (0);
    CHECK (editor.curveKind() == "level");
    editor.copyCurve();
    REQUIRE (kept.has_value());
    CHECK (kept->kind == "level");
    CHECK (kept->name == "Send to Reverb");
    CHECK (kept->points.size() == 2);

    //  Onto the delay's level: written there, whole.
    editor.pickLaneAt (1);
    editor.pasteCurve();
    REQUIRE (! sets.empty());
    CHECK (sets.back().first == model::sendLaneAddress ("SND00002"));
    CHECK (sets.back().second == model::writeLane (kept->points));
    CHECK (said.contains ("pasted onto Send to Delay"));

    //  Not onto the delay's pan: another kind, refused in words, nothing sent.
    sets.clear();
    editor.pickLaneAt (1, true);
    CHECK (editor.curveKind() == "pan");
    editor.pasteCurve();
    CHECK (sets.empty());
    CHECK (said.contains ("not this kind of curve"));

    //  Onto the cue's own level, which is a level too.
    editor.pickLaneAt (-1);
    editor.pasteCurve();
    REQUIRE (! sets.empty());
    CHECK (sets.back().first == model::laneAddress ("CUE00001"));

    //  Another cue's editor takes it too: the curve was kept outside this one.
    ui::WaveformEditorComponent other (model::Theme {}, actions);
    other.setRightColumn (360, 12);
    other.setSize (1000, 260);
    reading.subject = { model::Subject::Kind::waveform, "CUE00002" };
    reading.cueName = "Wind";
    other.show (reading, nullptr);
    other.pickLaneAt (1);
    sets.clear();
    other.pasteCurve();
    REQUIRE (! sets.empty());
    CHECK (sets.back().first == model::sendLaneAddress ("SND00002"));
    CHECK (said.contains ("of Rain"));

    //  Under the lock nothing is sent.
    reading.locked = true;
    other.show (reading, nullptr);
    sets.clear();
    other.pasteCurve();
    CHECK (sets.empty());
    CHECK (said.contains ("locked"));

    //  A curve with no points has nothing to copy, and says so.
    other.pickLaneAt (1);
    kept.reset();
    other.copyCurve();
    CHECK_FALSE (kept.has_value());
}

TEST_CASE ("waveform: a slice's own menu, the empty part after the last, the arrows that measure them, and the beat grid (namespace draft 173)")
{
    /*  The author, 2026-12-19: "Make it a right click contextual option for
        the slice under the mouse pointer. Add another item to make the next
        slice the same lenght too next slice. And add looping too", "put a add
        slice contextual option on the empty section to the right of the
        waveform with the options to either make it match the previous slice
        lenght or to split the remainder in N sections", and the arrows:
        "show temporarily of double ended arrows with the duration of the
        slices on the waveform and fade them out after a couple of seconds". */
    std::vector<std::pair<std::string, std::string>> sets;
    std::string sliceCue;
    double sliceFrom = -1.0, sliceTo = -1.0, madeIn = -1.0, madeOut = -1.0;
    int sliceCount = 0, made = 0;
    juce::String said;

    ui::WaveformEditorComponent::Actions actions;
    actions.say = [&] (const juce::String& sentence) { if (sentence.isNotEmpty()) said = sentence; };
    actions.set = [&] (const std::string& address, const std::string& value) { sets.emplace_back (address, value); };
    actions.sliceSpan = [&] (const std::string& cue, double from, double to, int count, double)
    { sliceCue = cue; sliceFrom = from; sliceTo = to; sliceCount = count; };
    actions.createRange = [&] (const std::string&, double in, double out) { madeIn = in; madeOut = out; ++made; };

    ui::WaveformEditorComponent editor (model::Theme {}, actions);
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 260);

    //  Two slices, four and six seconds, in a thirty-second file.
    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "The bed";
    reading.cueKind = "media";
    reading.file = "bed.wav";
    reading.fileLength = 30.0;
    reading.editable = true;
    reading.launcherSlots = 8;
    reading.ranges = { { "RNG00001", "", 0.0, 4.0, 1, false, 0 }, { "RNG00002", "", 4.0, 10.0, 2, false, 1 } };
    editor.show (reading, nullptr);

    const auto bar = editor.barBounds();
    const auto y = bar.getY() + bar.getHeight() / 5;
    const auto at = [&] (double seconds) { return juce::Point<int> (juce::roundToInt (editor.pointPosition ({ seconds, 0.0 }).x), y); };

    using Line = ui::WaveformEditorComponent::MenuLine;
    const auto offers = [] (const std::vector<Line>& lines, Line line) { return std::find (lines.begin(), lines.end(), line) != lines.end(); };

    //  THE FIRST SLICE: the next one made its length, and measured - the same length, not short.
    REQUIRE (offers (editor.menuFor (at (2.0)), Line::nextSameLength));
    editor.choose (Line::nextSameLength);
    REQUIRE (! sets.empty());
    CHECK (sets.back().first == "/godot/range/RNG00002/out");
    CHECK (wfg::osc::parseDouble (sets.back().second).value_or (-1.0) == doctest::Approx (8.0));
    REQUIRE (editor.measuresShown().size() == 2);
    CHECK_FALSE (editor.measuresShown()[1].shorter);

    //  Its loops: for ever, ping-pong, and a count asked for.
    editor.menuFor (at (2.0));
    editor.choose (Line::loopForever);
    CHECK (sets.back() == std::make_pair (std::string ("/godot/range/RNG00001/loops"), std::string ("0")));
    editor.choose (Line::pingPong);
    CHECK (sets.back() == std::make_pair (std::string ("/godot/range/RNG00001/pingPong"), std::string ("true")));
    editor.setRepeats (3);
    CHECK (sets.back() == std::make_pair (std::string ("/godot/range/RNG00001/loops"), std::string ("3")));

    //  Cut into equal slices: the slice's own span, and an arrow a slice.
    editor.menuFor (at (2.0));
    editor.cutSlice (4);
    CHECK (sliceCue == "CUE00001");
    CHECK (sliceFrom == doctest::Approx (0.0));
    CHECK (sliceTo == doctest::Approx (4.0));
    CHECK (sliceCount == 4);
    CHECK (editor.measuresShown().size() == 4);

    //  THE LAST SLICE: a new one after it, the same length.
    const auto last = editor.menuFor (at (7.0));
    CHECK (offers (last, Line::newSameLength));
    CHECK_FALSE (offers (last, Line::nextSameLength));
    editor.choose (Line::newSameLength);
    CHECK (made == 1);
    CHECK (madeIn == doctest::Approx (10.0));
    CHECK (madeOut == doctest::Approx (16.0));

    //  THE EMPTY PART after it: as long as the previous one, or the rest split.
    const auto rest = editor.menuFor (at (20.0));
    CHECK (offers (rest, Line::addAsPrevious));
    CHECK (offers (rest, Line::splitRest));
    CHECK_FALSE (offers (rest, Line::cutSlice));
    editor.choose (Line::addAsPrevious);
    CHECK (made == 2);
    CHECK (madeIn == doctest::Approx (10.0));

    editor.splitRest (5);
    CHECK (sliceFrom == doctest::Approx (10.0));
    CHECK (sliceTo == doctest::Approx (30.0));
    CHECK (sliceCount == 5);
    CHECK (said.contains ("to the end of the file"));

    //  Too little file left for the whole length: to the end, measured short, and said.
    reading.fileLength = 13.0;
    editor.show (reading, nullptr);
    editor.menuFor (at (7.0));
    editor.choose (Line::newSameLength);
    CHECK (madeOut == doctest::Approx (13.0));
    REQUIRE (editor.measuresShown().size() == 2);
    CHECK (editor.measuresShown()[1].shorter);
    CHECK (said.contains ("short"));

    //  THE TABLE'S ARROW ON THE LAST ROW makes the next slice too, and draws the same arrows.
    reading.fileLength = 30.0;
    editor.show (reading, nullptr);
    editor.showMeasures ({});
    ui::RangeTableComponent* table = nullptr;

    for (int k = 0; table == nullptr && k < editor.getNumChildComponents(); ++k)
        table = dynamic_cast<ui::RangeTableComponent*> (editor.getChildComponent (k));

    REQUIRE (table != nullptr);
    auto* arrow = table->copyButton (1);
    REQUIRE (arrow != nullptr);
    CHECK (arrow->isEnabled());
    made = 0;
    arrow->onClick();
    CHECK (made == 1);
    CHECK (madeIn == doctest::Approx (10.0));
    CHECK (editor.measuresShown().size() == 2);

    //  Under the lock nothing is sent.
    reading.locked = true;
    editor.show (reading, nullptr);
    made = 0;
    editor.menuFor (at (7.0));
    editor.choose (Line::newSameLength);
    CHECK (made == 0);
    CHECK (said.contains ("locked"));

    //  THE BEAT GRID: none without a tempo; the show's on a cue that keeps to it (BTJ).
    reading.locked = false;
    editor.show (reading, nullptr);
    CHECK (editor.gridShown().empty());
    reading.gridBpm = 120.0;
    reading.gridBeatsPerBar = 4;
    editor.show (reading, nullptr);
    const auto grid = editor.gridShown();
    REQUIRE (! grid.empty());
    CHECK (grid.front().seconds == doctest::Approx (0.0));   // from the first slice's in-point
    CHECK (grid.front().bar);
    CHECK (grid.front().barNumber == 1);
}

TEST_CASE ("waveform: a movie's strip and its cuts follow the edit - each slot the file's picture where its section is, each cut where the material went (§55.5)")
{
    /*  A thirty-second movie of three shots - red, green, blue, ten seconds
        each - cut into [20,30] then [0,10]: the bar is twenty seconds long,
        blue on the left and red on the right; the file's cut at 24 s, a
        dissolve, is drawn at 4 s and the playhead snaps to it; the cut at 10 s
        is an edge of neither section and is not on the bar. With
        WFG_SNAPSHOT_DIR set, waveform-movie-edit.png as well. */
    ui::WaveformEditorComponent editor (model::Theme {}, {});
    editor.setRightColumn (360, 12);
    editor.setSize (1000, 260);

    auto strip = std::make_shared<wfg::video::strip::MovieStrip>();
    strip->duration = 30.0;
    strip->width = 1920;
    strip->height = 1080;

    const std::uint8_t colours[3][3] { { 255, 0, 0 }, { 0, 255, 0 }, { 0, 0, 255 } };

    for (int n = 0; n < 3; ++n)
    {
        wfg::video::strip::Thumbnail picture;
        picture.seconds = 10.0 * n;
        picture.width = wfg::video::strip::thumbnailWidth;
        picture.height = 45;

        for (int pixel = 0; pixel < picture.width * picture.height; ++pixel)
            picture.rgb.insert (picture.rgb.end(), { colours[n][0], colours[n][1], colours[n][2] });

        strip->thumbnails.push_back (std::move (picture));
    }

    strip->cuts = { { 10.0, 0.5, false }, { 24.0, 0.4, true } };

    auto records = std::make_shared<wfg::audio::MediaRecords>();
    wfg::audio::MediaRecord record;
    record.seconds = 30.0;
    record.strip = strip;
    (*records)["movie.mov"] = record;

    model::FootReading reading;
    reading.subject = { model::Subject::Kind::waveform, "CUE00001" };
    reading.cueName = "Movie";
    reading.cueKind = "video";
    reading.movie = true;
    reading.file = "movie.mov";
    reading.fileLength = 20.0;   // the edit's length, as the tree's duration says it
    reading.codec = "Hap1";
    reading.frameRate = 25.0;
    reading.hapMovie = true;
    reading.editable = true;
    reading.sections = { { "SEC00001", 0, 20.0, 30.0, 0.0, 0.01 },
                         { "SEC00002", 1, 0.0, 10.0, 0.0, 0.4 } };
    editor.show (reading, records);

    juce::Image canvas (juce::Image::RGB, 1000, 260, true, juce::SoftwareImageType());
    {
        juce::Graphics g (canvas);
        editor.paintEntireComponent (g, false);
    }

    /*  The pictures are laid a slot at a time, each the file's picture at the
        second its slot's left edge maps to, so the switch from blue to red
        lands on a slot's edge: blue begins in the left half and runs no
        further than red begins, red reaches into the right half, and the
        second shot - green - is nowhere, not being in the edit. */
    auto leftmostBlue = canvas.getWidth(), rightmostBlue = -1, leftmostRed = canvas.getWidth(), rightmostRed = -1;
    auto blue = 0, red = 0, green = 0;

    for (int y = 0; y < canvas.getHeight(); ++y)
        for (int x = 0; x < canvas.getWidth(); ++x)
        {
            const auto colour = canvas.getPixelAt (x, y);

            if (colour.getBlue() > 240 && colour.getRed() < 20 && colour.getGreen() < 20)
            {
                ++blue;
                leftmostBlue = std::min (leftmostBlue, x);
                rightmostBlue = std::max (rightmostBlue, x);
            }
            else if (colour.getRed() > 240 && colour.getGreen() < 20 && colour.getBlue() < 20)
            {
                ++red;
                leftmostRed = std::min (leftmostRed, x);
                rightmostRed = std::max (rightmostRed, x);
            }
            else if (colour.getGreen() > 240 && colour.getRed() < 20 && colour.getBlue() < 20)
                ++green;
        }

    const auto midBar = (1000 - 360 - 12) / 2;
    INFO ("blue " << leftmostBlue << ".." << rightmostBlue << ", red " << leftmostRed << ".." << rightmostRed << ", green " << green);
    CHECK (blue > 1000);
    CHECK (red > 1000);
    CHECK (leftmostBlue < midBar);
    CHECK (rightmostBlue < leftmostRed);
    CHECK (rightmostRed > midBar);
    CHECK (green == 0);

    //  THE PLAYHEAD SNAPS TO THE CUT WHERE THE EDIT PUT IT, and not to one that is not on the bar.
    const auto source = juce::Desktop::getInstance().getMainMouseSource();
    const juce::ModifierKeys left { juce::ModifierKeys::leftButtonModifier };

    const auto pressRuler = [&] (double seconds)
    {
        const auto at = juce::Point<float> (editor.pointPosition ({ seconds, 0.0 }).x + 4.0f,
                                            static_cast<float> (editor.getHeight() - 3));
        const auto now = juce::Time::getCurrentTime();
        const juce::MouseEvent event (source, at, left, juce::MouseInputSource::defaultPressure,
                                      0.0f, 0.0f, 0.0f, 0.0f, &editor, &editor, now, at, now, 1, false);
        editor.mouseDown (event);
        editor.mouseUp (event);
        return editor.playhead();
    };

    CHECK (pressRuler (4.0) == doctest::Approx (4.0).epsilon (1.0e-9));
    CHECK (pressRuler (10.0) != doctest::Approx (10.0).epsilon (1.0e-9));
    CHECK (pressRuler (10.0) > 10.0);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const juce::File file { juce::File (dir).getChildFile ("waveform-movie-edit.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (canvas, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

//==============================================================================
/*  A MESSAGE'S VALUES ONE UNDER ANOTHER, AND THE NUMBERS AS WIDE AS THE LAST
    (namespace draft §103). The author, 2026-10-22: a WFS-DIY dump of 64 inputs
    is more than 6,000 messages, and the numbers' column showed "60"; and a
    second value's cross was hidden under the curves on the right. */
TEST_CASE ("osc messages: a message's values go one under another, and the numbers are as wide as the last (§103)")
{
    ui::OscMessagesComponent::Actions actions;

    const auto cueOf = [] (int messages)
    {
        auto reading = std::make_shared<model::OscMessagesReading>();
        reading->cueId = "CUE00001";

        for (int n = 0; n < messages; ++n)
        {
            model::OscMessageRow row;
            row.id = n == 0 ? std::string {} : "M" + std::to_string (10000000 + n).substr (1);
            row.base = n == 0 ? std::string ("/godot/cue/CUE00001/") : "/godot/message/" + row.id + "/";
            row.address = "/remoteInput/positionX";
            row.value = n % 2 == 0 ? "i:1 f:0.5 f:2" : "f:0.5";
            row.args = n % 2 == 0 ? std::vector<model::OscArgument> { { 'i', "1", true, {} }, { 'f', "0.5", true, {} },
                                                                      { 'f', "2", true, {} } }
                                  : std::vector<model::OscArgument> { { 'f', "0.5", true, {} } };
            reading->rows.push_back (std::move (row));
        }

        return std::shared_ptr<const model::OscMessagesReading> (reading);
    };

    ui::OscMessagesComponent small (model::Theme {}, actions);
    small.setSize (800, 400);
    small.show (cueOf (2));

    ui::OscMessagesComponent big (model::Theme {}, actions);
    big.setSize (800, 400);
    big.show (cueOf (6400));

    //  Three values, three lines: the next message starts under the last of them.
    REQUIRE (small.valueBox (0, 2) != nullptr);
    REQUIRE (small.addressBox (1) != nullptr);
    CHECK (small.valueBox (0, 2)->getX() == small.valueBox (0, 0)->getX());
    CHECK (small.addressBox (1)->getY() > small.valueBox (0, 2)->getY());

    //  Every value's cross where the first one's is, in the table's width and not past it.
    REQUIRE (small.removeValue (0, 2) != nullptr);
    CHECK (small.removeValue (0, 2)->getRight() == small.removeValue (0, 0)->getRight());
    CHECK (small.removeValue (0, 2)->getRight() <= 800);
    CHECK (small.removeMessage (0)->getRight() <= 800);

    //  Four digits want more room than one: the address starts further right.
    REQUIRE (big.addressBox (0) != nullptr);
    CHECK (big.addressBox (0)->getX() > small.addressBox (0)->getX());

    //  Scrolled to the end, lines of two heights and all: the last messages have their rows.
    auto* port = static_cast<juce::Viewport*> (nullptr);

    for (auto* child : big.getChildren())
        if (auto* found = dynamic_cast<juce::Viewport*> (child))
            port = found;

    REQUIRE (port != nullptr);
    CHECK (port->getViewedComponent()->getHeight() > 6400 * small.addressBox (0)->getHeight());
    port->setViewPosition (0, port->getViewedComponent()->getHeight() - port->getHeight());

    CHECK (big.rowsMade() < 80u);
    CHECK (big.addressBox (0) == nullptr);
    REQUIRE (big.addressBox (6399) != nullptr);
    REQUIRE (big.valueBox (6398, 2) != nullptr);
    CHECK (big.valueBox (6398, 2)->getY() < big.addressBox (6399)->getY());
}

//==============================================================================
/*  A MESSAGE'S ADDRESS FROM ITS DEVICE'S TREE (namespace draft §56, AEP): the
    arrow beside the address asks for the menu with the row it writes and the
    address it holds, and the menu is the tree nested - a submenu per part that
    holds others, an item per node, the current one ticked. */
TEST_CASE ("osc messages: a cue of 7,500 messages has components for the rows in view, made again as it scrolls (§88)")
{
    /*  The author's snapshot of seventy inputs was 5,300 messages, nine
        components each, refreshed every pass and taken down one by one: the
        window's thread spun for minutes. Now a few dozen rows have components,
        whatever the cue holds, and the same reading shown twice does nothing. */
    std::vector<std::pair<std::string, std::string>> written;

    ui::OscMessagesComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& value) { written.emplace_back (address, value); };

    auto reading = std::make_shared<model::OscMessagesReading>();
    reading->cueId = "CUE00001";

    for (int n = 0; n < 7500; ++n)
    {
        model::OscMessageRow row;
        row.id = n == 0 ? std::string {} : "M" + std::to_string (10000000 + n).substr (1);
        row.base = n == 0 ? std::string ("/godot/cue/CUE00001/") : "/godot/message/" + row.id + "/";
        row.address = "/wfs/input/" + std::to_string (n / 100 + 1) + "/p" + std::to_string (n % 100);
        row.value = "f:0.5";
        row.args = { { 'f', "0.5", true, {} } };
        reading->rows.push_back (std::move (row));
    }

    const std::shared_ptr<const model::OscMessagesReading> shared = reading;

    ui::OscMessagesComponent table (model::Theme {}, actions);
    table.setSize (1100, 400);
    table.show (shared);

    CHECK (table.rowsMade() < 80u);
    REQUIRE (table.addressBox (0) != nullptr);
    CHECK (table.addressBox (0)->getText() == "/wfs/input/1/p0");
    CHECK (table.addressBox (7000) == nullptr);

    //  The same object again: nothing made, nothing moved.
    auto* before = table.addressBox (3);
    table.show (shared);
    CHECK (table.addressBox (3) == before);

    //  Scrolled near the end: the rows there have components, and still only a few dozen do.
    auto* port = static_cast<juce::Viewport*> (nullptr);

    for (auto* child : table.getChildren())
        if (auto* found = dynamic_cast<juce::Viewport*> (child))
            port = found;

    REQUIRE (port != nullptr);
    port->setViewPosition (0, port->getViewedComponent()->getHeight() - port->getHeight());

    CHECK (table.rowsMade() < 80u);
    CHECK (table.addressBox (0) == nullptr);
    REQUIRE (table.addressBox (7499) != nullptr);
    CHECK (table.addressBox (7499)->getText() == "/wfs/input/75/p99");

    //  And a row there writes its own message.
    REQUIRE (table.valueBox (7490, 0) != nullptr);
    table.valueBox (7490, 0)->setText ("0.25", juce::sendNotificationSync);
    REQUIRE (written.size() == 1u);
    CHECK (written.front() == std::pair<std::string, std::string> { reading->rows[7490].base + "value", "f:0.25" });
}

TEST_CASE ("osc messages: the arrow beside an address asks for its device's tree, built as nested menus")
{
    std::vector<std::pair<std::string, std::string>> asked;
    ui::OscMessagesComponent::Actions actions;
    actions.chooseAddress = [&] (const std::string& row, const std::string& current, juce::Component&)
    { asked.emplace_back (row, current); };

    model::OscMessagesReading reading;
    reading.cueId = "CUE00001";

    model::OscMessageRow own;
    own.base = "/godot/cue/CUE00001/";
    own.address = "/wfs/input/1/positionX";
    own.value = "f:0";
    own.args = { { 'f', "0", true, {} } };

    model::OscMessageRow further;
    further.id = "M3SS4G01";
    further.base = "/godot/message/M3SS4G01/";
    further.address = "/wfs/input/2/positionY";
    further.value = "f:1";
    further.args = { { 'f', "1", true, {} } };

    reading.rows = { own, further };

    ui::OscMessagesComponent table (model::Theme {}, actions);
    table.setSize (1100, 160);
    table.show (reading);

    REQUIRE (table.pickAddress (1) != nullptr);
    table.pickAddress (1)->onClick();
    REQUIRE (asked.size() == 1u);
    CHECK (asked.front() == std::pair<std::string, std::string> { "/godot/message/M3SS4G01/address",
                                                                  "/wfs/input/2/positionY" });

    const std::vector<model::TreeMenuItem> items {
        { "input", {}, { { "1", {}, { { "positionX", "/wfs/input/1/positionX", {} } } },
                         { "2", {}, { { "positionY", "/wfs/input/2/positionY", {} } } } } },
        { "snapshot", {}, { { "load", "/wfs/input/snapshot/load", {} } } } };

    std::vector<std::string> addresses;
    const auto menu = ui::OscMessagesComponent::menuOf (items, "/wfs/input/2/positionY", addresses);
    CHECK (addresses == std::vector<std::string> { "/wfs/input/1/positionX", "/wfs/input/2/positionY",
                                                   "/wfs/input/snapshot/load" });

    int ticked = 0;
    int submenus = 0;

    for (juce::PopupMenu::MenuItemIterator item (menu, true); item.next();)
    {
        if (item.getItem().subMenu != nullptr)
            ++submenus;

        if (item.getItem().isTicked)
            ticked = item.getItem().itemID;
    }

    CHECK (submenus == 4);
    CHECK (ticked == 2);
}

TEST_CASE ("run pane: a time group's row says the code it follows, and a chasing member how far out of step it is")
{
    /*  Namespace draft §60 (TG.10, the implementer's words accepted by the
        author as offered): the group's row says "LTC 01:02:03:04", the clock's
        "clock 20:15:03"; a member that chases "3 ms out", and the engine's
        word while it catches up - beside the name, where a mic run says its
        channel, before its speed. Painted too, and with WFG_SNAPSHOT_DIR set,
        run-pane-timegroup.png. */
    const auto run = [] (const char* runId, const char* name, const char* kind, std::string words, int depth)
    {
        model::RunRow row;
        row.id = runId;
        row.cueId = std::string ("CUE") + runId;
        row.cueName = name;
        row.kind = kind;
        row.state = "playing";
        row.position = "12.2";
        row.seconds = 12.16;
        row.liveWords = std::move (words);
        row.depth = depth;
        return row;
    };

    auto catching = run ("RUNTG003", "Wind", "media", model::chaseWords ("catching", -12.6), 1);
    catching.rate = 1.01;

    const std::vector<model::RunRow> rows {
        run ("RUNTG001", "Show code", "group", model::followsWords ("ltc", { "running", "01:02:03:04", "25", 1.0 }, -1), 0),
        run ("RUNTG002", "Rain", "media", model::chaseWords ("inStep", 3.2), 1),
        catching,
        run ("RUNTG004", "Bell", "media", model::chaseWords ("free", 0.0), 1),
        run ("RUNTG005", "Doors", "group", model::followsWords ("clock", {}, ((20LL * 60 + 15) * 60 + 3) * 1000), 0) };

    ui::RunPaneComponent pane (model::Theme {}, {});
    pane.setSize (450, 260);
    pane.show (rows, {});

    CHECK (pane.besideOf (0) == "LTC 01:02:03:04");
    CHECK (pane.besideOf (1) == "3 ms out");
    CHECK (pane.besideOf (2) == juce::String::fromUTF8 ("13 ms out \xc2\xb7 catching \xc2\xb7 \xc3\x97" "1.01"));
    CHECK (pane.besideOf (3).isEmpty());
    CHECK (pane.besideOf (4) == "clock 20:15:03");
    CHECK (pane.besideOf (5).isEmpty());

    /*  AND THE PICTURE AGREES: a chaser three milliseconds out and one twelve
        out paint differently, and a code that moved paints a different row. */
    const auto painted = [] (const std::vector<model::RunRow>& drawn)
    {
        ui::RunPaneComponent one (model::Theme {}, {});
        one.setSize (450, 60);
        one.show (drawn, {});

        juce::Image canvas (juce::Image::ARGB, 450, 60, true);
        juce::Graphics g (canvas);
        one.paintEntireComponent (g, false);
        return canvas;
    };

    const auto differ = [] (const juce::Image& a, const juce::Image& b)
    {
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                if (a.getPixelAt (x, y) != b.getPixelAt (x, y))
                    return true;

        return false;
    };

    CHECK (differ (painted ({ run ("RUNTG006", "Rain", "media", model::chaseWords ("inStep", 3.0), 0) }),
                   painted ({ run ("RUNTG006", "Rain", "media", model::chaseWords ("inStep", 12.0), 0) })));
    CHECK (differ (painted ({ run ("RUNTG007", "Code", "group", "LTC 01:02:03:04", 0) }),
                   painted ({ run ("RUNTG007", "Code", "group", "LTC 01:02:03:05", 0) })));

    juce::Image canvas (juce::Image::ARGB, 450, 260, true);
    juce::Graphics g (canvas);
    pane.paintEntireComponent (g, false);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto picture = pane.createComponentSnapshot (pane.getLocalBounds());
        const juce::File file { juce::File (dir).getChildFile ("run-pane-timegroup.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
        MESSAGE ("wrote " << file.getFullPathName().toStdString());
    }
}

TEST_CASE ("cue list: F and Shift+F, once per key-down, and a flag drawn left of a flagged cue's kind")
{
    /*  Namespace draft §63 (the author, 2026-10-15). With WFG_SNAPSHOT_DIR set,
        cue-list-flags.png. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);
    const auto sound = document.createCue (list.id, 0, "media", "Thunder").id;
    REQUIRE (document.createCue (list.id, 1, "memo", "Note").ok);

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

    int chosen = 0, lastGo = 0;

    ui::CueListComponent::Actions actions;
    actions.flagChosen = [&] { ++chosen; };
    actions.flagLastGo = [&] { ++lastGo; };

    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 200);
    cues.show (show, {}, {});

    //  F is the picked cues', Shift+F the last GO's; a held key repeats and is one press.
    CHECK (cues.keyPressed (juce::KeyPress ('f', 0, 0)));
    CHECK (cues.keyPressed (juce::KeyPress ('f', 0, 0)));
    CHECK (chosen == 1);

    cues.keyStateChanged (false);       // no key is down in a test
    CHECK (cues.keyPressed (juce::KeyPress ('f', juce::ModifierKeys::shiftModifier, 0)));
    CHECK (lastGo == 1);
    CHECK (chosen == 1);

    //  Ctrl/⌘-F is not a flag: it is left for a find.
    cues.keyStateChanged (false);
    CHECK_FALSE (cues.keyPressed (juce::KeyPress ('f', juce::ModifierKeys::commandModifier, 0)));
    CHECK (chosen == 1);
    CHECK (lastGo == 1);

    const auto paint = [&cues]
    {
        juce::Image canvas (juce::Image::ARGB, 900, 200, true, juce::SoftwareImageType());
        juce::Graphics g (canvas);
        cues.paintEntireComponent (g, false);
        return canvas;
    };

    const auto before = paint();
    cues.setFlags ({ sound });
    const auto after = paint();

    /*  THE FLAG IS IN ITS CELL JUST LEFT OF THE KIND (the author, 2026-10-15):
        everything that changed is inside that cell - the name, the kind and
        the times are as they were - and some of it in the flag's own colour. */
    const auto unit = juce::roundToInt (theme.type * 7.0);
    const auto kindLeft = 900 - unit / 2 - (3 * 6 + 8) * unit;
    const auto flagLeft = kindLeft - 2 * unit;
    const auto flagColour = model::colourFromHex ("#FF9330");
    REQUIRE (flagColour.has_value());

    int changedInFlagCell = 0, changedElsewhere = 0, inFlagColour = 0;

    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 900; ++x)
            if (before.getPixelAt (x, y) != after.getPixelAt (x, y))
            {
                (x >= flagLeft && x < kindLeft ? changedInFlagCell : changedElsewhere)++;

                if (after.getPixelAt (x, y).getARGB() == static_cast<juce::uint32> (*flagColour))
                    ++inFlagColour;
            }

    CHECK (changedInFlagCell > 0);
    CHECK (changedElsewhere == 0);
    CHECK (inFlagColour > 0);

    //  Taken off, the row is as it was.
    cues.setFlags ({});
    const auto again = paint();
    int stillChanged = 0;

    for (int y = 0; y < 200; ++y)
        for (int x = 0; x < 900; ++x)
            if (before.getPixelAt (x, y) != again.getPixelAt (x, y))
                ++stillChanged;

    CHECK (stillChanged == 0);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        cues.setFlags ({ sound });
        const juce::File file { juce::File (dir).getChildFile ("cue-list-flags.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        juce::PNGImageFormat png;
        png.writeImageToStream (paint(), out);
    }
}

TEST_CASE ("inspector: the key line takes the next key, refuses the show's own, and Esc lets it go")
{
    /*  Namespace draft §74, AQK, AQW: a key chosen in the window is the key
        pressed on the page, and a key the show keeps is never a cue's. */
    std::vector<std::vector<std::string>> chosen;
    std::vector<std::string> cleared;

    ui::InspectorComponent::Actions actions;
    actions.setKey = [&] (const std::string& cue, const std::string& address, const std::string& key)
    {
        chosen.push_back ({ cue, address, key });
    };
    actions.clearKey = [&] (const std::string& trigger) { cleared.push_back (trigger); };

    ui::InspectorComponent inspector (model::Theme {}, actions);
    inspector.setSize (320, 200);

    model::Field key;
    key.name = "key";
    key.label = "Key";
    key.control = model::Control::keyCapture;
    key.writable = true;
    key.address = "/godot/trigger/KEYTRG01/key";
    key.value = "F6";

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "Door";
    inspection.kind = "media";
    inspection.count = 1;
    inspection.blocks.push_back ({ "key", { key } });
    inspector.show (inspection);

    //  Not listening, a key is nobody's here.
    CHECK_FALSE (inspector.keyPressed (juce::KeyPress (juce::KeyPress::F7Key)));

    inspector.listenForKey();
    REQUIRE (inspector.listeningForKey());

    //  GO's Space and an undo are the show's own: refused, and it goes on listening.
    CHECK (inspector.keyPressed (juce::KeyPress (juce::KeyPress::spaceKey)));
    CHECK (inspector.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::commandModifier, 0)));
    CHECK (inspector.listeningForKey());
    CHECK (chosen.empty());

    //  Mod+K is the cue's now, written to its trigger's row.
    CHECK (inspector.keyPressed (juce::KeyPress ('k', juce::ModifierKeys::commandModifier, 0)));
    CHECK_FALSE (inspector.listeningForKey());
    REQUIRE (chosen.size() == 1u);
    CHECK (chosen[0] == std::vector<std::string> { "CUE00001", "/godot/trigger/KEYTRG01/key", "Mod+K" });

    //  Esc lets it go, and chooses nothing - and stops nothing.
    inspector.listenForKey();
    CHECK (inspector.keyPressed (juce::KeyPress (juce::KeyPress::escapeKey)));
    CHECK_FALSE (inspector.listeningForKey());
    CHECK (chosen.size() == 1u);

    //  The cross takes the key away: the trigger, by its identifier.
    juce::TextButton* cross = nullptr;

    std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
    {
        for (auto* child : at.getChildren())
        {
            if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->getButtonText() == "x"
                  && button->getTooltip() == "Takes the key away")
                cross = button;

            walk (*child);
        }
    };

    walk (inspector);
    REQUIRE (cross != nullptr);
    cross->onClick();
    CHECK (cleared == std::vector<std::string> { "KEYTRG01" });

    //  The window's spelling of a key press, the page's.
    CHECK (ui::chordOfKey (juce::KeyPress (juce::KeyPress::F6Key)) == std::optional<std::string> ("F6"));
    CHECK (ui::chordOfKey (juce::KeyPress (juce::KeyPress::numberPad3)) == std::optional<std::string> ("Num3"));
    CHECK (ui::chordOfKey (juce::KeyPress ('1', juce::ModifierKeys::shiftModifier, 0)) == std::optional<std::string> ("Shift+1"));
    CHECK (ui::chordOfKey (juce::KeyPress (juce::KeyPress::leftKey, juce::ModifierKeys::altModifier, 0))
             == std::optional<std::string> ("Alt+ArrowLeft"));
    CHECK_FALSE (ui::chordOfKey (juce::KeyPress (',')).has_value());
}

TEST_CASE ("list tabs: one a list, the shown one lit, GO's marked, a cart in words, and a + while editable")
{
    /*  Namespace draft §74, AQM, AQS; drawn as words, no pill, the shown one
        in GO's yellow (§79, ATA). */
    std::vector<std::string> shown;
    std::vector<bool> made;

    ui::ListTabsComponent tabs (model::Theme {});
    tabs.setSize (600, 30);

    ui::ListTabsComponent::Actions actions;
    actions.show = [&] (const std::string& id) { shown.push_back (id); };
    actions.create = [&] (bool cart) { made.push_back (cart); };
    tabs.setActions (std::move (actions));

    const std::vector<model::ListTab> lists { { "MAIN0001", "Main", false }, { "CART0001", "Pads", true } };

    tabs.setTabs (lists, "CART0001", "MAIN0001", true);
    CHECK (tabs.wordsOf ("MAIN0001") == juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb8 Main")));
    CHECK (tabs.wordsOf ("CART0001") == juce::String (juce::CharPointer_UTF8 ("Pads \xc2\xb7 cart")));

    const auto lit = [&tabs] (const juce::String& words)
    {
        for (auto* child : tabs.getChildren())
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() == words)
                return button->getToggleState();

        return false;
    };

    CHECK (lit (juce::String (juce::CharPointer_UTF8 ("Pads \xc2\xb7 cart"))));
    CHECK_FALSE (lit (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb8 Main"))));

    /*  WHAT IS DRAWN (the author, 2026-10-17: "no pills. Highlight the
        selected cuelist or cart in yellow and keep the others light grey"):
        GO's yellow under the shown tab and nowhere under the other, and no
        button's fill behind either - the strip's own panel shows through. */
    {
        const model::Theme theme;
        const auto picture = tabs.createComponentSnapshot (tabs.getLocalBounds());
        const auto yellow = ui::Look::colour (theme, "go");
        const auto pill = ui::Look::colour (theme, "panel-high");

        const auto count = [&picture] (juce::Rectangle<int> area, juce::Colour colour)
        {
            int found = 0;

            for (int y = area.getY(); y < area.getBottom(); ++y)
                for (int x = area.getX(); x < area.getRight(); ++x)
                    if (picture.getPixelAt (x, y).getARGB() == colour.getARGB())
                        ++found;

            return found;
        };

        juce::Rectangle<int> shownTab, otherTab;

        for (auto* child : tabs.getChildren())
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() != "+")
                (button->getToggleState() ? shownTab : otherTab) = button->getBounds();

        REQUIRE (! shownTab.isEmpty());
        REQUIRE (! otherTab.isEmpty());
        CHECK (count (shownTab, yellow) > 0);
        CHECK (count (otherTab, yellow) == 0);
        CHECK (count (shownTab, pill) == 0);
        CHECK (count (otherTab, pill) == 0);
    }

    tabs.pressTab ("CART0001");
    tabs.pressNew (true);
    CHECK (shown == std::vector<std::string> { "CART0001" });
    CHECK (made == std::vector<bool> { true });

    /*  A TAB'S RIGHT-CLICK (§85): Remove - greyed on the show's last cue list,
        and saying why; live on a cart, and asking the window for it. */
    {
        std::vector<std::string> removed;
        ui::ListTabsComponent::Actions removing;
        removing.remove = [&removed] (const std::string& id) { removed.push_back (id); };
        tabs.setActions (std::move (removing));

        const auto removeLine = [&tabs] (const std::string& id)
        {
            auto menu = tabs.menuFor (id);
            juce::PopupMenu::MenuItemIterator lines (menu);

            while (lines.next())
                if (lines.getItem().text.startsWith ("Remove"))
                    return lines.getItem();

            return juce::PopupMenu::Item {};
        };

        CHECK_FALSE (removeLine ("MAIN0001").isEnabled);
        CHECK (removeLine ("MAIN0001").text.contains ("keeps one"));
        CHECK (removeLine ("CART0001").isEnabled);
        CHECK (removeLine ("CART0001").text == "Remove this cart");

        const auto line = removeLine ("CART0001");
        REQUIRE (line.action != nullptr);
        line.action();
        CHECK (removed == std::vector<std::string> { "CART0001" });
    }

    //  Under the lock, no +.
    const auto plusShowing = [&tabs]
    {
        for (auto* child : tabs.getChildren())
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() == "+")
                return button->isVisible();

        return false;
    };

    CHECK (plusShowing());
    tabs.setTabs (lists, "MAIN0001", "MAIN0001", false);
    CHECK_FALSE (plusShowing());
    CHECK (lit (juce::String (juce::CharPointer_UTF8 ("\xe2\x96\xb8 Main"))));
}

//==============================================================================
TEST_CASE ("inspector: a right-click on a number binds a control to it, for the show or this cue's runs, and unbinds")
{
    /*  Namespace draft §74, BD.11: one cue's number the dial could take offers
        a binding; one of the cue's own rows offers its runs too; the bindings
        on it are offered to be taken off. */
    std::vector<std::pair<std::string, std::string>> bound;
    std::vector<std::string> unbound;

    ui::InspectorComponent::Actions actions;
    actions.bind = [&] (const std::string& address, const std::string& cueId) { bound.emplace_back (address, cueId); };
    actions.boundTo = [] (const std::string& address)
    {
        std::vector<std::pair<std::string, std::string>> on;

        if (address == "/godot/cue/CUE00001/preWait")
            on.emplace_back ("BND00001", "Desk CC 7");

        return on;
    };
    actions.unbind = [&] (const std::string& bindingId) { unbound.push_back (bindingId); };

    ui::InspectorComponent inspector (model::Theme {}, actions);
    inspector.setSize (320, 240);

    const auto field = [] (std::string address, std::string name, std::string tags, std::string value)
    {
        model::Field made;
        made.address = std::move (address);
        made.name = name;
        made.label = std::move (name);
        made.typeTags = std::move (tags);
        made.value = std::move (value);
        made.writable = true;
        made.hasMinimum = made.hasMaximum = true;
        made.minimum = -120.0;
        made.maximum = 3600.0;
        return made;
    };

    model::Inspection inspection;
    inspection.cueId = "CUE00001";
    inspection.cueName = "The bed";
    inspection.kind = "media";
    inspection.count = 1;
    inspection.blocks.push_back ({ "what it is", { field ("/godot/cue/CUE00001/name", "name", "s", "The bed") } });
    inspection.blocks.push_back ({ "what it does", { field ("/godot/cue/CUE00001/preWait", "preWait", "d", "0.5"),
                                                     field ("/godot/send/SND00001/level", "send", "d", "-3") } });
    inspector.show (inspection);

    const auto boxSaying = [&inspector] (const juce::String& word) -> juce::Label*
    {
        juce::Label* found = nullptr;

        std::function<void (juce::Component&)> walk = [&] (juce::Component& at)
        {
            for (auto* child : at.getChildren())
            {
                if (auto* label = dynamic_cast<juce::Label*> (child))
                    if (label->getText() == word && found == nullptr)
                        found = label;

                walk (*child);
            }
        };

        walk (inspector);
        return found;
    };

    const auto offered = [] (juce::PopupMenu& menu)
    {
        std::vector<std::pair<juce::String, std::function<void()>>> items;
        juce::PopupMenu::MenuItemIterator item (menu);

        while (item.next())
            if (! item.getItem().isSeparator)
                items.emplace_back (item.getItem().text, item.getItem().action);

        return items;
    };

    auto* wait = boxSaying ("0.5");
    auto* send = boxSaying ("-3");
    auto* name = boxSaying ("The bed");
    REQUIRE (wait != nullptr);
    REQUIRE (send != nullptr);
    REQUIRE (name != nullptr);

    //  The cue's own wait: for the show, for its runs, and the binding on it taken off.
    auto menu = inspector.bindMenuFor (wait);
    REQUIRE (menu.has_value());
    auto items = offered (*menu);
    REQUIRE (items.size() == 3u);
    CHECK (items[0].first == "Bind a control to it");
    CHECK (items[1].first == "Bind a control to it while this cue runs");
    CHECK (items[2].first == "Unbind Desk CC 7");

    for (auto& [words, act] : items)
        act();

    CHECK (bound == std::vector<std::pair<std::string, std::string>> { { "/godot/cue/CUE00001/preWait", "" },
                                                                       { "/godot/cue/CUE00001/preWait", "CUE00001" } });
    CHECK (unbound == std::vector<std::string> { "BND00001" });

    //  A send's level is not one of the cue's own rows: for the show only.
    menu = inspector.bindMenuFor (send);
    REQUIRE (menu.has_value());
    items = offered (*menu);
    REQUIRE (items.size() == 1u);
    CHECK (items[0].first == "Bind a control to it");

    //  A word is no number to bind.
    CHECK_FALSE (inspector.bindMenuFor (name).has_value());
}

TEST_CASE ("menus: the poll leaves a menu be while it is open and for a moment after, then catches up")
{
    /*  The author, 2026-10-24: "sometimes selecting an item in a dropdown menu
        doesn't register and you have to click again". MenuHold.h: a pass that
        put the engine's value back between the popup shutting and `onChange`
        made the pick send the old value. */
    ui::MenuHold hold;
    CHECK_FALSE (hold.holds (false, 1000));      // never opened: the poll's

    CHECK (hold.holds (true, 2000));             // open
    CHECK (hold.holds (true, 2400));
    CHECK (hold.holds (false, 2420));            // shut, the pick on its way
    CHECK (hold.holds (false, 2400 + ui::MenuHold::holdMs - 1));
    CHECK_FALSE (hold.holds (false, 2400 + ui::MenuHold::holdMs));
}

//==============================================================================
namespace
{
    /*  A multichannel cue's reading, made by hand as the panel is handed it:
        a file of `channels` channels with a layout's own preset as its grid,
        to stereo. */
    model::FootReading channelsReading (const char* way, const char* layout, int channels, int width = 2)
    {
        model::FootReading reading;
        auto& out = reading.channels;

        out.valid = true;
        out.cueId = "CUE00001";
        out.way = way;
        out.fileChannels = channels;
        out.layout = layout;
        out.width = width;
        out.matrixOutputs = 8;
        out.matrixStart = 3;
        out.landing = std::min (channels, 6);
        out.says = "said";

        const auto grid = wfg::cue::mixdown::preset (layout, width, channels);
        out.laidOut = ! grid.empty();

        for (int row = 0; row < channels; ++row)
        {
            model::ChannelRow one;
            one.label = wfg::cue::mixdown::rowLabel (layout, row);

            if (out.laidOut)
            {
                one.left = grid[static_cast<std::size_t> (row * width)];
                one.right = width == 2 ? grid[static_cast<std::size_t> (row * width + 1)] : 0.0;
            }

            out.rows.push_back (one);
        }

        if (const auto* known = wfg::cue::mixdown::layoutNamed (layout))
        {
            out.field = known->field;
            out.aim = wfg::cue::mixdown::aimOf (layout, width, grid);

            for (const auto& place : known->places)
            {
                auto drawn = model::placeAt (place.azimuth, place.height ? 0.55 : 1.0);
                drawn.label = std::string (place.label);
                drawn.height = place.height;
                drawn.lfe = place.lfe;
                out.places.push_back (drawn);
            }
        }

        for (const auto& one : wfg::cue::mixdown::layouts())
            out.layouts.push_back ({ std::string (one.word), std::string (one.title), channels >= one.needs });

        return reading;
    }
}

TEST_CASE ("channels panel: the way, the layout, a level typed and an aim turned are each one write, and the lit way is marked")
{
    //  Namespace draft 156, MC.5: a multichannel cue's panel at the foot.
    std::vector<std::pair<std::string, std::string>> sets;
    std::vector<std::string> presets;

    ui::ChannelsPanelComponent::Actions actions;
    actions.set = [&] (const std::string& address, const std::string& text) { sets.emplace_back (address, text); };
    actions.preset = [&] (const std::string& cue, const std::string& layout, int width)
    {
        presets.push_back (cue + " " + layout + " " + std::to_string (width));
    };

    ui::ChannelsPanelComponent panel (model::Theme {}, actions);
    panel.setSize (1200, 260);

    SUBCASE ("mixed down: lit and marked, its layout chosen, and nothing written for being shown")
    {
        panel.show (channelsReading ("mixdown", "5.1", 6));

        CHECK (panel.mixdownButton().getToggleState());
        CHECK_FALSE (panel.matrixButton().getToggleState());
        CHECK (panel.mixdownButton().getButtonText().endsWith ("Mixed down"));
        CHECK (panel.mixdownButton().getButtonText() != "Mixed down");           // its mark, not its colour alone
        CHECK (panel.matrixButton().getButtonText() == "To the matrix");
        CHECK (panel.stereoButton().getToggleState());
        CHECK (panel.layoutMenu().getText() == "5.1");
        CHECK (panel.layoutMenu().isVisible());
        CHECK_FALSE (panel.startBar().isVisible());
        CHECK (panel.words() == "said");
        CHECK (sets.empty());
        CHECK (presets.empty());

        //  A layout the file has too few channels for is in the menu, and not to be had.
        const auto sevenOne = panel.layoutMenu().indexOfItemId (panel.layoutMenu().getNumItems());
        CHECK (sevenOne >= 0);
        bool anyOff = false;

        for (int item = 1; item <= panel.layoutMenu().getNumItems(); ++item)
            anyOff = anyOff || ! panel.layoutMenu().isItemEnabled (item);

        CHECK (anyOff);

        //  The lit way pressed again writes nothing; the other is one write.
        panel.mixdownButton().onClick();
        CHECK (sets.empty());
        panel.matrixButton().onClick();
        REQUIRE (sets.size() == 1);
        CHECK (sets[0] == std::pair<std::string, std::string> { "/godot/cue/CUE00001/multichannel", "matrix" });
    }

    SUBCASE ("a level typed in decibels is the grid with that one changed, and one that is no level writes nothing")
    {
        panel.show (channelsReading ("mixdown", "5.1", 6));

        //  The LFE, fourth channel, brought into the left at -10 dB.
        panel.typeLevel (3, 0, "-10");
        REQUIRE (sets.size() == 1);
        CHECK (sets[0].first == "/godot/cue/CUE00001/mixdown");
        CHECK (juce::String (sets[0].second).startsWith ("1 0 0 1 0.7071 0.7071 0.316"));

        panel.typeLevel (3, 0, "loud");
        panel.typeLevel (9, 0, "-3");
        CHECK (sets.size() == 1);

        panel.typeLevel (0, 0, "off");
        REQUIRE (sets.size() == 2);
        CHECK (juce::String (sets[1].second).startsWith ("0 0 0 1 "));
    }

    SUBCASE ("a layout chosen and mono asked for are the preset command, one step each")
    {
        panel.show (channelsReading ("mixdown", "5.1", 6));

        panel.layoutMenu().setSelectedItemIndex (0, juce::sendNotificationSync);       // the first: an Ambisonic field
        REQUIRE (presets.size() == 1);
        CHECK (presets[0] == "CUE00001 ambix 2");

        panel.monoButton().onClick();
        REQUIRE (presets.size() == 2);
        CHECK (presets[1] == "CUE00001 5.1 1");

        panel.stereoButton().onClick();                                                  // as it is: nothing
        CHECK (presets.size() == 2);
        CHECK (sets.empty());
    }

    SUBCASE ("an Ambisonic field: a level turned over, and the pair turned by a pointer on the graph")
    {
        panel.show (channelsReading ("mixdown", "ambix", 4));

        //  Y into the right is the level that is turned over: flipped, it is not.
        panel.flip (1, 1);
        REQUIRE (sets.size() == 1);
        CHECK (sets[0].second == "0.5 0.5 0.5 0.5 0 0 0 0");

        //  A pointer to the left of the middle: the pair faces left, a quarter turn.
        panel.aimToward (-1.0, 0.0, false);
        REQUIRE (sets.size() == 2);
        CHECK (sets[1] == std::pair<std::string, std::string> { "/godot/cue/CUE00001/mixdown", "0.5 0.5 0 0 0 0 -0.5 0.5" });

        //  With Shift, by fifteen degrees: a little left of ahead is fifteen.
        panel.aimToward (-0.3, 1.0, true);
        REQUIRE (sets.size() == 3);
        const auto grid = juce::StringArray::fromTokens (juce::String (sets[2].second), " ", "");
        REQUIRE (grid.size() == 8);
        CHECK (grid[2].getDoubleValue() == doctest::Approx (0.5 * std::cos (15.0 * 3.14159265358979 / 180.0)));

        //  A 5.1 has no aim: a pointer on its graph writes nothing.
        panel.show (channelsReading ("mixdown", "5.1", 6));
        panel.aimToward (-1.0, 0.0, false);
        CHECK (sets.size() == 3);
    }

    SUBCASE ("to the matrix: the start is a number, and the grid is put away")
    {
        panel.show (channelsReading ("matrix", "none", 6));

        CHECK (panel.matrixButton().getToggleState());
        CHECK (panel.startBar().isVisible());
        CHECK_FALSE (panel.layoutMenu().isVisible());
        CHECK (panel.startBar().getValue() == doctest::Approx (3.0));
        CHECK (panel.startBar().getMaximum() == doctest::Approx (8.0));
        CHECK (sets.empty());

        panel.startBar().setValue (5.0, juce::sendNotificationSync);
        REQUIRE (sets.size() == 1);
        CHECK (sets[0] == std::pair<std::string, std::string> { "/godot/cue/CUE00001/matrixStart", "5" });
    }

    SUBCASE ("neither way: an audio cue like any other, with both ways to choose")
    {
        panel.show (channelsReading ("off", "none", 2));

        CHECK_FALSE (panel.mixdownButton().getToggleState());
        CHECK_FALSE (panel.matrixButton().getToggleState());
        CHECK_FALSE (panel.layoutMenu().isVisible());
        CHECK_FALSE (panel.startBar().isVisible());

        panel.mixdownButton().onClick();
        REQUIRE (sets.size() == 1);
        CHECK (sets[0] == std::pair<std::string, std::string> { "/godot/cue/CUE00001/multichannel", "mixdown" });
    }
}

TEST_CASE ("cue list: a pool is drawn as a subgroup of its bank, and its inspector asks a pool's questions (§168)")
{
    /*  Namespace draft §168 (the author, 2026-12-15: "Pools are indicated as a
        subgroup"). A bank of two clips and a pool of three cheers. With
        WFG_SNAPSHOT_DIR set, cue-list-pool.png and inspector-pool.png. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);

    const auto bank = document.createCue (list.id, 0, "group", "Crowd pads", {}, { { "mode", "sampler" } });
    REQUIRE (bank.ok);
    REQUIRE (document.createCue (bank.id, 0, "media", "Door slam").ok);

    const auto pool = document.createCue (bank.id, 1, "group", "Cheers", {},
                                          { { "mode", "pool" }, { "selection", "shuffle" }, { "earlier", "release" } });
    REQUIRE (pool.ok);

    REQUIRE (document.createCue (pool.id, 0, "media", "Cheer 1").ok);
    REQUIRE (document.createCue (pool.id, 1, "media", "Cheer 2").ok);
    REQUIRE (document.createCue (pool.id, 2, "media", "Cheer 3").ok);

    REQUIRE (document.createCue (bank.id, 2, "media", "Gunshot").ok);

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

    //  The pool is a row of its own, a group, its three clips under it.
    const auto& rows = show.rows();
    const auto poolRow = std::find_if (rows.begin(), rows.end(), [&] (const auto& row) { return row.id == pool.id; });
    REQUIRE (poolRow != rows.end());
    CHECK (poolRow->kind == "group");
    CHECK (poolRow->mode == "pool");
    CHECK (model::iconFor (poolRow->kind, poolRow->mode) == model::Icon::pool);

    ui::CueListComponent::Actions actions;
    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 290);
    cues.show (show, {}, {});

    const auto inspection = model::inspect (*snapshot, pool.id);
    ui::InspectorComponent inspector (theme, {});
    inspector.setSize (360, 1500);
    inspector.show (inspection);

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto write = [&dir] (const juce::Image& picture, const char* name)
        {
            const juce::File file { juce::File (dir).getChildFile (name) };
            file.getParentDirectory().createDirectory();
            file.deleteFile();

            juce::FileOutputStream out { file };
            REQUIRE (out.openedOk());

            juce::PNGImageFormat png;
            CHECK (png.writeImageToStream (picture, out));
        };

        juce::Image listPicture (juce::Image::ARGB, 900, 290, true, juce::SoftwareImageType());
        {
            juce::Graphics g (listPicture);
            cues.paintEntireComponent (g, false);
        }

        write (listPicture, "cue-list-pool.png");
        write (inspector.createComponentSnapshot (inspector.getLocalBounds()), "inspector-pool.png");
    }
}

TEST_CASE ("cue list: a clip let go on the middle of another clip of its bank sends cue.pool; between two rows it still moves (§168)")
{
    /*  The author, 2026-12-15: "Pool them". The bank of the picture above:
        Door slam, a pool of three cheers, Gunshot. Gunshot held over the
        middle of Door slam's row is pooled with it, over the middle of a cheer
        it joins the cheers' pool; over the top of a row it is moved after the
        row above, as before; with Door slam picked too, the pool is refused in
        words. With WFG_SNAPSHOT_DIR set, cue-list-pool-drop.png: the frame
        within a frame round Door slam while Gunshot is held over it. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);

    const auto bank = document.createCue (list.id, 0, "group", "Crowd pads", {}, { { "mode", "sampler" } });
    REQUIRE (bank.ok);
    const auto door = document.createCue (bank.id, 0, "media", "Door slam");
    REQUIRE (door.ok);

    const auto pool = document.createCue (bank.id, 1, "group", "Cheers", {},
                                          { { "mode", "pool" }, { "selection", "shuffle" } });
    REQUIRE (pool.ok);
    REQUIRE (document.createCue (pool.id, 0, "media", "Cheer 1").ok);
    const auto cheer = document.createCue (pool.id, 1, "media", "Cheer 2");
    REQUIRE (cheer.ok);
    REQUIRE (document.createCue (pool.id, 2, "media", "Cheer 3").ok);

    const auto gun = document.createCue (bank.id, 2, "media", "Gunshot");
    REQUIRE (gun.ok);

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

    std::string said;
    std::vector<std::string> pooled, moved;
    ui::CueListComponent::Actions actions;
    actions.say = [&] (const juce::String& words) { if (words.isNotEmpty()) said = words.toStdString(); };
    actions.pool = [&] (const std::string& id, const std::string& onto) { pooled.push_back (id + " " + onto); };
    actions.move = [&] (const std::string& id, const std::string& parent, int index)
                   { moved.push_back (id + " " + parent + " " + std::to_string (index)); };

    const model::Theme theme;
    ui::CueListComponent cues (theme, actions);
    cues.setSize (900, 290);
    cues.show (show, {}, {});

    juce::ListBox* box = nullptr;

    for (auto* child : cues.getChildren())
        if (auto* found = dynamic_cast<juce::ListBox*> (child))
            box = found;

    REQUIRE (box != nullptr);
    auto& target = static_cast<juce::DragAndDropTarget&> (cues);
    const auto h = box->getRowHeight();

    const auto rowOf = [&cues] (const std::string& id)
    {
        for (int row = 0; row < 64; ++row)
            if (cues.idAtRow (row) == id)
                return row;

        return -1;
    };

    const auto holding = [&] (const std::string& id, int row, double fraction)
    {
        return juce::DragAndDropTarget::SourceDetails (juce::var (juce::String (id)), nullptr,
                                                       juce::Point<int> (300, box->getY() + row * h
                                                                                + juce::roundToInt (fraction * h)));
    };

    const auto doorRow = rowOf (door.id);
    REQUIRE (doorRow >= 0);

    //  On the middle of Door slam: pooled with it, said as what is made.
    target.itemDragEnter (holding (gun.id, doorRow, 0.5));
    target.itemDragMove (holding (gun.id, doorRow, 0.5));
    CHECK (said == "pool it with Door slam: a new pool in its place, on its strip");

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        juce::Image picture (juce::Image::ARGB, 900, 290, true, juce::SoftwareImageType());
        {
            juce::Graphics g (picture);
            cues.paintEntireComponent (g, false);
        }

        const juce::File file { juce::File (dir).getChildFile ("cue-list-pool-drop.png") };
        file.getParentDirectory().createDirectory();
        file.deleteFile();

        juce::FileOutputStream out { file };
        REQUIRE (out.openedOk());

        juce::PNGImageFormat png;
        CHECK (png.writeImageToStream (picture, out));
    }

    target.itemDropped (holding (gun.id, doorRow, 0.5));
    CHECK (pooled == std::vector<std::string> { gun.id + " " + door.id });
    CHECK (moved.empty());

    //  On the middle of a cheer: into the cheers' pool, named for the pool.
    pooled.clear();
    const auto cheerRow = rowOf (cheer.id);
    REQUIRE (cheerRow >= 0);

    target.itemDragEnter (holding (gun.id, cheerRow, 0.5));
    target.itemDragMove (holding (gun.id, cheerRow, 0.5));
    CHECK (said == "into the pool Cheers");
    target.itemDropped (holding (gun.id, cheerRow, 0.5));
    CHECK (pooled == std::vector<std::string> { gun.id + " " + pool.id });

    //  Between two rows - the top of Door slam's - it still moves, after the row above.
    pooled.clear();
    target.itemDragEnter (holding (gun.id, doorRow, 0.1));
    target.itemDragMove (holding (gun.id, doorRow, 0.1));
    target.itemDropped (holding (gun.id, doorRow, 0.1));
    CHECK (pooled.empty());
    CHECK (moved.size() == 1u);

    //  Picked with Door slam: one clip pooled at a time, refused in words, nothing sent.
    moved.clear();
    cues.show (show, {}, { gun.id, door.id });
    target.itemDragEnter (holding (gun.id, cheerRow, 0.5));
    target.itemDragMove (holding (gun.id, cheerRow, 0.5));
    CHECK (said == "one clip is pooled at a time, and 2 are picked: pick the one to pool");
    target.itemDropped (holding (gun.id, cheerRow, 0.5));
    CHECK (pooled.empty());
    CHECK (moved.empty());
}

TEST_CASE ("inspector: a pool's sound trigger - its meter part way, its two marks, and a mark dragged is one write (§168)")
{
    /*  Namespace draft §168, ST.5: a pool of three cheers pressed by a crowd
        mic. The meter heard at -18 dB, the start at -24 and the reset at -36.
        With WFG_SNAPSHOT_DIR set, inspector-sound-trigger.png. */
    wfg::doc::ShowDocument document;
    const auto list = document.createList ("Main");
    REQUIRE (list.ok);

    const auto mic = document.createInput (1);
    REQUIRE (mic.ok);
    REQUIRE (document.setAttribute ("/godot/input/" + mic.id + "/name", "Crowd mic").ok);

    const auto bank = document.createCue (list.id, 0, "group", "Crowd pads", {}, { { "mode", "sampler" } });
    REQUIRE (bank.ok);

    const auto pool = document.createCue (bank.id, 0, "group", "Cheers", {},
                                          { { "mode", "pool" }, { "selection", "shuffle" } });
    REQUIRE (pool.ok);

    REQUIRE (document.createCue (pool.id, 0, "media", "Cheer 1").ok);
    REQUIRE (document.createCue (pool.id, 1, "media", "Cheer 2").ok);
    REQUIRE (document.createCue (pool.id, 2, "media", "Cheer 3").ok);

    const auto trigger = document.createTrigger (pool.id, "sound", {},
                                                 { { "source", mic.id }, { "startLevel", "-24" }, { "resetLevel", "-36" } });
    REQUIRE (trigger.ok);

    wfg::Engine engine;
    wfg::cue::RunTable runs;
    wfg::tree::MountTable mounts;
    wfg::tree::ParameterTree parameters { document, engine.commands(), mounts, runs };
    parameters.markStale();

    wfg::tree::EngineState state;
    state.soundMetersDb = { { trigger.id, -18.0 } };

    const auto snapshot = parameters.publish (0, state);
    REQUIRE (snapshot != nullptr);
    CHECK (model::text (*snapshot, "/godot/trigger/" + trigger.id + "/meter") == "-18");

    const auto index = model::indexObjects (*snapshot);
    auto inspection = model::inspect (*snapshot, pool.id);
    model::addSoundLines (inspection, *snapshot, index);

    std::vector<std::pair<std::string, std::string>> sets;

    ui::InspectorComponent::Actions actions;
    actions.set = [&sets] (const std::string& address, const std::string& text) { sets.emplace_back (address, text); };

    const model::Theme theme;
    ui::InspectorComponent inspector (theme, actions);
    inspector.setSize (360, 1800);
    inspector.show (inspection);

    auto* meter = inspector.soundMeter();
    REQUIRE (meter != nullptr);
    CHECK (inspector.soundMeter (1) == nullptr);
    CHECK (meter->isVisible());
    CHECK (meter->getWidth() > 40);

    //  What the show says: the level, and the two levels marked.
    CHECK (meter->meterDb() == doctest::Approx (-18.0));
    CHECK (meter->startDb() == doctest::Approx (-24.0));
    CHECK (meter->resetDb() == doctest::Approx (-36.0));

    //  Marks are places on the scale, the start to the right of the reset; each is found where it is drawn.
    using Mark = ui::SoundMeterComponent::Mark;

    CHECK (meter->xOf (-24.0) > meter->xOf (-36.0));
    CHECK (meter->markNear (meter->xOf (-24.0)) == Mark::start);
    CHECK (meter->markNear (meter->xOf (-36.0)) == Mark::reset);
    CHECK (meter->markNear (meter->xOf (-50.0)) == Mark::none);
    CHECK (meter->dbAt (meter->xOf (-12.0)) == doctest::Approx (-12.0));

    //  The start dragged: nothing written while it moves, one write when it is let go.
    REQUIRE (meter->pressAt (meter->xOf (-24.0)));
    meter->dragTo (meter->xOf (-12.0));
    meter->dragTo (meter->xOf (-10.0));
    CHECK (sets.empty());
    meter->letGo();

    REQUIRE (sets.size() == 1u);
    CHECK (sets[0] == std::pair<std::string, std::string> { "/godot/trigger/" + trigger.id + "/startLevel", "-10" });

    //  The mark stays where it was dropped while the show still says the old level.
    inspector.show (inspection);
    CHECK (meter->startDb() == doctest::Approx (-10.0));

    //  The reset dragged above the start is held at it: a drag never makes the problem BRF says.
    REQUIRE (meter->pressAt (meter->xOf (-36.0)));
    meter->dragTo (meter->xOf (-2.0));
    meter->letGo();

    REQUIRE (sets.size() == 2u);
    CHECK (sets[1] == std::pair<std::string, std::string> { "/godot/trigger/" + trigger.id + "/resetLevel", "-10" });

    //  A press away from both marks takes nothing and writes nothing.
    CHECK_FALSE (meter->pressAt (meter->xOf (-50.0)));
    meter->dragTo (meter->xOf (-40.0));
    meter->letGo();
    CHECK (sets.size() == 2u);

    //  The picture: the show's levels again, the meter part way.
    {
        const auto fresh = parameters.publish (1, state);
        auto again = model::inspect (*fresh, pool.id);
        model::addSoundLines (again, *fresh, index);

        ui::InspectorComponent drawn (theme, {});
        drawn.setSize (360, 1800);
        drawn.show (again);

        if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
        {
            const juce::File file { juce::File (dir).getChildFile ("inspector-sound-trigger.png") };
            file.getParentDirectory().createDirectory();
            file.deleteFile();

            juce::FileOutputStream out { file };
            REQUIRE (out.openedOk());

            juce::PNGImageFormat png;
            CHECK (png.writeImageToStream (drawn.createComponentSnapshot (drawn.getLocalBounds()), out));
        }
    }
}

TEST_CASE ("cart pads and surface panel: a pool is one pad and one strip, the clip it last started said while it plays (§168, P.7)")
{
    /*  Namespace draft §168, P.7: the window's cart pads and the virtual
        panel read a pool as the Stream Deck and the Mackie scribble do - the
        pool's own name on its one pad or strip, a press on it the pool's, and
        while one of its clips plays, that clip's name after the word. The rows
        written by hand, as model::readCartPads and model::readStrips give them
        (ClientTests reads them off a tree). With WFG_SNAPSHOT_DIR set,
        cart-pads-pool.png and surface-panel-pool.png. */
    std::vector<wfg::Event> sent;

    ui::CartPadsComponent pads (model::Theme {}, [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
    pads.setSize (520, 160);

    model::CartPad bell;
    bell.cue = "PQ000003";
    bell.number = "1.1";
    bell.name = "Bell";
    bell.kind = "media";
    bell.bank = "Hits";

    model::CartPad cheers;
    cheers.cue = "PQ000004";
    cheers.number = "1.2";
    cheers.name = "Cheers";
    cheers.kind = "group";
    cheers.mode = "pool";
    cheers.bank = "Hits";
    cheers.going = true;
    cheers.clip = "Cheer two";

    pads.show ({ bell, cheers });
    REQUIRE (pads.padCount() == 2u);

    juce::Image cart (juce::Image::ARGB, 520, 160, true, juce::SoftwareImageType());
    {
        juce::Graphics g (cart);
        pads.paintEntireComponent (g, false);
    }

    //  The pool's pad presses the pool, and its lift lets go of it.
    const auto centre = pads.padBounds (1).getCentre().toFloat();
    pads.pointerDown (model::mousePointer, centre, 0);
    pads.pointerUp (model::mousePointer);

    REQUIRE (sent.size() == 2u);
    CHECK (sent[0].command == "cue.press");
    CHECK (sent[0].args[0].getString() == "PQ000004");
    CHECK (sent[1].command == "cue.release");
    CHECK (sent[1].args[0].getString() == "PQ000004");

    sent.clear();

    ui::SurfacePanelComponent panel (model::Theme {}, [&sent] (wfg::Event event) { sent.push_back (std::move (event)); });
    panel.setSize (400, 420);

    model::SurfaceRow desk;
    desk.id = "SRF0000P";
    desk.name = "Panel";
    desk.profile = "virtual";
    desk.strips = 2;
    desk.connected = true;

    model::StripRow pool;
    pool.id = "STP0000P";
    pool.surface = desk.id;
    pool.index = 0;
    pool.role = "sampler";
    pool.endpoint = "absolute";
    pool.target = "/godot/run/RQP00001/trim";
    pool.word = "playing";
    pool.cue = "PQ000004";
    pool.holder = "RQP00001";
    pool.cueName = "Cheers";
    pool.hasLevel = true;
    pool.levelDb = 0.0;
    pool.pool = true;
    pool.clip = "Cheer two";

    model::StripRow armed = pool;
    armed.id = "STP0000Q";
    armed.index = 1;
    armed.word = "armed";
    armed.clip.clear();

    CHECK (pool.label() == "Cheers");
    CHECK (pool.wordShown() == "playing \xc2\xb7 Cheer two");
    CHECK (armed.wordShown() == "armed");

    panel.show ({ desk }, { pool, armed });
    REQUIRE (panel.columnCount() == 2u);

    juce::Image strips (juce::Image::ARGB, 400, 420, true, juce::SoftwareImageType());
    {
        juce::Graphics g (strips);
        panel.paintEntireComponent (g, false);
    }

    //  Its pad is the pool's strip's, as any sampler strip's.
    panel.pressPad (0, 1.0);
    panel.releasePad (0);

    REQUIRE (sent.size() == 2u);
    CHECK (sent[0].command == "strip.press");
    CHECK (sent[0].args[0].getString() == "STP0000P");
    CHECK (sent[1].command == "strip.release");

    if (const auto dir = juce::SystemStats::getEnvironmentVariable ("WFG_SNAPSHOT_DIR", {}); dir.isNotEmpty())
    {
        const auto write = [&dir] (const juce::Image& picture, const char* name)
        {
            const juce::File file { juce::File (dir).getChildFile (name) };
            file.getParentDirectory().createDirectory();
            file.deleteFile();

            juce::FileOutputStream out { file };
            REQUIRE (out.openedOk());

            juce::PNGImageFormat png;
            CHECK (png.writeImageToStream (picture, out));
        };

        write (cart, "cart-pads-pool.png");
        write (strips, "surface-panel-pool.png");
    }
}

TEST_CASE ("cue list: the right-click's lines as a menu - a title is a submenu, a tick a tick, a sentence takes no click (§175)")
{
    using Line = model::RowMenuLine;

    const auto line = [] (Line::Kind kind, const char* text, const char* under = "", bool ticked = false)
    {
        Line made;
        made.kind = kind;
        made.text = text;
        made.under = under;
        made.ticked = ticked;
        made.act = kind == Line::Kind::item ? model::RowAct::enable : model::RowAct::none;
        return made;
    };

    const std::vector<Line> lines {
        line (Line::Kind::item, "Timeline group", "Group type"),
        line (Line::Kind::item, "Sequential group, on GO", "Group type", true),
        line (Line::Kind::separator, ""),
        line (Line::Kind::item, "Loop for ever", "", true),
        line (Line::Kind::note, "It plays 3 slices"),
        line (Line::Kind::header, "Aimed at Rain", "New cue aimed at it"),
        line (Line::Kind::item, "Fade", "New cue aimed at it"),
        line (Line::Kind::item, "Delete"),
    };

    juce::PopupMenu menu;
    ui::CueListComponent::addRowMenuLines (menu, lines, ui::CueListComponent::firstRowMenuId);

    //  At the top: the two submenus by their titles, in their places, and the lines under no title.
    juce::StringArray top;

    for (juce::PopupMenu::MenuItemIterator item (menu); item.next();)
        if (! item.getItem().isSeparator)
            top.add (item.getItem().text + (item.getItem().subMenu != nullptr ? " >" : ""));

    CHECK (top == juce::StringArray { "Group type >", "Loop for ever", "It plays 3 slices", "New cue aimed at it >", "Delete" });

    //  Every line to click answers with its place among the lines; the ticks are the lines'; a sentence is greyed.
    std::map<int, juce::String> answers;
    juce::StringArray ticked, greyed;

    for (juce::PopupMenu::MenuItemIterator item (menu, true); item.next();)
    {
        const auto& entry = item.getItem();

        if (entry.subMenu != nullptr || entry.isSeparator || entry.isSectionHeader)
            continue;

        if (entry.isEnabled)
            answers[entry.itemID] = entry.text;
        else
            greyed.add (entry.text);

        if (entry.isTicked)
            ticked.add (entry.text);
    }

    const auto first = ui::CueListComponent::firstRowMenuId;

    CHECK (answers == std::map<int, juce::String> { { first + 0, "Timeline group" },
                                                    { first + 1, "Sequential group, on GO" },
                                                    { first + 3, "Loop for ever" },
                                                    { first + 6, "Fade" },
                                                    { first + 7, "Delete" } });
    CHECK (ticked == juce::StringArray { "Sequential group, on GO", "Loop for ever" });
    CHECK (greyed == juce::StringArray { "It plays 3 slices" });
}

TEST_CASE ("run pane: a cross pressed stops the run it was pressed on, or none (audit 2026-12-26, B159)")
{
    ShownInSeconds shown;
    std::vector<std::string> killed;
    ui::RunPaneComponent::Actions actions;
    actions.kill = [&killed] (const std::string& runId) { killed.push_back (runId); };
    actions.seek = [] (const std::string&, double) {};

    const auto a = soundAt ("RUN00001", 1.0, 45.0);
    const auto b = soundAt ("RUN00002", 2.0, 45.0);
    const auto c = soundAt ("RUN00003", 3.0, 45.0);

    ui::RunPaneComponent pane (model::Theme {}, actions);
    pane.setSize (450, 300);
    pane.show ({ a, b, c }, {});
    ScrubHand hand { pane.rowsSurface() };
    const auto second = static_cast<float> (pane.heightOfRow (0)) + static_cast<float> (pane.heightOfRow (1)) / 2.0f;
    const auto cross = static_cast<float> (pane.rowsSurface().getWidth()) - 4.0f;

    //  Pressed on B's cross; A leaves, and C's cross comes under the hand.
    hand.press (cross, second);
    pane.show ({ b, c }, {});
    hand.release (cross, second);
    CHECK (killed.empty());

    //  Pressed and let go on one: that one.
    hand.press (cross, second);
    hand.release (cross, second);
    CHECK (killed == std::vector<std::string> { "RUN00003" });

    //  Pressed elsewhere and slid onto a cross: nothing.
    killed.clear();
    hand.press (60.0f, second);
    hand.release (cross, second);
    CHECK (killed.empty());
}

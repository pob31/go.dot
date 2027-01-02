/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <wfg/client/ui/ShowSettingsWindow.h>
#include <wfg/client/ui/ShowKeys.h>
#include <wfg/client/ui/PointerKeys.h>
#include <wfg/client/ui/TypedBox.h>

#include <wfg/client/model/DeckPresses.h>
#include <wfg/client/ui/Look.h>
#include <wfg/client/ui/MenuHold.h>
#include <wfg/client/ui/Icons.h>
#include <wfg/client/ui/WarpEditorPanel.h>
#include <wfg/client/model/Agent.h>
#include <wfg/client/model/Bindings.h>
#include <wfg/client/model/Gestures.h>
#include <wfg/client/model/Devices.h>
#include <wfg/client/model/MidiPorts.h>
#include <wfg/client/model/SerialPorts.h>
#include <wfg/client/model/NewCueMenus.h>
#include <wfg/client/model/OutputList.h>
#include <wfg/client/model/Patch.h>
#include <wfg/client/model/Pair.h>
#include <wfg/client/model/InputList.h>
#include <wfg/client/model/Fx.h>
#include <wfg/client/model/Problems.h>
#include <wfg/client/model/Rack.h>
#include <wfg/client/model/SettingsPages.h>
#include <wfg/client/model/Surfaces.h>
#include <wfg/client/model/Text.h>
#include <wfg/client/model/TimeText.h>
#include <wfg/client/model/Timecode.h>
#include <wfg/client/model/Video.h>
#include <wfg/engine/audio/WholeFile.h>
#include <wfg/engine/plugin/ChildLaunch.h>
#include <wfg/engine/surface/DeckPainter.h>
#include <wfg/engine/video/Displays.h>
#include <wfg/engine/video/Mapping.h>
#include <wfg/engine/tree/TreeSnapshot.h>
#include <wfg/engine/process/ScriptText.h>
#include <spatcore/ui/TypedValue.h>
#include <spatcore/ui/patch/PatchMatrixComponent.h>
#include <spatcore/io/TestSignalGenerator.h>
#include <juce_audio_devices/juce_audio_devices.h>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <functional>
#include <initializer_list>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    namespace
    {
        using Matrix = spatcore::ui::patch::PatchMatrixComponent;
        // The matrix owns only a UI draft generator. Audio receives commands,
        // never this object (its phase setters are not thread safe).
        class TestMatrix final : public Matrix
        {
        public:
            TestMatrix (spatcore::ui::patch::PatchMatrixConfig configToUse, bool input,
                        spatcore::io::TestSignalGenerator* generator)
                : Matrix (std::move (configToUse), input, generator), draftGenerator (generator) {}
            std::function<void()> changed;
            void mouseDown (const juce::MouseEvent& event) override
            { Matrix::mouseDown (event); if (changed) changed(); }
            void mouseUp (const juce::MouseEvent& event) override
            { Matrix::mouseUp (event); if (changed) changed(); }
            bool keyPressed (const juce::KeyPress& key) override
            { const auto handled = Matrix::keyPressed (key); if (changed) changed(); return handled; }
            bool keyStateChanged (bool down) override
            { const auto handled = Matrix::keyStateChanged (down); if (changed) changed(); return handled; }
            void focusLost (FocusChangeType cause) override
            {
                Matrix::focusLost (cause);
                if (draftGenerator && ! draftGenerator->isHoldEnabled())
                { clearActiveTestChannel(); if (changed) changed(); }
            }
        private:
            spatcore::io::TestSignalGenerator* draftGenerator;
        };

        /*  ONE MENU MOVED TO THE CELL CLICKED, gone again once its popup has
            shut (the author's round of 2026-11-23: deleting MIDI ports left
            menus standing on empty lines). The MIDI, Serial and Video tabs
            each show one over the cell being chosen from and never put it
            away, so it stayed drawn over that cell - and once the row under it
            had been deleted, over nothing. A popup shut with or without a
            choice says nothing to the menu but that it is no longer open, so
            that is looked at, a few times a second while it is up; the choice
            itself still arrives through `onChange`, after this. The Network
            tab's PRESET has its own, wider than its button: left standing, it
            covered FOUND and half of Show presets folder (the author,
            2026-12-23). */
        class CellChooser final : public juce::ComboBox,
                                  private juce::Timer
        {
        public:
            void showPopup() override
            {
                juce::ComboBox::showPopup();
                startTimer (100);
            }

        private:
            void timerCallback() override
            {
                if (isPopupActive())
                    return;

                stopTimer();
                setVisible (false);
            }
        };
        // These trees are LOCAL EDITOR DRAFTS, never a document or an engine
        // tree. spatcore edits them; Apply sends their values as one command.
        class PatchPage final : public juce::Component
        {
        public:
            PatchPage (const model::Theme& colours, bool input, std::vector<int> initial,
                       std::function<void (Event)> dispatch = {})
                : theme (colours), isInput (input), mapping (std::move (initial)), send (std::move (dispatch))
            {
                /*  NEITHER SIDE HAS A CHANNEL COUNT TO TYPE (author,
                    2026-09-22, for the outputs: "I think we can remove the
                    logical channel. Adding and removing channels is redundant
                    with this").

                    The show's OUTPUT LIST is the outputs' count: every bus
                    declares a width, `firstChannel` is the running sum, and the
                    four `bus.*` commands keep it packed. A second number beside
                    it was a second answer to one question, and the two could
                    disagree.

                    AND SINCE THE NAMED INPUTS (Phase 9b, 2026-09-26) THE INPUT
                    LIST IS THE INPUTS' COUNT, for the same reason. The box the
                    input side kept "because nothing else declares inputs" had
                    nothing left to decide once something did. */
                for (auto* button : { &scroll, &patch, &identity, &clear }) addAndMakeVisible (*button);
                scroll.onClick = [this] { stopTest(); matrix->setMode (Matrix::Mode::Scrolling); resized(); };
                patch.onClick = [this] { stopTest(); matrix->setMode (Matrix::Mode::Patching); resized(); };
                scroll.setClickingTogglesState (true); patch.setClickingTogglesState (true);
                scroll.setRadioGroupId (1); patch.setRadioGroupId (1);
                patch.setToggleState (true, juce::dontSendNotification);
                if (! isInput)
                {
                    addAndMakeVisible (test);
                    test.setClickingTogglesState (true); test.setRadioGroupId (1);
                    test.onClick = [this] { matrix->setMode (Matrix::Mode::Testing); resized(); };
                    for (auto* component : std::initializer_list<juce::Component*> { &signal, &hold, &level, &frequency, &hint })
                        addChildComponent (*component);
                    signal.addItemList ({ "Off", "Pink noise", "Tone", "Sweep", "Pulse" }, 1);
                    signal.setSelectedId (1, juce::dontSendNotification);
                    signal.setName ("Test signal");
                    signal.onChange = [this]
                    {
                        testDraft.setSignalType (static_cast<spatcore::io::TestSignalGenerator::SignalType> (signal.getSelectedId() - 1));
                        if (signal.getSelectedId() == 1) matrix->clearActiveTestChannel();
                        frequency.setEnabled (signal.getSelectedId() == 3); publishTest();
                    };
                    hold.onClick = [this]
                    {
                        testDraft.setHoldEnabled (hold.getToggleState());
                        if (! hold.getToggleState()) matrix->clearActiveTestChannel();
                        publishTest();
                    };
                    level.setName ("Test level"); level.setRange (-92, 0, 0.1); level.setValue (-40);
                    level.setTextValueSuffix (" dB"); level.setSliderStyle (juce::Slider::LinearHorizontal);
                    level.setTextBoxStyle (juce::Slider::TextBoxRight, false, 85, 24);
                    level.onValueChange = [this] { testDraft.setLevel (static_cast<float> (level.getValue())); publishTest(); };
                    frequency.setName ("Tone frequency"); frequency.setRange (20, 20000, 1);
                    frequency.setSkewFactorFromMidPoint (1000); frequency.setValue (1000);
                    frequency.setTextValueSuffix (" Hz"); frequency.setSliderStyle (juce::Slider::LinearHorizontal);
                    frequency.setTextBoxStyle (juce::Slider::TextBoxRight, false, 95, 24);
                    frequency.setEnabled (false);

                    /*  TYPED AS THE DYNAMICS' ARE (audit 2026-12-26, B72; proofread
                        2026-12-28, 09-window W11): a comma is a decimal point. JUCE's
                        own reader stopped at it, and -12,5 dB went out as -12. */
                    for (auto* slider : { &level, &frequency })
                        slider->valueFromTextFunction = [slider] (const juce::String& typed)
                        {
                            const auto number = spatcore::ui::typed::number (typed);
                            return number.has_value() ? static_cast<double> (*number) : slider->getValue();
                        };

                    frequency.onValueChange = [this] { testDraft.setFrequency (static_cast<float> (frequency.getValue())); publishTest(); };
                    hint.setText ("Choose a signal, then press an output. Hold latches it. Tests replace audio on that output.", juce::dontSendNotification);
                }
                identity.onClick = [this]
                {
                    /*  BACK TO FOLLOWING THE LIST, for an output patch: the
                        straight diagonal is what an unsettled show already
                        has, so the honest answer to this button is to hand the
                        outputs back to the order rather than to freeze a copy
                        of it. `follow` sends the flag; the diagonal below is
                        what the operator sees either way. */
                    mapping = audio::identityPatch (static_cast<int> (mapping.size()));
                    for (auto& channel : mapping) if (channel >= hardware) channel = -1;
                    touched = false;

                    //  A draft until Apply sends it: the engine's patch is not mirrored over it.
                    pending = true;
                    rebuild();

                    if (follow)
                        follow();
                };
                clear.onClick = [this] { matrix->clearAllPatches(); };
                rebuild();
            }

            ~PatchPage() override { stopTest(); }
            void visibilityChanged() override { if (! isShowing()) stopTest(); }
            void stopTest (bool notifyEngine = true)
            {
                if (isInput) return;
                const bool changed = lastTest.type != 0 || lastTest.channel != -1 || lastTest.hold;
                testDraft.setSignalType (spatcore::io::TestSignalGenerator::SignalType::Off);
                testDraft.setHoldEnabled (false);
                if (matrix) matrix->clearActiveTestChannel();
                signal.setSelectedId (1, juce::dontSendNotification);
                hold.setToggleState (false, juce::dontSendNotification);
                frequency.setEnabled (false);
                lastTest.type = 0; lastTest.channel = -1; lastTest.hold = false;
                sawConfiguredTest = false;
                if (changed && notifyEngine && send) send ({ "window", "audio.testStop", {} });
            }
            void observeTest (int type)
            {
                // Releasing a momentary output leaves its signal configured.
                // A delayed active snapshot followed by channel=-1 is not a
                // reset. Only an explicit Off (e.g. panic) clears the controls.
                if (type != 0) sawConfiguredTest = true;
                else if (sawConfiguredTest) stopTest (false);
            }

            std::string value()
            {
                readMatrix();

                /*  A SHOW STILL FOLLOWING ITS LIST SENDS NO PATCH AT ALL.
                    Empty is what the device layer reads as identity and what
                    keeps the outputs following the output list; writing the
                    diagonal out in full would settle the show - and somebody
                    who pressed Apply to change a buffer size did not mean to
                    freeze their patch. Only a hand edit does that, and a hand
                    edit sets `touched`. The same for the inputs since they
                    have a list of their own to follow (Phase 9b). */
                if (! touched && ! settled)
                    return {};

                /*  AND 1:1 IS THE LIST AGAIN, not a copy of it (the author,
                    2026-11-23): pressed and not drawn over since, Apply sends no
                    patch, so the show follows its list from then on. Sending the
                    diagonal instead kept every row the patch had - rows no
                    output or input feeds among them - and kept the show patched. */
                if (pending && ! touched)
                    return {};

                return audio::writePatch (mapping);
            }

            /** Whether the show has stopped following its output list. */
            void setSettled (bool now) noexcept { settled = now; }

            /*  WHAT THE ENGINE IS DOING, drawn while nobody is drawing a patch
                of their own (the author's round of 2026-11-23). The draft was
                filled once, when the window was made, and then only grown: an
                output added at the head of a patched show, or one removed, had
                the engine move every channel's place in the patch while the
                matrix kept the old picture - and Apply, which sends a patched
                show's draft, would have written that old picture back. Mirrored
                every pass instead, until a hand edit or a 1:1 makes it a draft;
                the Apply that sends the draft hands it back to the engine. */
            void mirror (std::vector<int> engine)
            {
                if (touched || pending || engine == mapping)
                    return;

                mapping = std::move (engine);
                rebuild();
            }

            /** The Apply that sent the draft has landed: the engine holds it now. */
            void applied() noexcept { touched = false; pending = false; }
            void setHardware (int channels)
            {
                if (hardware == channels) return;
                readMatrix(); hardware = channels; rebuild();
            }

            /*  THE LIST, ARRIVING FROM THE DOCUMENT - the outputs' for the
                output patch, the named inputs' for the input patch (Phase 9b).
                Two things follow from it: the rows are named after the list,
                and how many there are is the layout's.

                THE TWO MOVE SEPARATELY, and that is the point of the split. A
                RENAMED output must reach the rows whatever the operator has
                drawn - the draft is read back first, so their patch survives
                the rebuild - while RESIZING the draft to a new output count is
                held off once they have started patching, because that would
                move the rows under their hand. */
            void setListRows (std::vector<std::string> names, int channelCount)
            {
                /*  THE LAYOUT IS A FLOOR AND NOT THE COUNT. It says how many
                    logical outputs the show's buses need; it does not say how
                    many rows the operator has declared, and a patch written
                    with more of them than the buses span is theirs. Resizing
                    DOWN to the bus span would drop those rows out of the draft,
                    and the next Apply would write the shortened patch - every
                    output past the buses silently unpatched. Grow only. */
                const auto renamed = names != labels;
                const auto resized = channelCount > 0 && ! touched
                                       && channelCount > static_cast<int> (mapping.size());

                if (! renamed && ! resized)
                    return;

                labels = std::move (names);

                //  Whatever is drawn now, kept: `rebuild` draws from `mapping`.
                readMatrix();

                if (resized)
                {
                    const auto was = mapping.size();
                    mapping.resize (static_cast<std::size_t> (channelCount), -1);

                    /*  A NEW OUTPUT CONTINUES THE DIAGONAL where that channel
                        is free, rather than arriving disconnected: the show is
                        following its list, so what the operator should see is
                        what the engine is doing. A channel already spoken for
                        is left at -1 for them to place. */
                    for (auto row = was; row < mapping.size(); ++row)
                    {
                        const auto wanted = static_cast<int> (row);
                        const auto taken = std::find (mapping.begin(), mapping.end(), wanted) != mapping.end();
                        mapping[row] = taken ? -1 : wanted;
                    }
                }

                rebuild();
            }

            /*  WHETHER THE OPERATOR HAS TOUCHED IT. The first hand edit is what
                settles the patch (WFS-DIY's latch, spent at the edit rather
                than at the window opening), and it is also what stops a
                refresh from overwriting a draft somebody is working in. */
            std::function<void()> edited;

            /** The "1:1" button on the output page: follow the list again. */
            std::function<void()> follow;

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);
                auto bar = area.removeFromTop (30);
                for (auto* button : { &scroll, &patch, &identity, &clear })
                { button->setBounds (bar.removeFromLeft (80).reduced (3, 0)); }
                if (! isInput) test.setBounds (bar.removeFromLeft (80).reduced (3, 0));
                const bool testing = ! isInput && test.getToggleState();
                for (auto* component : std::initializer_list<juce::Component*> { &signal, &hold, &level, &frequency, &hint })
                    component->setVisible (testing);
                if (testing)
                {
                    area.removeFromTop (8);
                    auto controls = area.removeFromTop (30);
                    signal.setBounds (controls.removeFromLeft (130)); hold.setBounds (controls.removeFromLeft (70));
                    level.setBounds (controls.removeFromLeft (controls.getWidth() / 2)); frequency.setBounds (controls);
                    hint.setBounds (area.removeFromTop (30));
                }
                area.removeFromTop (10); matrix->setBounds (area);
            }
        private:
            void publishTest()
            {
                if (isInput || ! send) return;
                const audio::OutputTestSettings next { static_cast<int> (testDraft.getSignalType()),
                    testDraft.getOutputChannel(), static_cast<int> (frequency.getValue()), level.getValue(), hold.getToggleState() };
                if (next == lastTest) return;
                lastTest = next;
                if (next.type == 0) sawConfiguredTest = false;
                using V = osc::Value;
                send ({ "window", "audio.testSignal", { V::int32 (next.type), V::int32 (next.channel),
                    V::int32 (next.frequency), V::float64 (next.level), V::boolean (next.hold) } });
            }
            void readMatrix()
            {
                if (! matrix) return;
                for (std::size_t row = 0; row < mapping.size(); ++row)
                    mapping[row] = matrix->getHardwareChannelForWFS (static_cast<int> (row));
            }
            void rebuild()
            {
                stopTest();
                matrix.reset();
                /*  AT LEAST AS MANY COLUMNS AS ROWS, always. A show with
                    eight outputs and a device reporting none - which is every
                    session on the dummy clock - drew six columns and left the
                    last two outputs with nowhere to go. The diagonal has to be
                    reachable whatever the interface says it has. */
                int columns = std::max (std::max (hardware, static_cast<int> (mapping.size())), 2);
                for (auto channel : mapping) columns = std::max (columns, channel + 1);
                juce::StringArray rows;
                for (auto channel : mapping)
                {
                    juce::StringArray cells;
                    for (int col = 0; col < columns; ++col) cells.add (col == channel ? "1" : "0");
                    rows.add (cells.joinIntoString (","));
                }
                draft.setProperty ("rows", static_cast<int> (mapping.size()), nullptr);
                draft.setProperty ("cols", columns, nullptr);
                draft.setProperty ("activeHardwareChannels", hardware, nullptr);
                draft.setProperty ("patchData", rows.joinIntoString (";"), nullptr);
                spatcore::ui::patch::PatchMatrixConfig config;
                config.patchTree = draft;
                config.channelsTree = channelsDraft;
                config.hostManagesRows = true;
                config.maxHardwareChannels = audio::maximumPatchChannels;
                config.numChannelsProvider = [this] { return static_cast<int> (mapping.size()); };
                config.recomputeColumns = [] {};
                config.channelNameProvider = [this] (int row)
                {
                    /*  A ROW SAYS WHICH OUTPUT IT IS, not which number:
                        "Main L/R · L" is what somebody wiring the rig would
                        say, and a matrix of rows reading "Output 7" is one
                        nobody can patch without counting. The labels come from
                        the output list and fall back to the number for a
                        channel no output claims. */
                    if (row >= 0 && static_cast<std::size_t> (row) < labels.size())
                        return juce::String (labels[static_cast<std::size_t> (row)]);

                    return juce::String (isInput ? "Input " : "Output ") + juce::String (row + 1);
                };
                config.rowColourProvider = [this] (int) { return Look::colour (theme, "standby"); };
                config.paletteProvider = [this]
                {
                    return spatcore::ui::patch::PatchMatrixPalette {
                        Look::colour (theme, "ground"), Look::colour (theme, "panel"), Look::colour (theme, "panel-in"),
                        Look::colour (theme, "rule"), Look::colour (theme, "ink"),
                        Look::colour (theme, "ink-dim"), Look::colour (theme, "ink-off") };
                };
                config.translate = [] (const char* key)
                {
                    const juce::String name (key);
                    if (name.endsWith ("interfaceInput")) return juce::String ("Hardware inputs");
                    if (name.endsWith ("interfaceOutput")) return juce::String ("Hardware outputs");
                    if (name.endsWith ("processorInputs")) return juce::String ("Show inputs");
                    if (name.endsWith ("processorOutputs")) return juce::String ("Show outputs");
                    return name.fromLastOccurrenceOf (".", false, false);
                };
                matrix = std::make_unique<TestMatrix> (std::move (config), isInput, isInput ? nullptr : &testDraft);
                matrix->changed = [this] { publishTest(); };

                /*  FIRED BEFORE A USER EDIT LANDS, and not by the programmatic
                    rebuilds above - spatcore's own contract for this hook, and
                    the reason WFS-DIY latches on it rather than on the window
                    opening. Merely LOOKING at a patch that follows the list
                    must leave it following. */
                matrix->onBeforeUserPatchEdit = [this]
                {
                    touched = true;

                    if (edited)
                        edited();
                };
                matrix->setMode (test.getToggleState() ? Matrix::Mode::Testing : patch.getToggleState() ? Matrix::Mode::Patching : Matrix::Mode::Scrolling);
                test.setEnabled (hardware > 0);
                addAndMakeVisible (*matrix); resized();
            }
            const model::Theme& theme;
            bool isInput;
            int hardware = 0;
            bool touched = false, settled = false, pending = false;
            std::vector<std::string> labels;
            std::vector<int> mapping;
            juce::ValueTree draft { "PatchDraft" }, channelsDraft { "ChannelsDraft" };
            std::function<void (Event)> send;
            spatcore::io::TestSignalGenerator testDraft;
            audio::OutputTestSettings lastTest;
            bool sawConfiguredTest = false;
            std::unique_ptr<TestMatrix> matrix;
            juce::TextButton test { "Test" };
            juce::ComboBox signal;
            juce::ToggleButton hold { "Hold" };
            juce::Slider level, frequency;
            juce::Label hint;
            juce::TextButton scroll { "Scroll" }, patch { "Patch" }, identity { "1:1" }, clear { "Unpatch all" };
        };

        /*  THE OUTPUT LIST: what the show sends to, in the order the interface
            is wired. One list of mixed kinds rather than two (the author's
            choice, 2026-09-21), because a rig interleaves them - PRD §6.2's
            own example is mono direct outs among stereo mixes - and a list
            that can be interleaved comes out one-for-one with no patching at
            all.

            EVERY ROW IS A COMMAND. Renaming is a `node.set`; the width combo,
            the delete cross, the two add buttons and a dragged row are
            `bus.width`, `bus.delete`, `bus.create` and `bus.move`. Nothing
            here edits a draft the way the patch matrix does, so nothing here
            needs applying: the document changes as the designer works, and
            Ctrl-Z takes it back. */
        class OutputPage final : public juce::Component,
                                 public juce::DragAndDropContainer,
                                 public juce::DragAndDropTarget,
                                 private juce::ListBoxModel
        {
        public:
            OutputPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                list.setModel (this);
                list.setRowHeight (34);
                list.setOutlineThickness (0);

                /*  THE GROUND UNDER THE ROWS IS THE PANEL'S, not JUCE's own
                    pale default: a list with three outputs in it is mostly
                    empty, and an empty slab of the wrong colour reads as a
                    second surface that is not there. */
                list.setColour (juce::ListBox::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                addAndMakeVisible (list);

                for (auto* button : { &addMonoDirect, &addStereoDirect, &addMonoMix, &addStereoMix })
                    addAndMakeVisible (*button);

                /*  HIDDEN UNTIL A NAME IS CLICKED, and a child of the page
                    rather than of the list so that scrolling cannot leave it
                    drawn over the wrong row: it is placed from the row's live
                    position each time it opens. */
                addChildComponent (nameEditor);
                nameEditor.setEditable (false, true, false);
                nameEditor.setColour (juce::Label::backgroundColourId,
                                      Look::colour (themeToUse, "panel-in"));
                nameEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                nameEditor.onEditorHide = [this] { commitName(); };

                //  A save writes it and leaves it over the same cell (second reading 2026-12-28).
                nameEditor.stay = [this]
                {
                    return [this, id = editing, trim = editingTrim, output = editingOutput]
                    {
                        editing = id;
                        editingTrim = trim;
                        editingOutput = output;
                    };
                };

                addAndMakeVisible (regime);
                addAndMakeVisible (summary);
                addAndMakeVisible (dcaNote);
                regime.setJustificationType (juce::Justification::topLeft);
                summary.setJustificationType (juce::Justification::topLeft);
                dcaNote.setJustificationType (juce::Justification::topLeft);

                /*  FOUR BUTTONS AND NO FLIP (author, 2026-09-22: "I'd rather
                    have fixed add mono and add stereo direct out or mix
                    channels than to flip").

                    A width is decided when an output is made, and changing it
                    afterwards moves every channel below it - which is the
                    repack working correctly and reads, from the patch, as the
                    rig having been re-wired. Saying it once, at the moment
                    the thing is created, is both fewer gestures and fewer
                    surprises; an output of the wrong width is deleted and
                    made again, which is one more click than a flip and says
                    what it is doing. */
                addMonoDirect.setTooltip ("A direct out is where one cue's own channels land. "
                                          "Mono: one interface channel.");
                addStereoDirect.setTooltip ("A direct out is where one cue's own channels land. "
                                            "Stereo: two consecutive interface channels.");
                addMonoMix.setTooltip ("A mix channel is one many cues send into, each at its own "
                                       "level. Mono: one interface channel.");
                addStereoMix.setTooltip ("A mix channel is one many cues send into, each at its own "
                                         "level. Stereo: two consecutive interface channels.");

                addMonoDirect.onClick   = [this] { if (send) send (gesture::createBus ("direct", 1, -1)); };
                addStereoDirect.onClick = [this] { if (send) send (gesture::createBus ("direct", 2, -1)); };
                addMonoMix.onClick      = [this] { if (send) send (gesture::createBus ("mix", 1, -1)); };
                addStereoMix.onClick    = [this] { if (send) send (gesture::createBus ("mix", 2, -1)); };

                /*  HOW MANY CUES CAN SOUND AT ONCE, said in those words rather
                    than as "tracks": the number IS the track count, and what
                    somebody setting it wants to know is how many things they
                    can hear together. It belongs on this tab because it is a
                    decision about the shape of the show's audio, which is what
                    this tab is; the Interface tab beside it is about the
                    device. */
                addAndMakeVisible (polyphony);
                addAndMakeVisible (polyphonyLabel);
                polyphonyLabel.setText ("Cues that can sound at once", juce::dontSendNotification);
                polyphony.setTooltip ("The polyphony ceiling. Applies when you apply the audio"
                                      " settings, as a buffer size does.");
                polyphony.setJustification (juce::Justification::centredLeft);
                polyphony.setInputRestrictions (3, "0123456789");

                polyphony.onReturnKey = [this] { commitPolyphony(); };
                polyphony.onFocusLost = [this] { commitPolyphony(); };

                /*  THE MATRIX, AS A COUNT (namespace draft 156, BMJ): plain
                    numbered outputs after the direct outs and the mixes, which
                    a multichannel cue lands its file's channels on. A number
                    and not a button a press at a time, because a matrix is
                    sixteen outputs or twenty-four and is said once; nought is
                    none. Typed, it is `bus.create`, `bus.width` or
                    `bus.delete`, and Ctrl-Z takes it back. */
                addAndMakeVisible (matrixCount);
                addAndMakeVisible (matrixLabel);
                addAndMakeVisible (matrixNote);
                matrixLabel.setText ("Matrix outputs", juce::dontSendNotification);
                matrixNote.setText ("Plain numbered outputs after these, for multichannel cues.",
                                    juce::dontSendNotification);
                matrixNote.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));
                matrixCount.setTooltip ("How many outputs the matrix has. A multichannel cue sent to the matrix"
                                        " lands its file's channels on consecutive ones, from the one it starts"
                                        " at. Each has its own interface channel and its own trim. 0 is no matrix.");
                matrixCount.setComponentID ("matrix outputs");
                matrixCount.setJustification (juce::Justification::centredLeft);
                matrixCount.setInputRestrictions (3, "0123456789");
                matrixCount.onReturnKey = [this] { commitMatrix(); };
                matrixCount.onFocusLost = [this] { commitMatrix(); };
            }

            void show (std::vector<model::OutputRow> outputs, bool settled, bool editable,
                       int hardwareOutputs, int tracks,
                       std::vector<std::pair<std::string, std::string>> dcaChoicesToShow,
                       const std::vector<std::string>& twice)
            {
                /*  THE MATRIX OUTPUT BY OUTPUT (namespace draft 156): a line
                    each, after every other output, with its own trim. */
                outputs = model::withMatrixOutputs (outputs);

                const auto sameRows = outputs.size() == rows.size()
                                        && dcaChoicesToShow == dcaChoices
                                        && std::equal (outputs.begin(), outputs.end(), rows.begin(),
                                                       [] (const model::OutputRow& a, const model::OutputRow& b)
                                                       {
                                                           return a.id == b.id && a.name == b.name
                                                               && a.kind == b.kind && a.width == b.width
                                                               && a.firstChannel == b.firstChannel
                                                               && a.matrixOutput == b.matrixOutput
                                                               && a.trimWord() == b.trimWord() && a.dca == b.dca;
                                                       });

                dcaChoices = std::move (dcaChoicesToShow);

                /*  WHERE A DCA COUNTS TWICE (WQ), in words under the list: not
                    a refusal - it is how a desk behaves - but a thing a
                    designer should not find out from the level. */
                juce::String note;

                for (const auto& sentence : twice)
                    note << (note.isEmpty() ? "" : " ") << juce::String (sentence);

                if (dcaNote.getText() != note)
                {
                    dcaNote.setText (note, juce::dontSendNotification);
                    resized();
                }

                const auto sameLock = locked == ! editable;

                rows = std::move (outputs);
                locked = ! editable;

                for (auto* button : { &addMonoDirect, &addStereoDirect, &addMonoMix, &addStereoMix })
                    button->setVisible (editable);

                regime.setText (juce::String (model::outputRegime (settled)), juce::dontSendNotification);

                const auto wanted = model::outputChannelCount (rows);

                /*  WHAT THE INTERFACE CAN ACTUALLY CARRY, said here rather than
                    found out at the next GO. Applying the settings is what
                    widens the graph, and a designer who has just added two
                    outputs is exactly the person who needs telling. */
                /*  AND WHETHER THIS SHOW CAN PLAY ANYTHING AT ALL, which is
                    the question the two numbers answer between them: a show
                    with no outputs has nowhere to send sound, and a show that
                    can play nothing at once has nothing to send. Either way
                    every GO ends `no-track` or `bad-route`, and finding that
                    out at the first cue is the failure this line exists to
                    prevent. */
                summary.setText (wanted == 0
                                   ? juce::String ("No outputs yet, so nothing can be heard."
                                                   " Add a direct out above.")
                                   : tracks <= 0
                                     ? juce::String ("No cues can sound at once, so nothing will play."
                                                     " Set a number above.")
                                     : juce::String (wanted) + " output channel" + (wanted == 1 ? "" : "s")
                                         + (hardwareOutputs > 0 && wanted > hardwareOutputs
                                              ? ", and the interface is open at " + juce::String (hardwareOutputs)
                                                + ". Apply while stopped to use the rest."
                                              : juce::String {}),
                                 juce::dontSendNotification);

                /*  REDRAWN WHEN SOMETHING DRAWN HAS MOVED, and not otherwise.
                    This is refreshed with the rest of the window, twenty-five
                    times a second, and a list that repainted on every one of
                    them would be asking the message thread to draw the same
                    rows over and over for nothing. */
                /*  Not while it is being typed into, or a refresh twenty-five
                    times a second would take the caret back on every keystroke. */
                if (! polyphony.hasKeyboardFocus (true) && polyphony.getText() != juce::String (tracks))
                    polyphony.setText (juce::String (tracks), juce::dontSendNotification);

                polyphony.setEnabled (editable);
                tracksShown = tracks;

                if (const auto matrix = juce::String (model::matrixOutputCount (rows));
                    ! matrixCount.hasKeyboardFocus (true) && matrixCount.getText() != matrix)
                    matrixCount.setText (matrix, juce::dontSendNotification);

                matrixCount.setEnabled (editable);

                if (! sameRows)
                    list.updateContent();

                if (! sameRows || ! sameLock)
                    list.repaint();
            }

            void paintOverChildren (juce::Graphics& g) override
            {
                if (dropRow < 0)
                    return;

                /*  WHERE IT WOULD LAND, drawn between two rows rather than on
                    one: the gap is what a move names, and a line on a row
                    would read as "replace this". */
                const auto y = list.getY() + dropRow * list.getRowHeight()
                                 - list.getViewport()->getViewPositionY();

                g.setColour (Look::colour (theme, "picked"));
                g.fillRect (list.getX(), y - 1, list.getWidth(), 2);
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);
                auto bar = area.removeFromTop (30);
                for (auto* button : { &addMonoDirect, &addStereoDirect, &addMonoMix, &addStereoMix })
                    button->setBounds (bar.removeFromLeft (128).reduced (3, 0));
                bar.removeFromLeft (20);
                polyphonyLabel.setBounds (bar.removeFromLeft (220));
                polyphony.setBounds (bar.removeFromLeft (60).reduced (0, 2));
                area.removeFromTop (6);
                auto matrixBar = area.removeFromTop (26);
                matrixLabel.setBounds (matrixBar.removeFromLeft (128).reduced (3, 0));
                matrixCount.setBounds (matrixBar.removeFromLeft (60).reduced (0, 1));
                matrixBar.removeFromLeft (10);
                matrixNote.setBounds (matrixBar);
                area.removeFromTop (8);
                regime.setBounds (area.removeFromTop (34));
                summary.setBounds (area.removeFromBottom (26));
                dcaNote.setBounds (area.removeFromBottom (dcaNote.getText().isEmpty() ? 0 : 40));
                area.removeFromTop (4);
                list.setBounds (area);
            }

        private:
            int getNumRows() override { return static_cast<int> (rows.size()); }

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];
                const auto ink = Look::colour (theme, "ink");

                g.setColour (Look::colour (theme, row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                auto area = juce::Rectangle<int> (0, 0, width, height).reduced (8, 0);

                /*  THE GRIP FIRST, because a row that can be dragged has to
                    look like one - and the cross last, at the far end, where a
                    delete belongs rather than beside the name it would take
                    away. Both are left out entirely under the lock rather than
                    dimmed, which is the window's rule for structure (the
                    new-cue bar does the same). */
                /*  AND NEITHER ON AN OUTPUT OF THE MATRIX (namespace draft
                    156): it is not dragged - the matrix is last - and not
                    deleted alone; the count above is where the matrix grows
                    and goes. */
                if (! locked && entry.matrixOutput < 0)
                {
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.setFont (Look::font (theme, 13.0f));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x89\xa1"), area.removeFromLeft (18),
                                juce::Justification::centred);

                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), area.removeFromRight (24),
                                juce::Justification::centred);
                }
                else
                {
                    area.removeFromLeft (18);
                    area.removeFromRight (24);
                }

                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String (entry.channelWord()), area.removeFromRight (74),
                            juce::Justification::centredLeft);
                g.drawText (juce::String (entry.widthWord()), area.removeFromRight (80),
                            juce::Justification::centredLeft);
                g.drawText (juce::String (entry.kindWord()), area.removeFromRight (96),
                            juce::Justification::centredLeft);

                /*  ITS DCA AND ITS TRIM (namespace draft §38), in words - "no DCA"
                    and "0 dB" fainter than a DCA named or a trim set, the word
                    itself saying which, so it is not the shade alone. */
                //  The matrix takes no DCA (BMH): its cell is empty, not "no DCA" to be clicked.
                const auto dcaWord = entry.matrixOutput >= 0 ? juce::String {} : dcaLabelOf (entry.dca);
                g.setColour (Look::colour (theme, entry.dca.empty() ? "ink-off" : "ink"));
                g.drawText (dcaWord, area.removeFromRight (dcaCellWidth), juce::Justification::centredLeft, true);

                g.setColour (Look::colour (theme, juce::approximatelyEqual (entry.trimDb, 0.0) ? "ink-off" : "ink"));
                g.drawText ("trim " + juce::String (entry.trimWord()), area.removeFromRight (trimCellWidth),
                            juce::Justification::centredLeft);

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (ink);
                g.drawText (juce::String (entry.name), area, juce::Justification::centredLeft, true);
            }

            /*  A DCA by the name a menu gives it, or "no DCA". */
            juce::String dcaLabelOf (const std::string& id) const
            {
                if (id.empty())
                    return "no DCA";

                for (const auto& [key, label] : dcaChoices)
                    if (key == id)
                        return "DCA " + juce::String (label);

                return "DCA ?";
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& event) override
            {
                if (locked || row < 0 || static_cast<std::size_t> (row) >= rows.size() || ! send)
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];

                /*  THE ROW'S WIDTH, NOT THE LIST'S. A scrollbar makes the two
                    differ, and every cell carved from the wrong one is off by
                    its width - which the cue list learned the hard way. */
                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                   : list.getWidth();

                /*  Carved from the right in the painter's own order, so the
                    two stay in step: the cross, then the channels, then the
                    width word.

                    THE WIDTH CELL NO LONGER FLIPS. A width is said when the
                    output is made - there are four buttons for it - and the
                    word here reports rather than offers. `bus.width` is still
                    a command and still tested; nothing in this window sends
                    it. */
                const auto cells = juce::Rectangle<int> (0, 0, width, list.getRowHeight()).reduced (8, 0);
                const auto trimCell = cells.getRight() - 24 - 74 - 80 - 96 - dcaCellWidth - trimCellWidth;
                const auto dcaCell = trimCell + trimCellWidth;

                //  An output of the matrix: its trim, and nothing else to press.
                if (entry.matrixOutput >= 0)
                {
                    if (event.x >= trimCell && event.x < dcaCell)
                        editTrimAt (row);

                    return;
                }

                if (event.x > width - 32)
                    send (gesture::deleteBus (entry.id));
                else if (event.x >= trimCell && event.x < dcaCell)
                    editTrimAt (row);
                else if (event.x >= dcaCell && event.x < dcaCell + dcaCellWidth)
                    chooseDcaFor (entry.id, entry.dca);
                else
                    renameAt (row, event);
            }

            /*  THE TRIM TYPED IN PLACE, in the name's floating editor: Return
                or clicking away writes it, Escape puts it back. "-3", "-3 dB"
                and "-3,5" are all read as the number they mean. */
            void editTrimAt (int row)
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];
                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                const auto right = place.reduced (8, 0).getRight() - 24 - 74 - 80 - 96 - dcaCellWidth;

                editing = entry.id;
                editingTrim = true;
                editingOutput = entry.matrixOutput;
                editingTrims = entry.trims;

                nameEditor.setBounds (juce::Rectangle<int> (right - trimCellWidth, place.getY(),
                                                            trimCellWidth, place.getHeight()));
                nameEditor.setText (juce::String (entry.trimWord()).upToFirstOccurrenceOf (" ", false, false),
                                    juce::dontSendNotification);
                nameEditor.setVisible (true);
                nameEditor.showEditor();
            }

            /*  THE DCA FROM A MENU of the show's, "(none)" first, the one it
                has ticked. */
            void chooseDcaFor (const std::string& busId, const std::string& current)
            {
                if (dcaChoices.size() <= 1)
                {
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "No DCA yet",
                                                            "The show has no DCA to assign. DCAs are made on the"
                                                            " Surfaces tab.");
                    return;
                }

                juce::PopupMenu menu;
                int item = 1;

                for (const auto& [key, label] : dcaChoices)
                    menu.addItem (item++, juce::String (label), true, key == current);

                menu.showMenuAsync (juce::PopupMenu::Options(),
                                    [safe = juce::Component::SafePointer<OutputPage> (this), busId] (int chosen)
                                    {
                                        if (safe == nullptr || chosen <= 0 || safe->send == nullptr)
                                            return;

                                        const auto at = static_cast<std::size_t> (chosen - 1);

                                        if (at < safe->dcaChoices.size())
                                            safe->send (gesture::setNode ("/godot/bus/" + busId + "/dca",
                                                                          safe->dcaChoices[at].first));
                                    });
            }

            /*  A DOUBLE CLICK IS THE SAME THING TWICE now that one click
                opens the editor. Kept rather than removed, because a hand that
                has learned to double-click a name should not be punished for
                it - the second click lands in the editor the first one
                opened. */
            void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override {}

            /*  WHERE THE NAME IS DRAWN, carved exactly as the painter carves
                it: the grip off the left, and the cross, channels, width and
                kind off the right. One arithmetic, so a click cannot land
                somewhere the eye says is a name. */
            static juce::Rectangle<int> nameCellOf (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);
                area.removeFromLeft (18);
                area.removeFromRight (24 + 74 + 80 + 96 + dcaCellWidth + trimCellWidth);
                return area;
            }

            /*  RENAMED IN PLACE (author, 2026-09-22: "can we directly rename
                in the output list rather than double click, validate and
                all?"). One click on the name opens an editor over it, Return
                or clicking away commits, Escape puts it back. One floating
                editor rather than a component per row: a list of outputs is a
                handful of rows and only one of them can be being typed into.  */
            void renameAt (int row, const juce::MouseEvent& event)
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                   : list.getWidth();

                const auto cell = nameCellOf (juce::Rectangle<int> (0, 0, width, list.getRowHeight()));

                if (event.x < cell.getX() || event.x >= cell.getRight())
                    return;

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                editing = rows[static_cast<std::size_t> (row)].id;

                nameEditor.setBounds (nameCellOf (place));
                nameEditor.setText (juce::String (rows[static_cast<std::size_t> (row)].name),
                                    juce::dontSendNotification);
                nameEditor.setVisible (true);
                nameEditor.showEditor();
            }

            bool isInterestedInDragSource (const SourceDetails& details) override
            {
                return ! locked && details.description.isString();
            }

            void itemDragMove (const SourceDetails& details) override
            {
                const auto row = rowAt (details.localPosition);

                if (row != dropRow)
                {
                    dropRow = row;
                    list.repaint();
                }
            }

            void itemDragExit (const SourceDetails&) override
            {
                dropRow = -1;
                list.repaint();
            }

            void itemDropped (const SourceDetails& details) override
            {
                const auto row = rowAt (details.localPosition);
                const auto id = details.description.toString().toStdString();

                dropRow = -1;
                list.repaint();

                if (locked || ! send || id.empty())
                    return;

                /*  A POSITION IN THE LIST AS IT STANDS, the dragged output
                    still counted - `bus.move`'s convention, which is
                    `object.move`'s, which is `juce::ValueTree::moveChild`'s. A
                    drop BELOW a row means after it, and dropping an output on
                    itself is not a move at all. */
                const auto from = indexOf (id);

                if (from < 0 || row < 0)
                    return;

                const auto to = row > from ? row - 1 : row;

                if (to != from)
                    send (gesture::moveBus (id, to));
            }

            juce::var getDragSourceDescription (const juce::SparseSet<int>& selected) override
            {
                /*  THE IDENTIFIER, never the row number - a drag that carried a
                    position would name a row that may have moved by the time
                    it lands. The cue list settled this; the rule is the same
                    here. */
                if (locked || selected.isEmpty())
                    return {};

                const auto row = selected[0];

                if (row < 0 || static_cast<std::size_t> (row) >= rows.size()
                      || rows[static_cast<std::size_t> (row)].matrixOutput >= 0)
                    return {};

                return juce::var (juce::String (rows[static_cast<std::size_t> (row)].id));
            }

            /*  Which gap in the list a point is nearest, counted in rows: 0 is
                above the first output and `rows.size()` is past the last. Half
                a row down is what turns "on this row" into "after it". */
            int rowAt (juce::Point<int> where) const
            {
                const auto inList = where - list.getPosition();
                const auto height = juce::jmax (1, list.getRowHeight());
                const auto row = (inList.y + height / 2) / height;

                return juce::jlimit (0, static_cast<int> (rows.size()), row);
            }

            int indexOf (const std::string& id) const
            {
                for (std::size_t at = 0; at < rows.size(); ++at)
                    if (rows[at].id == id)
                        return static_cast<int> (at);

                return -1;
            }

            void commitPolyphony()
            {
                const auto wanted = polyphony.getText().trim();

                //  Unchanged is not a write: a save asked again was a save each time (second reading 2026-12-28).
                if (! send || wanted.isEmpty() || wanted.getIntValue() == tracksShown)
                    return;

                send (gesture::setNode ("/godot/audio/tracks",
                                        juce::String (wanted.getIntValue()).toStdString()));
            }

            /*  THE MATRIX'S SIZE, typed: made when there was none, removed at
                nought, made wider or narrower otherwise - at its end, so no
                other output's channels move. */
            void commitMatrix()
            {
                const auto typed = matrixCount.getText().trim();

                if (! send || typed.isEmpty() || locked)
                    return;

                const auto wanted = typed.getIntValue();
                const auto has = model::matrixOutputCount (rows);
                const auto id = model::matrixIdOf (rows);

                if (wanted == has)
                    return;

                if (id.empty())
                    send (gesture::createBus ("matrix", wanted, -1));
                else if (wanted <= 0)
                    send (gesture::deleteBus (id));
                else
                    send (gesture::setBusWidth (id, wanted));
            }

            void commitName()
            {
                const auto typed = nameEditor.getText().trim().toStdString();
                const auto id = editing;
                const auto trim = editingTrim;
                const auto output = editingOutput;

                editing.clear();
                editingTrim = false;
                editingOutput = -1;
                nameEditor.setVisible (false);

                if (id.empty() || typed.empty() || nameEditor.untouched() || send == nullptr)
                    return;

                if (trim)
                {
                    /*  Read as every level is (audit 2027-01-02, C41): a comma is a
                        decimal point, and a minus pasted from a document or typed with
                        Option on a Mac is a minus - taken for a stray character, -6
                        was +6. What is no number writes nothing. */
                    const auto read = spatcore::ui::typed::number (juce::String (typed));
                    const auto number = read.has_value() ? juce::String (osc::formatDouble (std::round (static_cast<double> (*read) * 1.0e4) / 1.0e4))
                                                         : juce::String();

                    //  One output of the matrix: its place in the matrix's list of them.
                    if (number.isNotEmpty() && output >= 0)
                        send (gesture::setNode ("/godot/bus/" + id + "/trims",
                                                model::trimsWith (editingTrims, output, number.toStdString())));
                    else if (number.isNotEmpty())
                        send (gesture::setNode ("/godot/bus/" + id + "/trim", number.toStdString()));

                    return;
                }

                send (gesture::setNode ("/godot/bus/" + id + "/name", typed));
            }

            const model::Theme& theme;
            std::function<void (Event)> send;
            std::vector<model::OutputRow> rows;
            bool locked = false;
            int dropRow = -1;
            juce::ListBox list;
            juce::TextButton addMonoDirect { "+ mono out" }, addStereoDirect { "+ stereo out" },
                             addMonoMix { "+ mono mix" }, addStereoMix { "+ stereo mix" };
            /*  The one floating name editor, and which output it is over.
                Empty when nothing is being typed into. */
            typedBox::CellLabel nameEditor;
            std::string editing;
            bool editingTrim = false;

            /*  And, when it is the trim of one output of the matrix, which
                output and the matrix's trims as they stood. */
            int editingOutput = -1;
            std::vector<double> editingTrims;

            /*  The show's DCAs as the menu offers them, "(none)" first, and the
                two cells' widths, which the painter and the click share. */
            std::vector<std::pair<std::string, std::string>> dcaChoices;
            static constexpr int trimCellWidth = 86, dcaCellWidth = 120;

            juce::Label regime, summary, polyphonyLabel, dcaNote, matrixLabel, matrixNote;
            juce::TextEditor polyphony, matrixCount;
            int tracksShown = -1;
        };

        /*  THE INPUT LIST (Phase 9b, namespace draft §18.2): the show's named
            inputs, the output list's twin for the other side of the interface.
            "Voix solo" is what somebody wrote down and "input 3" is a fact
            about a patch (PRD §3.9b), so a mic cue names one of these.

            EVERY ROW IS A COMMAND, as the outputs' are: a rename is a
            `node.set`, the two add buttons, the cross and a dragged row are
            `input.create`, `input.delete` and `input.move`, and Ctrl-Z takes
            any of them back.

            AND EVERY ROW HAS A METER, which the outputs do not: whether the
            microphone is alive is the soundcheck's first question, and it is
            answered here before anybody presses GO. Where an input is not
            arriving at all, the row says why in words instead. */
        class InputPage final : public juce::Component,
                                public juce::DragAndDropContainer,
                                public juce::DragAndDropTarget,
                                private juce::ListBoxModel
        {
        public:
            InputPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                list.setModel (this);
                list.setRowHeight (34);
                list.setOutlineThickness (0);
                list.setColour (juce::ListBox::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                addAndMakeVisible (list);

                for (auto* button : { &addMono, &addStereo })
                    addAndMakeVisible (*button);

                addChildComponent (nameEditor);
                nameEditor.setEditable (false, true, false);
                nameEditor.setColour (juce::Label::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                nameEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                nameEditor.onEditorHide = [this] { commitName(); };

                //  A save writes it and leaves it over the same name (second reading 2026-12-28).
                nameEditor.stay = [this]
                {
                    return [this, id = editing] { editing = id; };
                };

                addAndMakeVisible (regime);
                addAndMakeVisible (summary);
                regime.setJustificationType (juce::Justification::topLeft);
                summary.setJustificationType (juce::Justification::topLeft);

                addMono.setTooltip ("A microphone or a mono line: one logical input.");
                addStereo.setTooltip ("A stereo line - a keyboard, another machine: two consecutive logical inputs.");

                addMono.onClick   = [this] { if (send) send (gesture::createInput (1, -1)); };
                addStereo.onClick = [this] { if (send) send (gesture::createInput (2, -1)); };
            }

            void show (std::vector<model::InputRow> inputs, bool settled, bool editable)
            {
                const auto sameRows = inputs.size() == rows.size()
                                        && std::equal (inputs.begin(), inputs.end(), rows.begin(),
                                                       [] (const model::InputRow& a, const model::InputRow& b)
                                                       {
                                                           return a.id == b.id && a.name == b.name
                                                               && a.width == b.width
                                                               && a.firstChannel == b.firstChannel
                                                               && a.problem == b.problem;
                                                       });

                /*  THE METERS MOVE WITHOUT THE ROWS CHANGING, so they are
                    compared on their own: a repaint when a meter has moved by
                    more than a sliver, and none for a list of silent inputs. */
                auto metersMoved = inputs.size() != rows.size();

                for (std::size_t at = 0; ! metersMoved && at < inputs.size(); ++at)
                    metersMoved = std::abs (inputs[at].meterFill() - rows[at].meterFill()) > 0.01;

                const auto sameLock = locked == ! editable;

                rows = std::move (inputs);
                locked = ! editable;

                for (auto* button : { &addMono, &addStereo })
                    button->setVisible (editable);

                regime.setText (juce::String (model::inputRegime (settled)), juce::dontSendNotification);

                const auto wanted = model::inputChannelCount (rows);

                /*  HOW MANY, and nothing about the interface: each row says in
                    words when it is not arriving, which is where somebody
                    looking for a dead microphone is looking already. */
                summary.setText (wanted == 0
                                   ? juce::String ("No inputs yet. Add one to hear a microphone or a line"
                                                   " through a mic cue.")
                                   : juce::String (wanted) + " logical input" + (wanted == 1 ? "" : "s") + ".",
                                 juce::dontSendNotification);

                if (! sameRows)
                    list.updateContent();

                if (! sameRows || ! sameLock || metersMoved)
                    list.repaint();
            }

            void paintOverChildren (juce::Graphics& g) override
            {
                if (dropRow < 0)
                    return;

                const auto y = list.getY() + dropRow * list.getRowHeight()
                                 - list.getViewport()->getViewPositionY();

                g.setColour (Look::colour (theme, "picked"));
                g.fillRect (list.getX(), y - 1, list.getWidth(), 2);
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);
                auto bar = area.removeFromTop (30);

                for (auto* button : { &addMono, &addStereo })
                    button->setBounds (bar.removeFromLeft (128).reduced (3, 0));

                area.removeFromTop (8);
                regime.setBounds (area.removeFromTop (34));
                summary.setBounds (area.removeFromBottom (26));
                area.removeFromTop (4);
                list.setBounds (area);
            }

        private:
            int getNumRows() override { return static_cast<int> (rows.size()); }

            /*  The columns off the right, in one place so the painter and the
                click carve the same cells: the cross, the channels, the width,
                then the meter - which is wide, because it is read at a glance
                from across the booth. */
            static constexpr int crossWidth = 24, channelsWidth = 64, widthWidth = 80, meterWidth = 190;

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];

                g.setColour (Look::colour (theme, row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                auto area = juce::Rectangle<int> (0, 0, width, height).reduced (8, 0);

                if (! locked)
                {
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.setFont (Look::font (theme, 13.0f));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x89\xa1"), area.removeFromLeft (18),
                                juce::Justification::centred);

                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), area.removeFromRight (crossWidth),
                                juce::Justification::centred);
                }
                else
                {
                    area.removeFromLeft (18);
                    area.removeFromRight (crossWidth);
                }

                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String (entry.channelWord()), area.removeFromRight (channelsWidth),
                            juce::Justification::centredLeft);
                g.drawText (juce::String (entry.widthWord()), area.removeFromRight (widthWidth),
                            juce::Justification::centredLeft);

                /*  THE METER, OR WHY THERE IS NONE. A bar lit in proportion
                    and its number beside it in dB - never the colour alone
                    (§4.8) - or, for an input that is not arriving, the reason
                    in words where the bar would be. */
                auto meterCell = area.removeFromRight (meterWidth);
                meterCell.removeFromRight (12);   // air between the number and the width word
                auto meter = meterCell.reduced (6, 10);

                if (! entry.problem.empty())
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String (entry.problem), meter.expanded (0, 8),
                                juce::Justification::centredLeft, true);
                }
                else
                {
                    auto number = meter.removeFromRight (56);

                    g.setColour (Look::colour (theme, "rule"));
                    g.drawRect (meter);

                    const auto lit = meter.reduced (1).withWidth (juce::roundToInt (entry.meterFill()
                                                                                      * static_cast<double> (meter.getWidth() - 2)));
                    g.setColour (Look::colour (theme, entry.meterDb > -6.0 ? "failed" : "live"));
                    g.fillRect (lit);

                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (entry.meterDb <= -119.0 ? juce::String ("-inf")
                                                        : juce::String (entry.meterDb, 1) + " dB",
                                number, juce::Justification::centredRight);
                }

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, "ink"));
                g.drawText (juce::String (entry.name), area, juce::Justification::centredLeft, true);
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& event) override
            {
                if (locked || row < 0 || static_cast<std::size_t> (row) >= rows.size() || ! send)
                    return;

                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                   : list.getWidth();

                if (event.x > width - 32)
                    send (gesture::deleteInput (rows[static_cast<std::size_t> (row)].id));
                else
                    renameAt (row, event);
            }

            void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override {}

            static juce::Rectangle<int> nameCellOf (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);
                area.removeFromLeft (18);
                area.removeFromRight (crossWidth + channelsWidth + widthWidth + meterWidth);
                return area;
            }

            void renameAt (int row, const juce::MouseEvent& event)
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                   : list.getWidth();

                const auto cell = nameCellOf (juce::Rectangle<int> (0, 0, width, list.getRowHeight()));

                if (event.x < cell.getX() || event.x >= cell.getRight())
                    return;

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                editing = rows[static_cast<std::size_t> (row)].id;

                nameEditor.setBounds (nameCellOf (place));
                nameEditor.setText (juce::String (rows[static_cast<std::size_t> (row)].name),
                                    juce::dontSendNotification);
                nameEditor.setVisible (true);
                nameEditor.showEditor();
            }

            bool isInterestedInDragSource (const SourceDetails& details) override
            {
                return ! locked && details.description.isString();
            }

            void itemDragMove (const SourceDetails& details) override
            {
                const auto row = rowAt (details.localPosition);

                if (row != dropRow)
                {
                    dropRow = row;
                    list.repaint();
                }
            }

            void itemDragExit (const SourceDetails&) override
            {
                dropRow = -1;
                list.repaint();
            }

            void itemDropped (const SourceDetails& details) override
            {
                const auto row = rowAt (details.localPosition);
                const auto id = details.description.toString().toStdString();

                dropRow = -1;
                list.repaint();

                if (locked || ! send || id.empty())
                    return;

                const auto from = indexOf (id);

                if (from < 0 || row < 0)
                    return;

                const auto to = row > from ? row - 1 : row;

                if (to != from)
                    send (gesture::moveInput (id, to));
            }

            juce::var getDragSourceDescription (const juce::SparseSet<int>& selected) override
            {
                if (locked || selected.isEmpty())
                    return {};

                const auto row = selected[0];

                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return {};

                return juce::var (juce::String (rows[static_cast<std::size_t> (row)].id));
            }

            int rowAt (juce::Point<int> where) const
            {
                const auto inList = where - list.getPosition();
                const auto height = juce::jmax (1, list.getRowHeight());
                const auto row = (inList.y + height / 2) / height;

                return juce::jlimit (0, static_cast<int> (rows.size()), row);
            }

            int indexOf (const std::string& id) const
            {
                for (std::size_t at = 0; at < rows.size(); ++at)
                    if (rows[at].id == id)
                        return static_cast<int> (at);

                return -1;
            }

            void commitName()
            {
                const auto typed = nameEditor.getText().trim().toStdString();
                const auto id = editing;

                editing.clear();
                nameEditor.setVisible (false);

                if (id.empty() || typed.empty() || nameEditor.untouched() || send == nullptr)
                    return;

                send (gesture::setNode ("/godot/input/" + id + "/name", typed));
            }

            const model::Theme& theme;
            std::function<void (Event)> send;
            std::vector<model::InputRow> rows;
            bool locked = false;
            int dropRow = -1;
            juce::ListBox list;
            juce::TextButton addMono { "+ mono input" }, addStereo { "+ stereo input" };
            typedBox::CellLabel nameEditor;
            std::string editing;
            juce::Label regime, summary;
        };



        /*  THE PORTS THIS SHOW SENDS ON, AND THE CABLES THEY TURNED OUT TO BE.

            Two different kinds of fact, side by side, which is the whole point
            of the tab. The NAME column is the show's - "Lights", "The desk" -
            and travels in the file; a cue names that port by identifier, so
            renaming it silences nothing. The two device columns are this
            BUILDING'S, and the same show at the next venue finds different
            ones. Moving an interface to another socket is one edit here and
            not one per cue (author, 2026-09-22).

            THE MENUS OFFER WHAT THIS MACHINE HAS, read from the engine rather
            than from JUCE: the window never opens a MIDI device to look at it,
            for the same reason the audio tab reads its capabilities through
            the snapshot - only the engine owns an open device.

            WHAT IS NOT SHOWN IS THE IDENTIFIER. A port remembers the
            operating system's own name for the cable it matched, because that
            is the only thing that tells two identical interfaces apart, but
            it is the machine's bookkeeping and means nothing to a person. It
            is written and read and never drawn.
        */
        class MidiPage final : public juce::Component,
                               private juce::ListBoxModel
        {
        public:
            MidiPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                list.setModel (this);
                list.setRowHeight (34);
                list.setOutlineThickness (0);
                list.setColour (juce::ListBox::backgroundColourId,
                                Look::colour (themeToUse, "panel-in"));
                addAndMakeVisible (list);

                addAndMakeVisible (addPort);
                addPort.setTooltip ("Declare a port this show sends on. Name it for what it"
                                    " drives - \"Lights\", \"The desk\" - and say which cable"
                                    " that is beside it.");
                addPort.onClick = [this]
                {
                    if (send)
                        send (gesture::createPort (freeName()));
                };

                addChildComponent (cellEditor);
                cellEditor.setEditable (false, true, false);
                cellEditor.setColour (juce::Label::backgroundColourId,
                                      Look::colour (themeToUse, "panel-in"));
                cellEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                cellEditor.onEditorHide = [this] { commitName(); };

                //  A save writes it and leaves it over the same cell (second reading 2026-12-28).
                cellEditor.stay = [this]
                {
                    return [this, id = editing] { editing = id; };
                };

                /*  ONE MENU, MOVED TO WHICHEVER CELL WAS CLICKED, for the
                    reason the editor above is one: a list of ports is a
                    handful of rows and only one cell can be being chosen
                    from. It is filled at the moment it opens, from the
                    reading this pass already has. */
                addChildComponent (chooser);
                chooser.onChange = [this] { commitDevice(); };

                addAndMakeVisible (summary);
                summary.setJustificationType (juce::Justification::centredLeft);

                /*  WINDOWS' MIDI SERVICE STUCK (engine/midi/MidiService.h; the
                    author, 2026-12-01: "add a button in the MIDI panel for the
                    restart if it's detected as stuck. This way the user can
                    chose when to do it"). Here and nowhere else, and only while
                    it is so: this is where somebody comes when a device does
                    not show. */
                addChildComponent (serviceNote);
                serviceNote.setJustificationType (juce::Justification::centredLeft);
                serviceNote.setMinimumHorizontalScale (1.0f);
                serviceNote.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));

                addChildComponent (restartService);
                restartService.setTooltip ("Restarts Windows' MIDI service, which Windows asks your permission for,"
                                           " then looks for the MIDI devices again. Every MIDI device on this"
                                           " computer is cut for a moment.");
                restartService.onClick = [this]
                {
                    if (send)
                        send (gesture::midiRestartService());
                };
            }

            /*  What Windows' MIDI service is doing, every pass: the note and its
                button shown only while a device some port wants is plugged in
                with no port, or a restart is on its way. */
            void showService (model::MidiService now)
            {
                if (now == service)
                    return;

                service = std::move (now);

                juce::String devices;

                for (std::size_t at = 0; at < service.stuck.size(); ++at)
                    devices << (at == 0 ? "" : at + 1 == service.stuck.size() ? " and " : ", ")
                            << "the " << juce::String::fromUTF8 (service.stuck[at].c_str());

                const auto restarting = service.restart == "restarting";
                const auto stuck = ! service.stuck.empty();
                const auto plural = service.stuck.size() > 1;

                juce::String words;

                if (restarting)
                    words = "Restarting Windows' MIDI service: answer Yes at Windows' prompt. The MIDI devices"
                            " are looked for again as soon as it is done.";
                else if (stuck && service.restart == "done")
                    words = "Windows' MIDI service was restarted, and " + devices + (plural ? " still have" : " still has")
                            + " no port. Restart the computer (Start > Restart, not Shut down).";
                else if (stuck)
                    words = (service.restart == "refused"
                               ? juce::String ("The last restart did not happen - refused at Windows' prompt, or it failed. ")
                               : juce::String())
                            + "Windows' MIDI service is stuck: " + devices + (plural ? " are" : " is")
                            + " plugged in and working, but Windows gives " + (plural ? "them" : "it")
                            + " no port. Restarting the service cuts every MIDI device on this computer for a moment:"
                              " do it when nothing is playing.";

                serviceNote.setText (words, juce::dontSendNotification);
                serviceNote.setVisible (words.isNotEmpty());
                restartService.setVisible (stuck && ! restarting);
                resized();
            }

            void show (std::vector<model::PortRow> ports, std::vector<std::string> inputsNow,
                       std::vector<std::string> outputsNow, bool editable, int scansNow = 0)
            {
                const auto sameRows = ports.size() == rows.size()
                                        && std::equal (ports.begin(), ports.end(), rows.begin(),
                                                       [] (const model::PortRow& a,
                                                           const model::PortRow& b)
                                                       {
                                                           return a.id == b.id && a.name == b.name
                                                               && a.outputDevice == b.outputDevice
                                                               && a.inputDevice == b.inputDevice
                                                               && a.rx == b.rx && a.tx == b.tx
                                                               && a.audible == b.audible
                                                               && a.doh == b.doh
                                                               && a.dohRollback == b.dohRollback
                                                               && a.bound == b.bound
                                                               && a.problem == b.problem;
                                                       });

                const auto sameLock = locked == ! editable;

                rows = std::move (ports);
                inputs = std::move (inputsNow);
                outputs = std::move (outputsNow);
                locked = ! editable;
                scans = scansNow;

                addPort.setVisible (editable);

                /*  A MENU WAITING FOR THE DEVICES TO BE LOOKED FOR AGAIN (§64)
                    opens once the engine has looked - the count moved past what
                    it was when the menu was asked for - or half a second on,
                    with what there is. Its row is found again by the port's id:
                    the list may have moved meanwhile. */
                if (waiting.has_value())
                {
                    const auto asked = *waiting;
                    const auto looked = scans != asked.scans;
                    const auto late = juce::Time::getMillisecondCounter() - asked.at > 500u;

                    if (looked || late || locked || ! isShowing())
                    {
                        waiting.reset();

                        for (std::size_t at = 0; at < rows.size(); ++at)
                            if (rows[at].id == asked.port && ! locked && isShowing())
                                openChooser (static_cast<int> (at), asked.width, asked.output);
                    }
                }

                /*  WHAT THIS MACHINE HAS, said once under the list rather than
                    per row: a rig with no MIDI at all is the case somebody
                    needs told, and a menu with nothing in it does not say it. */
                summary.setText (outputs.empty() && inputs.empty()
                                   ? juce::String ("This machine has no MIDI ports. A port can"
                                                   " still be declared; its cues will fail until"
                                                   " there is a cable.")
                                   : juce::String (static_cast<int> (inputs.size())) + " input"
                                       + (inputs.size() == 1 ? "" : "s") + ", "
                                       + juce::String (static_cast<int> (outputs.size())) + " output"
                                       + (outputs.size() == 1 ? "" : "s") + " on this machine."
                                         " A port that cannot find its cable says so on its row.",
                                 juce::dontSendNotification);

                if (! sameRows)
                    list.updateContent();

                if (! sameRows || ! sameLock)
                    list.repaint();
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);

                auto bar = area.removeFromTop (30);
                addPort.setBounds (bar.removeFromLeft (128).reduced (3, 0));

                //  The stuck service's note, under the bar, its button at the right.
                if (serviceNote.isVisible())
                {
                    area.removeFromTop (6);
                    auto note = area.removeFromTop (44);

                    if (restartService.isVisible())
                        restartService.setBounds (note.removeFromRight (230).withSizeKeepingCentre (230, 30));

                    serviceNote.setBounds (note.reduced (3, 0));
                }

                summary.setBounds (area.removeFromBottom (32));

                area.removeFromTop (6);
                heading = area.removeFromTop (20);
                area.removeFromTop (2);
                list.setBounds (area);
            }

            void paint (juce::Graphics& g) override
            {
                g.setFont (Look::font (theme, 11.0f));
                g.setColour (Look::colour (theme, "ink-off"));

                const auto cells = cellsFor (heading.withWidth (rowWidth()));
                const char* names[] { "Port", "Sends on", "Listens to", "Rx", "Tx", "Sound", "Doh!", "Rollback",
                                      "State" };

                for (auto at = 0; at < 9; ++at)
                    g.drawText (names[at], cells[static_cast<std::size_t> (at)],
                                juce::Justification::centredLeft);
            }

        private:
            int rowWidth() const
            {
                if (const auto* viewport = list.getViewport())
                    if (const auto* viewed = viewport->getViewedComponent())
                        if (viewed->getWidth() > 0)
                            return viewed->getWidth();

                return list.getWidth();
            }

            /*  One carve for the painter and the hit test, so a click cannot
                land somewhere the eye says is another column. */
            /*  AND, AFTER TX, WHAT DOH! ASKS OF THE PORT (PRD §3.32; the
                author, 2026-10-01): whether it plays sound - a synth, not a
                desk, so a MIDI cue sent here makes its scene heard - and what a
                Doh! does with what was sent here. Taken from the name. */
            static std::array<juce::Rectangle<int>, 10> cellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);

                const auto cross = area.removeFromRight (24);
                const auto state = area.removeFromRight (190);

                /*  And the port's general go-back command for Doh! (2026-10-03,
                    OV-OX), typed in place. */
                const auto rollback = area.removeFromRight (150);
                const auto doh = area.removeFromRight (80);
                const auto sound = area.removeFromRight (56);
                const auto tx = area.removeFromRight (42);
                const auto rx = area.removeFromRight (42);
                const auto listens = area.removeFromRight (210);
                const auto sends = area.removeFromRight (210);

                return { area, sends, listens, rx, tx, sound, doh, rollback, state, cross };
            }

            enum class Cell { name, sends, listens, rx, tx, sound, doh, rollback, state, cross };

            static Cell cellAt (int x, int width)
            {
                const auto cells = cellsFor (juce::Rectangle<int> (0, 0, width, 34));
                const Cell order[] { Cell::name, Cell::sends, Cell::listens,
                                     Cell::rx, Cell::tx, Cell::sound, Cell::doh, Cell::rollback, Cell::state,
                                     Cell::cross };

                for (auto at = 0; at < 10; ++at)
                    if (x >= cells[static_cast<std::size_t> (at)].getX()
                          && x < cells[static_cast<std::size_t> (at)].getRight())
                        return order[at];

                return Cell::state;
            }

            /*  WHAT THE TWO DOH! CELLS MEAN, on the row: the list has no
                tooltip per cell, and these are the two a person cannot guess. */
            juce::String getTooltipForRow (int) override
            {
                return "Sound: a MIDI cue sent here makes its scene heard for Doh! - a synth, not a desk. "
                       "Doh!: what Doh! does with what a cue sent here. Meh (the default): it is the "
                       "device's operator's - nothing put back, nothing sent again. Undo(h): sent again "
                       "by the corrected GO. Rollback: under Undo(h), the message Doh! sends on the port "
                       "to take back what was sent - programChange 1 11, or sysex then its hex. Empty: "
                       "each cue's previous command.";
            }

            int getNumRows() override { return static_cast<int> (rows.size()); }

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];

                g.setColour (Look::colour (theme, row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                const auto cells = cellsFor (juce::Rectangle<int> (0, 0, width, height));

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, "ink"));
                g.drawText (juce::String (entry.name), cells[0],
                            juce::Justification::centredLeft, true);

                /*  A DASH AND NOT A BLANK for a device nobody has chosen. An
                    empty cell reads as a value that failed to draw; a dash is
                    somebody not having said yet. */
                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, entry.outputDevice.empty() ? "ink-off" : "ink-dim"));
                g.drawText (entry.outputDevice.empty() ? juce::String::fromUTF8 ("\xe2\x80\x93")
                                                       : juce::String (entry.outputDevice),
                            cells[1], juce::Justification::centredLeft, true);

                g.setColour (Look::colour (theme, entry.inputDevice.empty() ? "ink-off" : "ink-dim"));
                g.drawText (entry.inputDevice.empty() ? juce::String::fromUTF8 ("\xe2\x80\x93")
                                                      : juce::String (entry.inputDevice),
                            cells[2], juce::Justification::centredLeft, true);

                for (auto at = 0; at < 3; ++at)
                {
                    const auto on = at == 0 ? entry.rx : at == 1 ? entry.tx : entry.audible;

                    g.setColour (Look::colour (theme, on ? "ink" : "ink-off"));
                    g.drawText (on ? "ON" : "OFF", cells[static_cast<std::size_t> (3 + at)],
                                juce::Justification::centredLeft);
                }

                /*  DOH!'S SETTING IN WORDS (4.8): Meh, the default, or
                    Undo(h) - the author's words, 2026-10-02. */
                g.setColour (Look::colour (theme, entry.doh == "takeBack" ? "ink" : "ink-dim"));
                g.drawText (juce::String (entry.dohWord()), cells[6], juce::Justification::centredLeft, true);

                /*  The rollback, faint under Meh, which never reads it. */
                g.setColour (Look::colour (theme, entry.doh == "takeBack" ? "ink" : "ink-off"));
                g.drawText (juce::String (entry.dohRollback), cells[7], juce::Justification::centredLeft, true);

                /*  THE STATE IN WORDS, and the sentence when there is one -
                    never a colour on its own (4.8). */
                g.setColour (Look::colour (theme, entry.problem.empty() ? "ink-dim" : "failed"));
                g.drawText (juce::String (entry.problem.empty() ? entry.stateWord() : entry.problem),
                            cells[8], juce::Justification::centredLeft, true);

                if (! locked)
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[9],
                                juce::Justification::centred);
                }
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& event) override
            {
                if (locked || row < 0 || static_cast<std::size_t> (row) >= rows.size() || ! send)
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];
                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                   : list.getWidth();
                const auto base = "/godot/port/" + entry.id + "/";

                switch (cellAt (event.x, width))
                {
                    case Cell::cross:   send (gesture::deleteObject (entry.id)); return;
                    case Cell::rx:      send (gesture::setNode (base + "rx", entry.rx ? "false" : "true")); return;
                    case Cell::tx:      send (gesture::setNode (base + "tx", entry.tx ? "false" : "true")); return;
                    case Cell::sound:   send (gesture::setNode (base + "audible", entry.audible ? "false" : "true")); return;
                    case Cell::doh:     send (gesture::setNode (base + "doh", entry.doh == "takeBack" ? "leave" : "takeBack")); return;
                    case Cell::name:    renameAt (row, width, false); return;
                    case Cell::rollback: renameAt (row, width, true); return;
                    case Cell::sends:   chooseAt (row, width, true); return;
                    case Cell::listens: chooseAt (row, width, false); return;
                    case Cell::state:   return;
                }
            }

            void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override {}

            /*  THE NAME, OR DOH!'S ROLLBACK: the same editor over either cell. */
            void renameAt (int row, int width, bool rollback)
            {
                const auto& entry = rows[static_cast<std::size_t> (row)];

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                editing = entry.id;
                editingRollback = rollback;
                cellEditor.setBounds (cellsFor (place.withWidth (width).withX (list.getX()))[rollback ? 7u : 0u]);
                cellEditor.setText (juce::String (rollback ? entry.dohRollback : entry.name),
                                    juce::dontSendNotification);
                cellEditor.setVisible (true);
                cellEditor.showEditor();
            }

            /*  THE DEVICES LOOKED FOR AGAIN BEFORE THE MENU OPENS (author,
                2026-10-15: "Can the screen detection, MIDI detection, Audio
                device detection happen in the Show Settings panel when
                clicking on the drop down menu again and not just when the
                program starts?"): `midi.rescan` first, and the menu when the
                engine has looked - a device plugged in a moment ago is in it,
                and a port waiting for that device has been tried again. */
            void chooseAt (int row, int width, bool output)
            {
                if (! send)
                {
                    openChooser (row, width, output);
                    return;
                }

                send (gesture::midiRescan());
                waiting = Waiting { rows[static_cast<std::size_t> (row)].id, width, output, scans,
                                    juce::Time::getMillisecondCounter() };
            }

            void openChooser (int row, int width, bool output)
            {
                const auto& entry = rows[static_cast<std::size_t> (row)];

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                choosing = entry.id;
                choosingOutput = output;

                chooser.clear (juce::dontSendNotification);

                /*  NOTHING IS A CHOICE. A port that used to send somewhere and
                    should not any more has to be sayable, and it is the first
                    item because that is where a hand looks for it. */
                auto at = 1;
                chooser.addItem ("(none)", at++);

                /*  The devices as they are now, kept with the menu: its answer
                    is a place in this list, and the list read on every pass may
                    move under an open menu once devices are looked for again. */
                offered = output ? outputs : inputs;
                const auto& devices = offered;

                for (const auto& device : devices)
                    chooser.addItem (juce::String (device), at++);

                const auto& wanted = output ? entry.outputDevice : entry.inputDevice;
                auto selected = 1;

                for (std::size_t index = 0; index < devices.size(); ++index)
                    if (devices[index] == wanted)
                        selected = static_cast<int> (index) + 2;

                /*  A DEVICE THE SHOW ASKS FOR AND THIS MACHINE LACKS IS STILL
                    IN THE MENU, at the end and marked, rather than silently
                    absent: the show travelled, the name is what somebody
                    decided, and a menu that dropped it would make choosing
                    anything else look like a correction rather than a change. */
                if (selected == 1 && ! wanted.empty())
                {
                    chooser.addItem (juce::String (wanted) + "  (not on this machine)", at);
                    selected = at;
                }

                /*  AND ONE THAT IS HERE ONLY AS ANOTHER UNIT OF THAT NAME is not
                    ticked (proofread 2026-12-28, C1): it is not what the port
                    has, and a ticked line picked again is no choice at all - so
                    the spare could not be put in its place. */
                if (entry.isAnotherUnit (wanted))
                    selected = 0;

                chooser.setSelectedId (selected, juce::dontSendNotification);
                chooser.setBounds (cellsFor (place.withWidth (width).withX (list.getX()))
                                     [output ? 1 : 2]);
                chooser.setVisible (true);
                chooser.showPopup();
            }

            void commitName()
            {
                const auto id = editing;

                editing.clear();
                cellEditor.setVisible (false);

                if (id.empty() || cellEditor.untouched() || ! send)
                    return;

                const auto typed = cellEditor.getText().trim();
                const auto row = editingRollback ? "dohRollback" : "name";

                for (const auto& entry : rows)
                    if (entry.id == id && typed != juce::String (editingRollback ? entry.dohRollback : entry.name))
                        send (gesture::setNode ("/godot/port/" + id + "/" + row, typed.toStdString()));
            }

            void commitDevice()
            {
                const auto id = choosing;

                if (id.empty() || ! send)
                    return;

                const auto& devices = offered;
                const auto at = chooser.getSelectedId() - 2;

                std::string chosen;

                if (at >= 0 && at < static_cast<int> (devices.size()))
                    chosen = devices[static_cast<std::size_t> (at)];
                else if (at >= 0)
                    return;   // the "not on this machine" entry: nothing changed

                const auto row = std::string (choosingOutput ? "outputDevice" : "inputDevice");

                for (const auto& entry : rows)
                {
                    if (entry.id != id)
                        continue;

                    if (chosen != (choosingOutput ? entry.outputDevice : entry.inputDevice))
                        continue;

                    if (chosen.empty() || ! entry.isAnotherUnit (chosen))
                        return;

                    //  The same name, meant for the unit that is here: said anew, or nothing would have changed.
                    send (gesture::setNode ("/godot/port/" + id + "/" + row, {}));
                }

                send (gesture::setNode ("/godot/port/" + id + "/" + row, chosen));

                /*  AND THE REMEMBERED IDENTIFIER GOES WITH IT. It describes the
                    device that was there before; left behind, it would be tried
                    first at the next start and would either find the old cable
                    or fail and fall through to a name that no longer matches
                    it. The engine writes a fresh one as soon as it binds. */
                send (gesture::setNode ("/godot/port/" + id + "/"
                                          + (choosingOutput ? "outputDeviceId" : "inputDeviceId"),
                                        {}));
            }

            /*  A name nothing else is using, so ADD always makes a port rather
                than two called the same thing. */
            std::string freeName() const
            {
                for (auto at = 1; at < 1000; ++at)
                {
                    const auto candidate = "Port " + std::to_string (at);
                    auto taken = false;

                    for (const auto& entry : rows)
                        if (entry.name == candidate)
                            taken = true;

                    if (! taken)
                        return candidate;
                }

                return "Port";
            }

            const model::Theme& theme;
            std::function<void (Event)> send;

            juce::ListBox list;
            juce::TextButton addPort { "ADD" };
            juce::Label summary;
            juce::Rectangle<int> heading;

            //  Windows' MIDI service, when it is stuck (showService).
            juce::Label serviceNote;
            juce::TextButton restartService { "Restart Windows' MIDI service" };
            model::MidiService service;

            typedBox::CellLabel cellEditor;
            CellChooser chooser;
            std::string editing, choosing;
            bool choosingOutput = true;
            bool editingRollback = false;

            std::vector<model::PortRow> rows;
            std::vector<std::string> inputs, outputs;
            bool locked = false;

            //  The devices the open menu offers, as they were when it opened.
            std::vector<std::string> offered;

            //  How many times the engine has looked for devices (`port/scans`), and a menu waiting for the next look.
            int scans = 0;

            struct Waiting
            {
                std::string port;
                int width = 0;
                bool output = true;
                int scans = 0;
                juce::uint32 at = 0;
            };

            std::optional<Waiting> waiting;
        };

        //==============================================================================
        /*  THE SERIAL TAB (namespace draft §51, ACR; PC.10): an Arduino on USB
            and its kind - each port the show declares, where it is on this
            machine, its speed, rx and tx, how it is tonight in words and the
            last line it said. A port's lines reach a process cue's patch at
            [r /godot/serial/<id>/in]. One editor and one menu, moved to the
            cell clicked, as the MIDI tab's are. */
        class SerialPage final : public juce::Component,
                                 private juce::ListBoxModel
        {
        public:
            SerialPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                list.setModel (this);
                list.setRowHeight (34);
                list.setOutlineThickness (0);
                list.setColour (juce::ListBox::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                addAndMakeVisible (list);

                addAndMakeVisible (addPort);
                addPort.setTooltip ("Declare a serial port - an Arduino on USB, or any device that sends lines."
                                    " Name it for what it is, then choose where it is on this machine.");
                addPort.onClick = [this]
                {
                    if (send)
                        send (gesture::createSerial (freeName()));
                };

                addChildComponent (cellEditor);
                cellEditor.setEditable (false, true, false);
                cellEditor.setColour (juce::Label::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                cellEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                cellEditor.onEditorHide = [this] { commitName(); };

                //  A save writes it and leaves it over the same name (second reading 2026-12-28).
                cellEditor.stay = [this]
                {
                    return [this, id = editing] { editing = id; };
                };

                addChildComponent (chooser);
                chooser.onChange = [this] { commitChoice(); };

                addAndMakeVisible (summary);
                summary.setJustificationType (juce::Justification::centredLeft);
            }

            void show (std::vector<model::SerialRow> ports, std::vector<model::SystemSerialPort> machine, bool editable,
                       int scansNow = 0)
            {
                const auto sameRows = ports == rows;
                const auto sameLock = locked == ! editable;

                rows = std::move (ports);
                found = std::move (machine);
                locked = ! editable;
                scans = scansNow;

                addPort.setVisible (editable);

                //  A WHERE MENU WAITING FOR THE PORTS TO BE LOOKED FOR AGAIN (§64), as the MIDI tab's waits.
                if (waiting.has_value())
                {
                    const auto asked = *waiting;
                    const auto looked = scans != asked.scans;
                    const auto late = juce::Time::getMillisecondCounter() - asked.at > 500u;

                    if (looked || late || locked || ! isShowing())
                    {
                        waiting.reset();

                        for (std::size_t at = 0; at < rows.size(); ++at)
                            if (rows[at].id == asked.port && ! locked && isShowing())
                                openChooser (static_cast<int> (at), asked.width, true);
                    }
                }

                summary.setText (found.empty()
                                   ? juce::String ("This machine has no serial ports now. Plug the Arduino in;"
                                                   " the list is looked at again every five seconds.")
                                   : juce::String (static_cast<int> (found.size())) + " serial port"
                                       + (found.size() == 1 ? "" : "s") + " on this machine. A patch hears a"
                                         " port's lines at [r /godot/serial/<id>/in] and sends one with"
                                         " [s /godot/serial/<id>/out]. Opening a port resets an Arduino.",
                                 juce::dontSendNotification);

                if (! sameRows)
                    list.updateContent();

                if (! sameRows || ! sameLock)
                    list.repaint();
            }

            /*  For the UI suite: the rows as last shown. */
            const std::vector<model::SerialRow>& shownRows() const noexcept { return rows; }
            juce::TextButton& addButton() noexcept { return addPort; }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);

                auto bar = area.removeFromTop (30);
                addPort.setBounds (bar.removeFromLeft (128).reduced (3, 0));

                summary.setBounds (area.removeFromBottom (32));

                area.removeFromTop (6);
                heading = area.removeFromTop (20);
                area.removeFromTop (2);
                list.setBounds (area);
            }

            void paint (juce::Graphics& g) override
            {
                g.setFont (Look::font (theme, 11.0f));
                g.setColour (Look::colour (theme, "ink-off"));

                const auto cells = cellsFor (heading.withWidth (rowWidth()));
                const char* names[] { "Port", "Where", "Speed", "Reads", "Rx", "Tx", "Last line", "State" };

                for (auto at = 0; at < 8; ++at)
                    g.drawText (names[at], cells[static_cast<std::size_t> (at)], juce::Justification::centredLeft);
            }

        private:
            int rowWidth() const
            {
                if (const auto* viewport = list.getViewport())
                    if (const auto* viewed = viewport->getViewedComponent())
                        if (viewed->getWidth() > 0)
                            return viewed->getWidth();

                return list.getWidth();
            }

            /*  AND WHAT IT READS (PC.11): lines for a patch, or OSC for a device
                on it - a click turns one into the other. */
            static std::array<juce::Rectangle<int>, 9> cellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);

                const auto cross = area.removeFromRight (24);
                const auto state = area.removeFromRight (240);
                const auto heard = area.removeFromRight (180);
                const auto tx = area.removeFromRight (42);
                const auto rx = area.removeFromRight (42);
                const auto reads = area.removeFromRight (60);
                const auto speed = area.removeFromRight (90);
                const auto where = area.removeFromRight (240);

                return { area, where, speed, reads, rx, tx, heard, state, cross };
            }

            enum class Cell { name, where, speed, reads, rx, tx, heard, state, cross };

            static Cell cellAt (int x, int width)
            {
                const auto cells = cellsFor (juce::Rectangle<int> (0, 0, width, 34));
                const Cell order[] { Cell::name, Cell::where, Cell::speed, Cell::reads, Cell::rx, Cell::tx,
                                     Cell::heard, Cell::state, Cell::cross };

                for (auto at = 0; at < 9; ++at)
                    if (x >= cells[static_cast<std::size_t> (at)].getX() && x < cells[static_cast<std::size_t> (at)].getRight())
                        return order[at];

                return Cell::state;
            }

            int getNumRows() override { return static_cast<int> (rows.size()); }

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];

                g.setColour (Look::colour (theme, row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                const auto cells = cellsFor (juce::Rectangle<int> (0, 0, width, height));
                const auto dash = juce::String::fromUTF8 ("\xe2\x80\x93");

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, "ink"));
                g.drawText (juce::String (entry.name), cells[0], juce::Justification::centredLeft, true);

                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, entry.path.empty() ? "ink-off" : "ink-dim"));
                g.drawText (entry.path.empty() ? dash : juce::String (entry.path), cells[1], juce::Justification::centredLeft, true);

                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String (entry.baud), cells[2], juce::Justification::centredLeft, true);
                g.drawText (entry.framing == "slip" ? "OSC" : "lines", cells[3], juce::Justification::centredLeft, true);

                for (auto at = 0; at < 2; ++at)
                {
                    const auto on = at == 0 ? entry.rx : entry.tx;
                    g.setColour (Look::colour (theme, on ? "ink" : "ink-off"));
                    g.drawText (on ? "ON" : "OFF", cells[static_cast<std::size_t> (4 + at)], juce::Justification::centredLeft);
                }

                g.setFont (juce::Font (juce::FontOptions (juce::Font::getDefaultMonospacedFontName(), 12.0f, juce::Font::plain)));
                g.setColour (Look::colour (theme, entry.lastLine.empty() ? "ink-off" : "ink-dim"));
                g.drawText (entry.lastLine.empty() ? dash : juce::String::fromUTF8 (entry.lastLine.c_str()), cells[6],
                            juce::Justification::centredLeft, true);

                /*  THE STATE IN WORDS, the reason with it - never a colour on its own (4.8). */
                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, entry.state == "retrying" ? "failed" : "ink-dim"));
                g.drawText (juce::String (entry.stateWords()), cells[7], juce::Justification::centredLeft, true);

                if (! locked)
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[8], juce::Justification::centred);
                }
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& event) override
            {
                /*  A RIGHT-CLICK (namespace draft §65, AMJ): Copy for a patch,
                    the box that hears this port and the one that sends it a
                    line, with the id this tab does not show. Locked or not:
                    it copies, it changes nothing. */
                if (event.mods.isPopupMenu() && row >= 0 && static_cast<std::size_t> (row) < rows.size())
                {
                    const auto& port = rows[static_cast<std::size_t> (row)];
                    const auto hear = juce::String::fromUTF8 (model::wordsToHearSerial (port.id).c_str());
                    const auto tell = juce::String::fromUTF8 (model::wordsToSendSerial (port.id).c_str());
                    juce::PopupMenu menu;
                    menu.addItem ("Copy for a patch: hear its lines", [hear] { juce::SystemClipboard::copyTextToClipboard (hear); });
                    menu.addItem ("Copy for a patch: send it a line", [tell] { juce::SystemClipboard::copyTextToClipboard (tell); });

                    //  And a script's lines for the same (namespace draft §66, AMV).
                    const auto heard = juce::String::fromUTF8 (process::scriptLinesToHearSerial ("javascript", port.id).c_str());
                    const auto told = juce::String::fromUTF8 (process::scriptLineToSendSerial ("javascript", port.id).c_str());
                    menu.addItem ("Copy for a script: hear its lines", [heard] { juce::SystemClipboard::copyTextToClipboard (heard); });
                    menu.addItem ("Copy for a script: send it a line", [told] { juce::SystemClipboard::copyTextToClipboard (told); });

                    //  And Lua's words for the same.
                    const auto luaHeard = juce::String::fromUTF8 (wfg::process::scriptLinesToHearSerial ("lua", port.id).c_str());
                    const auto luaTold = juce::String::fromUTF8 (wfg::process::scriptLineToSendSerial ("lua", port.id).c_str());
                    menu.addItem ("Copy for a Lua script: hear its lines", [luaHeard] { juce::SystemClipboard::copyTextToClipboard (luaHeard); });
                    menu.addItem ("Copy for a Lua script: send it a line", [luaTold] { juce::SystemClipboard::copyTextToClipboard (luaTold); });
                    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
                    return;
                }

                if (locked || row < 0 || static_cast<std::size_t> (row) >= rows.size() || ! send)
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];
                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth() : list.getWidth();
                const auto base = "/godot/serial/" + entry.id + "/";

                switch (cellAt (event.x, width))
                {
                    case Cell::cross: send (gesture::deleteObject (entry.id)); return;
                    case Cell::rx:    send (gesture::setNode (base + "rx", entry.rx ? "false" : "true")); return;
                    case Cell::tx:    send (gesture::setNode (base + "tx", entry.tx ? "false" : "true")); return;
                    case Cell::name:  renameAt (row, width); return;
                    case Cell::where: chooseAt (row, width, true); return;
                    case Cell::speed: chooseAt (row, width, false); return;
                    case Cell::reads: send (gesture::setNode (base + "framing", entry.framing == "slip" ? "lines" : "slip")); return;
                    case Cell::heard:
                    case Cell::state: return;
                }
            }

            void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override {}

            void renameAt (int row, int width)
            {
                const auto& entry = rows[static_cast<std::size_t> (row)];

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                editing = entry.id;
                cellEditor.setBounds (cellsFor (place.withWidth (width).withX (list.getX()))[0]);
                cellEditor.setText (juce::String (entry.name), juce::dontSendNotification);
                cellEditor.setVisible (true);
                cellEditor.showEditor();
            }

            /*  WHERE IS LOOKED FOR AGAIN FIRST (author, 2026-10-15; §64):
                `serial.rescan`, and the menu once the engine has looked - an
                Arduino plugged in a moment ago is in it. A speed needs no look. */
            void chooseAt (int row, int width, bool where)
            {
                if (! where || ! send)
                {
                    openChooser (row, width, where);
                    return;
                }

                send (gesture::serialRescan());
                waiting = Waiting { rows[static_cast<std::size_t> (row)].id, width, scans,
                                    juce::Time::getMillisecondCounter() };
            }

            /*  WHERE: "(none)", this machine's ports, and a path the show names
                that this machine lacks, marked rather than dropped (the MIDI
                tab's rule). SPEED: the speeds a port opens at. */
            void openChooser (int row, int width, bool where)
            {
                const auto& entry = rows[static_cast<std::size_t> (row)];

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                choosing = entry.id;
                choosingWhere = where;
                choices.clear();
                chooser.clear (juce::dontSendNotification);

                auto selected = 0;

                if (where)
                {
                    choices.push_back ({});
                    chooser.addItem ("(none)", 1);

                    for (const auto& port : found)
                    {
                        choices.push_back (port.path);
                        chooser.addItem (juce::String (port.path) + (port.about.empty() ? juce::String()
                                                                                         : "  (" + juce::String (port.about) + ")"),
                                         static_cast<int> (choices.size()));
                        if (port.path == entry.path)
                            selected = static_cast<int> (choices.size());
                    }

                    if (selected == 0 && entry.path.empty())
                        selected = 1;

                    if (selected == 0)
                    {
                        choices.push_back (entry.path);
                        chooser.addItem (juce::String (entry.path) + "  (not on this machine)", static_cast<int> (choices.size()));
                        selected = static_cast<int> (choices.size());
                    }
                }
                else
                {
                    for (const auto speed : model::serialSpeeds())
                    {
                        choices.push_back (std::to_string (speed));
                        chooser.addItem (juce::String (speed), static_cast<int> (choices.size()));
                        if (speed == entry.baud)
                            selected = static_cast<int> (choices.size());
                    }
                }

                chooser.setSelectedId (selected, juce::dontSendNotification);
                chooser.setBounds (cellsFor (place.withWidth (width).withX (list.getX()))[where ? 1u : 2u]);
                chooser.setVisible (true);
                chooser.showPopup();
            }

            void commitName()
            {
                const auto id = editing;

                editing.clear();
                cellEditor.setVisible (false);

                if (id.empty() || cellEditor.untouched() || ! send)
                    return;

                const auto typed = cellEditor.getText().trim();

                for (const auto& entry : rows)
                    if (entry.id == id && typed != juce::String (entry.name))
                        send (gesture::setNode ("/godot/serial/" + id + "/name", typed.toStdString()));
            }

            void commitChoice()
            {
                const auto id = choosing;
                const auto at = chooser.getSelectedId() - 1;

                if (id.empty() || ! send || at < 0 || at >= static_cast<int> (choices.size()))
                    return;

                const auto& chosen = choices[static_cast<std::size_t> (at)];

                for (const auto& entry : rows)
                    if (entry.id == id && chosen != (choosingWhere ? entry.path : std::to_string (entry.baud)))
                        send (gesture::setNode ("/godot/serial/" + id + (choosingWhere ? "/path" : "/baud"), chosen));
            }

            std::string freeName() const
            {
                for (auto at = 1; at < 1000; ++at)
                {
                    const auto candidate = "Serial " + std::to_string (at);
                    auto taken = false;

                    for (const auto& entry : rows)
                        if (entry.name == candidate)
                            taken = true;

                    if (! taken)
                        return candidate;
                }

                return "Serial";
            }

            const model::Theme& theme;
            std::function<void (Event)> send;

            juce::ListBox list;
            juce::TextButton addPort { "ADD" };
            juce::Label summary;
            juce::Rectangle<int> heading;

            typedBox::CellLabel cellEditor;
            CellChooser chooser;
            std::string editing, choosing;
            bool choosingWhere = true;
            std::vector<std::string> choices;

            std::vector<model::SerialRow> rows;
            std::vector<model::SystemSerialPort> found;
            bool locked = false;

            //  How many times the engine has looked for ports (`engine/serialScans`), and a where menu waiting for the next look.
            int scans = 0;

            struct Waiting
            {
                std::string port;
                int width = 0;
                int scans = 0;
                juce::uint32 at = 0;
            };

            std::optional<Waiting> waiting;
        };

        //==============================================================================
        /*  THE BINDINGS TAB (namespace draft §74, BD.11): every control in the
            room wired to a number - what moves it, what it moves, how, when it
            is live - and Learn. A click on "Moved by" listens for the next
            control that moves (ARD) and a click again stops; a click on "How"
            is a menu of absolute, relative, rate, button - and a button's "Moves"
            is a menu of the show's transport (§162); the switches are `node.set`s;
            the cross deletes. What a binding moves is typed here as an address,
            or made from the number itself: a right-click on it in the inspector.
            One editor, moved to the cell clicked, as the Serial tab's is. */
        class BindingsPage final : public juce::Component,
                                   private juce::ListBoxModel
        {
        public:
            /*  A row as drawn: the binding and its words, worked out by the
                window from the snapshot it has. */
            struct Shown
            {
                model::BindingRow row;
                std::string movedBy, moves, live;
                std::string wrong {};               ///< why it moves nothing, or empty (audit 2026-12-26, B116)

                bool operator== (const Shown&) const = default;
            };

            BindingsPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                list.setModel (this);
                list.setRowHeight (34);
                list.setOutlineThickness (0);
                list.setColour (juce::ListBox::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                addAndMakeVisible (list);

                addAndMakeVisible (addBinding);
                addBinding.setTooltip ("Add a binding: then click its Moved by and move the control that should move it,"
                                       " and type what it moves - or right-click a number in the inspector to bind it there.");
                addBinding.onClick = [this]
                {
                    if (send)
                        send (gesture::createBinding ({}, {}));
                };

                addChildComponent (cellEditor);
                cellEditor.setEditable (false, true, false);
                cellEditor.setColour (juce::Label::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                cellEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                cellEditor.onEditorHide = [this] { commitText(); };

                //  A save writes it and leaves it over the same cell (second reading 2026-12-28).
                cellEditor.stay = [this]
                {
                    return [this, id = editing] { editing = id; };
                };

                setUpScaling (themeToUse);

                addAndMakeVisible (summary);
                summary.setJustificationType (juce::Justification::centredLeft);
                summary.setText ("A control in the room wired to a number in the show: a MIDI controller, note or pitch bend on"
                                 " a port, or an OSC address sent to this machine. Click Moved by, then move the control."
                                 " A right-click on a number in the inspector binds one to it. Set How to Button and a press"
                                 " runs GO, Esc, Doh! or another of the show's own buttons: click Moves to choose.",
                                 juce::dontSendNotification);
            }

            void show (std::vector<Shown> bindings, std::string learningNow, bool editable,
                       std::vector<model::GoFromChoice> cuesToGoFrom = {})
            {
                const auto same = bindings == rows && learningNow == learning && locked == ! editable;

                rows = std::move (bindings);
                learning = std::move (learningNow);
                locked = ! editable;
                goFrom = std::move (cuesToGoFrom);

                addBinding.setVisible (editable);

                if (! same)
                {
                    list.updateContent();
                    list.repaint();
                }

                refreshScaling();
            }

            //  For the UI suite: the binding whose row is open, or empty.
            const std::string& openBinding() const noexcept { return open; }

            //  For the UI suite: the rows as last shown.
            const std::vector<Shown>& shownRows() const noexcept { return rows; }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);

                auto bar = area.removeFromTop (30);
                addBinding.setBounds (bar.removeFromLeft (128).reduced (3, 0));

                summary.setBounds (area.removeFromBottom (32));

                /*  THE OPEN ROW (§162), under the table: its name, its curve and
                    invert on the first line, its numbers on the second. */
                if (! open.empty())
                {
                    auto panel = area.removeFromBottom (70);
                    area.removeFromBottom (4);

                    auto first = panel.removeFromTop (32).reduced (0, 3);
                    scalingTitle.setBounds (first.removeFromLeft (220));
                    first.removeFromLeft (6);
                    curveBox.setBounds (first.removeFromLeft (260));
                    first.removeFromLeft (10);
                    invertButton.setBounds (first.removeFromLeft (90));

                    auto second = panel.removeFromTop (34).reduced (0, 3);

                    for (auto& field : fields)
                    {
                        if (! field.box.isVisible())
                            continue;

                        field.label.setBounds (second.removeFromLeft (field.row == std::string ("name") ? 44 : 78));
                        field.box.setBounds (second.removeFromLeft (field.row == std::string ("name") ? 160 : 64));
                        second.removeFromLeft (10);
                    }
                }

                area.removeFromTop (6);
                heading = area.removeFromTop (20);
                area.removeFromTop (2);
                list.setBounds (area);
            }

            void paint (juce::Graphics& g) override
            {
                g.setFont (Look::font (theme, 11.0f));
                g.setColour (Look::colour (theme, "ink-off"));

                const auto cells = cellsFor (heading.withWidth (rowWidth()));
                const char* names[] { "Binding", "Moved by", "Moves", "How", "Live", "On", "Pick up", "Feedback" };

                for (auto at = 0; at < 8; ++at)
                    g.drawText (names[at], cells[static_cast<std::size_t> (at)], juce::Justification::centredLeft);
            }

        private:
            int rowWidth() const
            {
                if (const auto* viewport = list.getViewport())
                    if (const auto* viewed = viewport->getViewedComponent())
                        if (viewed->getWidth() > 0)
                            return viewed->getWidth();

                return list.getWidth();
            }

            static std::array<juce::Rectangle<int>, 9> cellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);

                const auto cross = area.removeFromRight (24);
                const auto feedback = area.removeFromRight (76);
                const auto pickup = area.removeFromRight (64);
                const auto on = area.removeFromRight (42);
                const auto live = area.removeFromRight (200);
                const auto how = area.removeFromRight (84);
                const auto name = area.removeFromLeft (160);
                const auto movedBy = area.removeFromLeft (260);

                return { name, movedBy, area, how, live, on, pickup, feedback, cross };
            }

            enum class Cell { name, movedBy, moves, how, live, on, pickup, feedback, cross };

            static Cell cellAt (int x, int width)
            {
                const auto cells = cellsFor (juce::Rectangle<int> (0, 0, width, 34));
                const Cell order[] { Cell::name, Cell::movedBy, Cell::moves, Cell::how, Cell::live, Cell::on,
                                     Cell::pickup, Cell::feedback, Cell::cross };

                for (auto at = 0; at < 9; ++at)
                    if (x >= cells[static_cast<std::size_t> (at)].getX() && x < cells[static_cast<std::size_t> (at)].getRight())
                        return order[at];

                return Cell::live;
            }

            int getNumRows() override { return static_cast<int> (rows.size()); }

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];
                const auto& binding = entry.row;

                g.setColour (Look::colour (theme, row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                const auto cells = cellsFor (juce::Rectangle<int> (0, 0, width, height));
                const auto dash = juce::String::fromUTF8 ("\xe2\x80\x93");
                const auto off = ! binding.enabled;

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, binding.name.empty() || off ? "ink-off" : "ink"));
                g.drawText (binding.name.empty() ? dash : juce::String::fromUTF8 (binding.name.c_str()), cells[0],
                            juce::Justification::centredLeft, true);

                /*  LISTENING, IN WORDS (§4.8): the cell says so while Learn
                    waits for this binding, and a click again stops it. */
                g.setFont (Look::font (theme, 12.0f));
                const auto listening = ! learning.empty() && learning == binding.id;
                g.setColour (Look::colour (theme, listening ? "ink" : (off ? "ink-off" : "ink-dim")));
                g.drawText (listening ? juce::String ("listening - move a control")
                                      : juce::String::fromUTF8 (entry.movedBy.c_str()),
                            cells[1], juce::Justification::centredLeft, true);

                g.setColour (Look::colour (theme, off ? "ink-off" : "ink-dim"));
                g.drawText (juce::String::fromUTF8 (entry.moves.c_str()), cells[2], juce::Justification::centredLeft, true);
                g.drawText (juce::String (model::howWords (binding.control)), cells[3], juce::Justification::centredLeft, true);

                //  IN WORDS WHERE IT WOULD SAY WHEN IT IS LIVE, the whole sentence as the row's tooltip.
                if (! entry.wrong.empty())
                    g.setColour (Look::colour (theme, "failed"));

                g.drawText (entry.wrong.empty() ? juce::String::fromUTF8 (entry.live.c_str()) : juce::String ("nothing there to move"),
                            cells[4], juce::Justification::centredLeft, true);

                const bool switches[] { binding.enabled, binding.pickup, binding.feedback };
                const auto button = binding.control == "command";

                for (auto at = 0; at < 3; ++at)
                {
                    //  A button picks nothing up and is sent nothing back (§162).
                    if (button && at > 0)
                    {
                        g.setColour (Look::colour (theme, "ink-off"));
                        g.drawText (dash, cells[static_cast<std::size_t> (5 + at)], juce::Justification::centredLeft);
                        continue;
                    }

                    g.setColour (Look::colour (theme, switches[at] ? "ink" : "ink-off"));
                    g.drawText (switches[at] ? "ON" : "OFF", cells[static_cast<std::size_t> (5 + at)],
                                juce::Justification::centredLeft);
                }

                if (! locked)
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[8], juce::Justification::centred);
                }
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& event) override
            {
                if (locked || row < 0 || static_cast<std::size_t> (row) >= rows.size() || ! send)
                    return;

                const auto& binding = rows[static_cast<std::size_t> (row)].row;
                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth() : list.getWidth();
                const auto base = "/godot/binding/" + binding.id + "/";
                const auto flip = [] (bool on) { return std::string (on ? "false" : "true"); };

                switch (cellAt (event.x, width))
                {
                    case Cell::cross:    send (gesture::deleteObject (binding.id)); return;
                    case Cell::movedBy:  send (gesture::learnBinding (learning == binding.id ? std::string {} : binding.id)); return;
                    case Cell::how:      chooseHow (binding); return;
                    case Cell::on:       send (gesture::setNode (base + "enabled", flip (binding.enabled))); return;
                    case Cell::pickup:
                        if (binding.control != "command")
                            send (gesture::setNode (base + "pickup", flip (binding.pickup)));
                        return;

                    case Cell::feedback:
                        if (binding.control != "command")
                            send (gesture::setNode (base + "feedback", flip (binding.feedback)));
                        return;
                    //  The name opens the row below (§162): its name, curve and numbers.
                    case Cell::name:
                        open = open == binding.id ? std::string {} : binding.id;
                        refreshScaling();
                        resized();
                        return;

                    case Cell::live:     return;

                    case Cell::moves:
                        if (binding.control == "command")
                            chooseCommand (binding);
                        else
                            editAt (row, width, Cell::moves);
                        return;
                }
            }

            /*  HOW THE CONTROL MOVES, from a menu that says what each is for
                (§162; the author, 2026-12-03: "so the user can see the choice
                right away rather than have to cycle through them"). */
            void chooseHow (const model::BindingRow& binding)
            {
                const auto address = "/godot/binding/" + binding.id + "/control";
                const auto& choices = model::controlChoices();
                juce::PopupMenu menu;

                for (std::size_t at = 0; at < choices.size(); ++at)
                    menu.addItem (static_cast<int> (at) + 1,
                                  juce::String (choices[at].label) + juce::String::fromUTF8 (" \xe2\x80\x93 ") + choices[at].suits,
                                  true, binding.control == choices[at].word);

                menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                    [this, address, current = binding.control,
                                     alive = juce::Component::SafePointer<BindingsPage> (this)] (int chosen)
                                    {
                                        const auto& all = model::controlChoices();

                                        if (alive == nullptr || chosen < 1 || static_cast<std::size_t> (chosen) > all.size())
                                            return;

                                        const std::string word = all[static_cast<std::size_t> (chosen - 1)].word;

                                        if (word != current && send)
                                            send (gesture::setNode (address, word));
                                    });
            }

            /*  WHAT A BUTTON RUNS (§162): the show's transport, and a GO from a
                cue picked list by list. One write each pick - a GO from a cue
                writes its command and its cue as one step. */
            void chooseCommand (const model::BindingRow& binding)
            {
                const auto base = "/godot/binding/" + binding.id + "/";
                juce::PopupMenu menu;
                auto item = 1;
                std::vector<std::function<void()>> picks;

                const auto add = [&] (juce::PopupMenu& into, const juce::String& text, bool ticked, std::function<void()> pick)
                {
                    into.addItem (item++, text, true, ticked);
                    picks.push_back (std::move (pick));
                };

                for (const auto& choice : model::commandChoices())
                {
                    const std::string word = choice.word;

                    if (word == "goFrom")
                    {
                        //  A list's cues together; one list is its cues, several a submenu each.
                        std::vector<std::pair<std::string, juce::PopupMenu>> byList;

                        for (const auto& cue : goFrom)
                        {
                            if (byList.empty() || byList.back().first != cue.list)
                                byList.emplace_back (cue.list, juce::PopupMenu {});

                            add (byList.back().second, juce::String::fromUTF8 (cue.words.c_str()),
                                 binding.command == "goFrom" && binding.fromCue == cue.cue,
                                 [this, base, id = cue.cue]
                                 {
                                     send (gesture::setNodes ({ { base + "command", "goFrom" }, { base + "fromCue", id } }));
                                 });
                        }

                        juce::PopupMenu cues;

                        if (byList.size() == 1)
                            cues = byList.front().second;
                        else
                            for (auto& [name, sub] : byList)
                                cues.addSubMenu (juce::String::fromUTF8 (name.c_str()), sub);

                        menu.addSubMenu (choice.label, cues, ! goFrom.empty(), juce::Image(), binding.command == "goFrom");
                        continue;
                    }

                    add (menu, choice.label, binding.command == word,
                         [this, base, word] { send (gesture::setNode (base + "command", word)); });
                }

                menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                    [picks = std::move (picks), alive = juce::Component::SafePointer<BindingsPage> (this)] (int chosen)
                                    {
                                        if (alive == nullptr || chosen < 1 || static_cast<std::size_t> (chosen) > picks.size())
                                            return;

                                        picks[static_cast<std::size_t> (chosen - 1)]();
                                    });
            }

            void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override {}

            //  The name, or what it moves as an address: typed in place.
            void editAt (int row, int width, Cell cell)
            {
                const auto& binding = rows[static_cast<std::size_t> (row)].row;

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                editing = binding.id;
                editingRow = cell == Cell::name ? "name" : "target";
                cellEditor.setBounds (cellsFor (place.withWidth (width).withX (list.getX()))[cell == Cell::name ? 0u : 2u]);
                cellEditor.setText (juce::String::fromUTF8 ((cell == Cell::name ? binding.name : binding.target).c_str()),
                                    juce::dontSendNotification);
                cellEditor.setVisible (true);
                cellEditor.showEditor();
            }

            void commitText()
            {
                const auto id = std::exchange (editing, {});
                cellEditor.setVisible (false);

                if (id.empty() || cellEditor.untouched() || ! send)
                    return;

                const auto typed = cellEditor.getText().trim().toStdString();

                for (const auto& entry : rows)
                    if (entry.row.id == id && typed != (editingRow == "name" ? entry.row.name : entry.row.target))
                        send (gesture::setNode ("/godot/binding/" + id + "/" + editingRow, typed));
            }

            //------------------------------------------------------------------
            /*  THE OPEN ROW (§162; the author, 2026-12-03: "We can add the range
                and curve with the binding. Some will take 0.f-1.f, some 0-127
                some the actual value in a dB like a fader"). Each field writes
                its row when it is left or Return is pressed; Esc puts it back. */
            struct Field
            {
                const char* row;
                const char* words;
                juce::Label label {};
                juce::TextEditor box {};
            };

            const model::BindingRow* openRow() const
            {
                for (const auto& entry : rows)
                    if (entry.row.id == open)
                        return &entry.row;

                return nullptr;
            }

            static const std::string& valueOf (const model::BindingRow& binding, const std::string& row)
            {
                if (row == "name")      return binding.name;
                if (row == "inLow")     return binding.inLow;
                if (row == "inHigh")    return binding.inHigh;
                if (row == "outLow")    return binding.outLow;
                if (row == "outHigh")   return binding.outHigh;
                if (row == "speed")     return binding.speed;
                return binding.deadZone;
            }

            void setUpScaling (const model::Theme& themeToUse)
            {
                addChildComponent (scalingTitle);
                scalingTitle.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));

                addChildComponent (curveBox);
                for (std::size_t at = 0; at < model::curveChoices().size(); ++at)
                    curveBox.addItem (model::curveChoices()[at].label, static_cast<int> (at) + 1);
                curveBox.onChange = [this] { commitCurve(); };

                addChildComponent (invertButton);
                invertButton.onClick = [this]
                {
                    if (const auto* binding = openRow(); binding != nullptr && send && ! locked)
                        send (gesture::setNode ("/godot/binding/" + binding->id + "/invert",
                                                invertButton.getToggleState() ? "true" : "false"));
                };

                for (auto& field : fields)
                {
                    addChildComponent (field.label);
                    field.label.setText (field.words, juce::dontSendNotification);
                    field.label.setJustificationType (juce::Justification::centredRight);
                    field.label.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));

                    addChildComponent (field.box);
                    field.box.setColour (juce::TextEditor::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                    field.box.setColour (juce::TextEditor::textColourId, Look::colour (themeToUse, "ink"));
                    field.box.onReturnKey = [this, &field] { commitField (field); };
                    field.box.onFocusLost = [this, &field] { commitField (field); };
                    field.box.onEscapeKey = [this, &field]
                    {
                        if (const auto* binding = openRow())
                            field.box.setText (juce::String::fromUTF8 (valueOf (*binding, field.row).c_str()),
                                               juce::dontSendNotification);
                        unfocusAllComponents();
                    };
                }
            }

            //  What the open row shows, from the binding as last read; a field being typed in is left alone.
            void refreshScaling()
            {
                const auto* binding = openRow();

                if (binding == nullptr)
                    open.clear();

                const auto shown = binding != nullptr;
                const auto which = shown ? model::scaleFieldsFor (*binding) : model::ScaleFields {};

                scalingTitle.setVisible (shown);
                curveBox.setVisible (which.curve);
                invertButton.setVisible (which.invert);

                if (shown)
                {
                    scalingTitle.setText (juce::String::fromUTF8 (("Binding " + (binding->name.empty() ? binding->id : binding->name)).c_str()),
                                          juce::dontSendNotification);

                    for (std::size_t at = 0; at < model::curveChoices().size(); ++at)
                        if (binding->curve == model::curveChoices()[at].word)
                            curveBox.setSelectedId (static_cast<int> (at) + 1, juce::dontSendNotification);

                    invertButton.setToggleState (binding->invert, juce::dontSendNotification);
                }

                for (auto& field : fields)
                {
                    const std::string row = field.row;
                    const auto visible = shown && (row == "name"
                                                   || ((row == "inLow" || row == "inHigh") && which.in)
                                                   || ((row == "outLow" || row == "outHigh") && which.out)
                                                   || ((row == "speed" || row == "deadZone") && which.rate));

                    field.label.setVisible (visible);
                    field.box.setVisible (visible);
                    field.box.setReadOnly (locked);

                    if (visible && ! field.box.hasKeyboardFocus (true))
                        field.box.setText (juce::String::fromUTF8 (valueOf (*binding, row).c_str()), juce::dontSendNotification);
                }

                curveBox.setEnabled (! locked);
                invertButton.setEnabled (! locked);
                resized();
            }

            void commitField (Field& field)
            {
                const auto* binding = openRow();

                if (binding == nullptr || ! send || locked)
                    return;

                const std::string row = field.row;
                auto typed = field.box.getText().trim().toStdString();

                //  A number typed the French way is the same number (fr_FR).
                if (row != "name")
                    std::replace (typed.begin(), typed.end(), ',', '.');

                if (typed != valueOf (*binding, row))
                    send (gesture::setNode ("/godot/binding/" + binding->id + "/" + row, typed));
            }

            /*  A CURVE PICKED: the row, and ownRange with it, as one step. A fader
                in dB from the plain 0 to 1 starts at silence up to +10 dB, a
                console master's usual top. */
            void commitCurve()
            {
                const auto* binding = openRow();
                const auto at = curveBox.getSelectedId() - 1;

                if (binding == nullptr || ! send || locked || at < 0
                      || static_cast<std::size_t> (at) >= model::curveChoices().size())
                    return;

                const std::string word = model::curveChoices()[static_cast<std::size_t> (at)].word;

                if (word == binding->curve)
                    return;

                const auto base = "/godot/binding/" + binding->id + "/";
                std::vector<std::pair<std::string, std::string>> writes {
                    { base + "curve", word }, { base + "ownRange", word == "own" ? "true" : "false" } };

                const auto plain = [] (const std::string& text, double value)
                {
                    return text.empty() || std::abs (juce::String (text).getDoubleValue() - value) < 1.0e-9;
                };

                if (word == "faderDb" && plain (binding->outLow, 0.0) && plain (binding->outHigh, 1.0))
                {
                    writes.push_back ({ base + "outLow", "-120" });
                    writes.push_back ({ base + "outHigh", "10" });
                }

                send (gesture::setNodes (writes));
            }

            juce::Label scalingTitle;
            juce::ComboBox curveBox;
            juce::ToggleButton invertButton { "Invert" };
            std::array<Field, 7> fields { { { "name", "Name" }, { "inLow", "Travel from" }, { "inHigh", "to" },
                                            { "outLow", "Low" }, { "outHigh", "High" },
                                            { "speed", "Speed" }, { "deadZone", "Dead zone" } } };
            std::string open;

            const model::Theme& theme;
            std::function<void (Event)> send;

            juce::ListBox list;
            juce::TextButton addBinding { "ADD" };
            juce::Label summary;
            juce::Rectangle<int> heading;

            typedBox::CellLabel cellEditor;
            std::string editing, editingRow;

            std::vector<Shown> rows;
            std::string learning;
            bool locked = false;
            std::vector<model::GoFromChoice> goFrom;
        };

        /*  THE BOXES THIS SHOW TALKS TO.

            The author's shape for this is their own desk's (WFS-DIY's Network
            tab): a table of connections, each with a name, an address, a port
            and a pair of ON/OFF switches for whether it is heard and whether
            it is spoken to - and one button under it deciding whether messages
            from anybody else are obeyed at all. The words here are that tab's
            words on purpose, because it is the same person reading them.

            WHAT IS DIFFERENT, and why. There is no fixed ceiling of six rows:
            a device is a document object and `ADD` makes one. There is a
            PREFIX column, which WFS-DIY has no need of - a Go.dot cue carries
            the whole address it writes, so the prefix is the root of every cue
            aimed here, and it is what the inspector's target menu swaps. And
            there is no Protocol column yet: every device this window makes
            speaks plain OSC (the author, 2026-09-22: *"let's start with vanilla
            OSC"*), and a column offering one choice is a column that teaches
            nothing. Described devices - the ones with an OSCQuery namespace
            file - still appear here and read exactly like the rest; what they
            know about themselves is not edited from this tab.

            EVERY CELL IS A `node.set` AND NOTHING IS APPLIED. A device has no
            hardware to reopen, so there is no Apply button and no `applying`
            state: a retyped port reaches the socket on the next tick, through
            the after-tick's re-read of the declarations. That is the whole
            difference between this tab and the Interface tab beside it.
        */
        class NetworkPage final : public juce::Component,
                                  private juce::ListBoxModel
        {
        public:
            NetworkPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                list.setModel (this);
                list.setRowHeight (34);
                list.setOutlineThickness (0);
                list.setColour (juce::ListBox::backgroundColourId,
                                Look::colour (themeToUse, "panel-in"));
                addAndMakeVisible (list);

                addAndMakeVisible (addDevice);
                addDevice.setTooltip ("Declare a box this show sends to: a lighting desk, a"
                                      " processor, anything that listens for OSC.");
                addDevice.onClick = [this]
                {
                    if (send)
                        send (gesture::createDevice (freePrefix()));
                };

                /*  A DEVICE FROM A PRESET (namespace draft §57, AFO): the page's
                    chooser, opened over the button, lists what is installed by
                    vendor; choosing is the gesture, and nothing is sent until
                    then. The same shape as the Surfaces tab's profile chooser. */
                addAndMakeVisible (addPreset);
                addPreset.setTooltip ("Make a device from a preset: a console, a lighting desk or a"
                                      " spatial processor whose addresses Go.dot already knows.");
                addPreset.onClick = [this] { openPresetChooser(); };
                addChildComponent (presetChooser);
                presetChooser.onChange = [this] { commitPresetChoice(); };

                /*  YOUR PRESETS' FOLDER (namespace draft §76, ART): opened in
                    the system's own file browser, made first when nothing has
                    been saved there yet - it is a place a person puts files in,
                    so it is shown rather than described. A fact about this
                    machine, so it is there under the lock too. */
                addAndMakeVisible (showPresets);
                showPresets.setTooltip ("Open the folder of your own device presets. A file put there is offered"
                                        " under Yours when PRESET opens; one named like a shipped preset is used"
                                        " in its place.");
                showPresets.onClick = [this]
                {
                    if (bank.folder.empty())
                        return;

                    const juce::File folder (juce::String::fromUTF8 (bank.folder.c_str()));

                    if (folder.createDirectory())
                    {
                        plugin::inheritNothing();       // not Go.dot's ports with it (B50)
                        folder.startAsProcess();
                    }
                };

                addAndMakeVisible (presetsLabel);
                presetsLabel.setJustificationType (juce::Justification::centredLeft);

                /*  THE NETWORK ASKED (namespace draft §76, ARU, ARW): FOUND asks
                    it again and opens a menu of what answered, a device made
                    from one of them already marked; "At an address..." for a
                    server that does not announce itself. */
                addAndMakeVisible (foundButton);
                foundButton.setTooltip ("Devices on the network that describe themselves over OSCQuery: pick one and"
                                        " it becomes a device of this show, its addresses offered as menus.");
                foundButton.onClick = [this] { openFoundMenu(); };

                /*  HIDDEN UNTIL A CELL IS CLICKED, and a child of the page
                    rather than of the list, so scrolling cannot leave it drawn
                    over the wrong row: it is placed from the row's live
                    position each time it opens. One editor rather than one per
                    cell - only one cell can be being typed into. */
                addChildComponent (cellEditor);
                cellEditor.setEditable (false, true, false);
                cellEditor.setColour (juce::Label::backgroundColourId,
                                      Look::colour (themeToUse, "panel-in"));
                cellEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                cellEditor.onEditorHide = [this] { commitCell(); };

                //  A save writes it and leaves it over the same cell (second reading 2026-12-28).
                cellEditor.stay = [this]
                {
                    return [this, id = editing] { editing = id; };
                };

                addAndMakeVisible (filter);
                filter.setTooltip ("Filter incoming OSC: accept every sender, or only the devices"
                                   " above whose Rx is on. Refused messages are written to the log"
                                   " with the address that sent them.");
                filter.onClick = [this]
                {
                    if (send)
                        send (gesture::setNode ("/godot/network/strictSenders",
                                                strict ? "false" : "true"));
                };

                /*  GO.DOT'S OWN MQTT BROKER (namespace draft §67, AND, ANJ;
                    MQ.6): the switch says which setting is in force, in
                    words (4.8); the port beside it is typed in place; what
                    the broker is doing tonight is said after the filter's
                    sentence. */
                addAndMakeVisible (brokerButton);
                brokerButton.setTooltip ("Go.dot's own MQTT broker: a sensor or a controller with nothing but"
                                         " this machine's address on it publishes here. A device of the show"
                                         " on it is one whose broker is Go.dot's.");
                brokerButton.onClick = [this]
                {
                    if (send)
                        send (gesture::setNode ("/godot/network/broker", broker.on ? "false" : "true"));
                };

                addChildComponent (brokerPortBox);
                brokerPortBox.setEditable (false, true, false);
                brokerPortBox.setJustificationType (juce::Justification::centred);
                brokerPortBox.setColour (juce::Label::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                brokerPortBox.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                brokerPortBox.setTooltip ("The port Go.dot's broker listens on; 1883 is the one every client assumes.");
                brokerPortBox.onTextChange = [this]
                {
                    const auto typed = brokerPortBox.getText().trim().getIntValue();
                    if (send && typed > 0 && typed <= 65535 && typed != broker.port)
                        send (gesture::setNode ("/godot/network/brokerPort", std::to_string (typed)));
                    else
                        brokerPortBox.setText (juce::String (broker.port), juce::dontSendNotification);
                };

                addAndMakeVisible (summary);
                summary.setJustificationType (juce::Justification::centredLeft);

                addAndMakeVisible (remotesLabel);
                remotesLabel.setJustificationType (juce::Justification::centredLeft);
                remotesLabel.setTooltip ("The Android remotes connected to this machine now. Find makes one"
                                         " show itself, as WFS-DIY's remote is found from its desk.");
            }

            /*  YOUR FOLDER READ AGAIN AS THE TAB COMES UP (namespace draft §76,
                ARZ): a file put there since is in PRESET's menu by the time
                anybody opens it. Visible rather than showing, so that a tab
                put up in a window not yet on the screen asks too. */
            void visibilityChanged() override
            {
                if (isVisible() && send)
                    send (gesture::rescanPresets());
            }

            /*  WHAT THE NETWORK ANSWERED (§76): the list FOUND offers, how Go.dot
                is asking, and - beside the buttons, when it changes - why the
                last pick made no device. */
            void showDiscovery (model::Discovery now)
            {
                const auto problemChanged = now.problem != answered.problem;
                answered = std::move (now);

                foundButton.setTooltip (juce::String (answered.mode == "browsing"
                                                        ? "Devices on the network that describe themselves over OSCQuery."
                                                        : answered.mode == "unicast"
                                                            ? "Devices on the network that describe themselves over OSCQuery,"
                                                              " asked every five seconds: another program holds the port."
                                                            : "Go.dot is not asking the network; a device can still be"
                                                              " given by its address.")
                                        + (answered.found.empty() ? juce::String (" None found yet.")
                                                                 : " " + juce::String (static_cast<int> (answered.found.size()))
                                                                     + " found."));

                if (problemChanged && ! answered.problem.empty())
                {
                    presetsLabel.setColour (juce::Label::textColourId, Look::colour (theme, "failed"));
                    presetsLabel.setText ("Not made: " + juce::String (answered.problem), juce::dontSendNotification);
                }
            }

            /*  YOUR PRESETS' FOLDER AND WHAT THE LAST SAVE SAID (§76), beside
                the buttons: the sentence when one failed, in the colour of a
                failure and in words (4.8); the name and version when it
                worked; nothing before either. */
            void showPresetBank (model::PresetBank now)
            {
                if (now.folder == bank.folder && now.problem == bank.problem && now.saved == bank.saved)
                    return;

                bank = std::move (now);
                presetsLabel.setColour (juce::Label::textColourId,
                                        Look::colour (theme, bank.problem.empty() ? "ink-dim" : "failed"));
                presetsLabel.setText (! bank.problem.empty() ? "Not saved: " + juce::String (bank.problem)
                                      : ! bank.saved.empty() ? "Saved " + juce::String (bank.saved) + " to your presets."
                                      : juce::String(),
                                      juce::dontSendNotification);
                showPresets.setTooltip ("Open " + juce::String (bank.folder) + ", the folder of your own device"
                                        " presets. A file put there is offered under Yours when PRESET opens;"
                                        " one named like a shipped preset is used in its place.");
            }

            void show (std::vector<model::DeviceRow> devices, bool strictNow,
                       int refusedNow, bool editable, std::vector<model::PresetRow> presetsNow,
                       model::BrokerRow brokerNow = {})
            {
                presets = std::move (presetsNow);
                broker = brokerNow;
                /*  EVERY FIELD, NOT A LIST OF THEM (namespace draft §88): a
                    list left Bundles and Per tick out, and a click on either
                    changed the show without changing the box. */
                const auto sameRows = devices == rows;

                const auto sameLock = locked == ! editable;

                rows = std::move (devices);
                locked = ! editable;
                strict = strictNow;

                addDevice.setVisible (editable);
                addPreset.setVisible (editable);
                foundButton.setVisible (editable);

                /*  TWO SETTINGS, AND THE WORD SAYS WHICH ONE IS IN FORCE -
                    never a light that is on or off (4.8). WFS-DIY's own two
                    labels, because it is the same switch. */
                filter.setButtonText (strict ? "OSC Filter: Registered Only"
                                             : "OSC Filter: Accept All");
                filter.setEnabled (editable);

                brokerButton.setButtonText (broker.on ? "MQTT broker: On" : "MQTT broker: Off");
                brokerButton.setEnabled (editable);
                brokerPortBox.setVisible (broker.on);
                brokerPortBox.setEnabled (editable);
                if (! brokerPortBox.isBeingEdited())
                    brokerPortBox.setText (juce::String (broker.port), juce::dontSendNotification);

                const auto brokerWords = ! broker.on ? juce::String()
                                       : broker.state == "listening"
                                           ? "  Go.dot's MQTT broker listens on " + juce::String (broker.port) + ": "
                                               + juce::String (broker.clients) + (broker.clients == 1 ? " client." : " clients.")
                                       : broker.state == "problem"
                                           ? "  Go.dot's MQTT broker: " + juce::String (broker.problem)
                                           : juce::String ("  Go.dot's MQTT broker is starting.");

                summary.setText ((strict
                                   ? juce::String (refusedNow) + " message"
                                       + (refusedNow == 1 ? "" : "s") + " refused since the show"
                                         " opened. Only the devices above with Rx on are heard."
                                   : juce::String ("Every sender is heard. Switch to Registered"
                                                   " Only to take messages from the devices above"
                                                   " alone."))
                                   + brokerWords,
                                 juce::dontSendNotification);

                if (! sameRows)
                    list.updateContent();

                if (! sameRows || ! sameLock || refusedNow != refused)
                    list.repaint();

                refused = refusedNow;
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);

                auto bar = area.removeFromTop (30);
                addDevice.setBounds (bar.removeFromLeft (128).reduced (3, 0));
                addPreset.setBounds (bar.removeFromLeft (110).reduced (3, 0));
                foundButton.setBounds (bar.removeFromLeft (110).reduced (3, 0));
                showPresets.setBounds (bar.removeFromLeft (170).reduced (3, 0));
                bar.removeFromLeft (8);
                presetsLabel.setBounds (bar);

                auto foot = area.removeFromBottom (32);
                filter.setBounds (foot.removeFromLeft (220).reduced (3, 2));
                foot.removeFromLeft (10);
                brokerButton.setBounds (foot.removeFromLeft (150).reduced (3, 2));
                brokerPortBox.setBounds (foot.removeFromLeft (64).reduced (3, 4));
                foot.removeFromLeft (10);
                summary.setBounds (foot);

                //  The remotes' line, above the filter's (§68, ANT).
                auto remoteLine = area.removeFromBottom (30);
                remotesLabel.setBounds (remoteLine.removeFromLeft (remotes.empty() ? 260 : 80));

                for (auto* button : findButtons)
                    if (remoteLine.getWidth() > 40)
                        button->setBounds (remoteLine.removeFromLeft (180).reduced (3, 2));

                area.removeFromTop (6);
                heading = area.removeFromTop (20);
                area.removeFromTop (2);
                list.setBounds (area);
            }

            void paint (juce::Graphics& g) override
            {
                /*  THE COLUMN NAMES, painted rather than a header component:
                    the list has no header of its own and a row of labels would
                    have to be kept in step with the painter's arithmetic by
                    hand. One carve, used three times.

                    CARVED FROM THE ROW'S WIDTH AND NOT THE PAGE'S. A scrollbar
                    makes the two differ, and a heading carved from the wrong
                    one slides away from the column it names the moment a show
                    has more devices than the list can show at once - which is
                    the same arithmetic mistake the cue list made, one pane
                    over. */
                g.setFont (Look::font (theme, 11.0f));
                g.setColour (Look::colour (theme, "ink-off"));

                auto cells = cellsFor (heading.withWidth (rowWidth()));

                const char* names[] { "Name", "Prefix", "IPv4 Address", "Tx Port",
                                      "Rx", "Tx", "Bundles", "Doh!", "Rollback", "Sent", "Heard" };

                for (auto at = 0; at < 11; ++at)
                    g.drawText (names[at], cells[static_cast<std::size_t> (at)],
                                juce::Justification::centredLeft);
                g.drawText ("Kind", cells[12], juce::Justification::centredLeft);
                g.drawText ("Per tick", cells[14], juce::Justification::centredLeft);
            }

        private:
            /*  THE CHOOSER OVER THE BUTTON, filled from what serve published
                (namespace draft §57, AFN): a heading per vendor, a line per
                preset, one that cannot be used disabled with its problem. */
            void openPresetChooser()
            {
                /*  YOUR FOLDER READ AGAIN (§76, ARZ), as the MIDI menus look
                    for devices before they open: what this menu shows is what
                    was read as the tab came up, and the next opening has what
                    was put there since. */
                if (send)
                    send (gesture::rescanPresets());

                presetChooser.clear (juce::dontSendNotification);
                std::string vendor;

                //  WHAT THIS MENU OFFERS, kept with it: the folder's new reading comes while it is open (audit 2026-12-26, B157).
                presetsOffered = presets;

                for (std::size_t at = 0; at < presets.size(); ++at)
                {
                    const auto& preset = presets[at];
                    const auto item = static_cast<int> (at) + 1;

                    /*  YOURS FIRST, under one heading of their own (§76, ASC),
                        each named whole; then a heading per vendor. */
                    const auto group = preset.yours() ? std::string ("Yours") : preset.vendor;

                    if (group != vendor)
                    {
                        vendor = group;
                        presetChooser.addSectionHeading (juce::String (vendor));
                    }

                    presetChooser.addItem (juce::String (preset.yours() ? preset.label() : preset.model)
                                             + (preset.usable() ? juce::String() : "  (" + juce::String (preset.problem) + ")"),
                                           item);
                    presetChooser.setItemEnabled (item, preset.usable());
                }

                if (presets.empty())
                {
                    presetChooser.addItem ("(no preset installed beside Go.dot)", 1);
                    presetChooser.setItemEnabled (1, false);
                }

                presetChooser.setSelectedId (0, juce::dontSendNotification);
                presetChooser.setBounds (addPreset.getBounds().withWidth (320));
                presetChooser.setVisible (true);
                presetChooser.showPopup();
            }

            void commitPresetChoice()
            {
                const auto chosen = presetChooser.getSelectedId();
                presetChooser.setVisible (false);

                if (chosen <= 0 || ! send)
                    return;

                const auto at = static_cast<std::size_t> (chosen - 1);

                if (at < presetsOffered.size() && presetsOffered[at].usable())
                    send (gesture::createDeviceFromPreset (presetsOffered[at].slug));
            }

            /*  How wide a row actually is, which is the list's width less
                whatever the scrollbar is taking. Asked of the viewed component
                rather than the list, because that is the component a row is
                laid out in and the one a click's coordinates come from. */
            int rowWidth() const
            {
                if (const auto* viewport = list.getViewport())
                    if (const auto* viewed = viewport->getViewedComponent())
                        if (viewed->getWidth() > 0)
                            return viewed->getWidth();

                return list.getWidth();
            }

            /*  ONE CARVE, USED BY THE PAINTER AND BY THE HIT TEST, so a click
                cannot land somewhere the eye says is another column. The cue
                list learned this the hard way and says so in its own header.

                Order from the right: the cross, then the readouts, then
                Doh!'s setting (PRD §3.32), then the two switches, then the
                numbers; the name takes what is left, because it is the one
                that wants room. */
            static std::array<juce::Rectangle<int>, 15> cellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);

                const auto cross = area.removeFromRight (24);
                /*  THE KIND (namespace draft §57, AFO): the preset a device was
                    made from, OSC for one made by hand, described for one that
                    describes itself - the second kind D5 was waiting for. */
                const auto kind = area.removeFromRight (150);
                const auto problem = area.removeFromRight (150);

                /*  HEARD beside Sent (O.8): whether the device is talking at
                    all - the first thing to look at when a recording catches
                    nothing. */
                const auto heard = area.removeFromRight (54);
                const auto sent = area.removeFromRight (54);

                /*  DOH!'S ROLLBACK after its setting (2026-10-03, OV-OX): the
                    desk's general go-back command, typed in place. */
                const auto rollback = area.removeFromRight (150);
                const auto doh = area.removeFromRight (80);

                /*  PER TICK after Bundles (namespace draft §88, AUT): how many
                    datagrams the device is given a tick. Last in the array, so
                    no column before it moves its index. */
                const auto perTick = area.removeFromRight (62);

                /*  BUNDLES after the two switches (namespace draft 45, YQ): a
                    third ON or OFF, whether one tick's messages leave as one. */
                const auto bundles = area.removeFromRight (62);
                const auto tx = area.removeFromRight (42);
                const auto rx = area.removeFromRight (42);
                const auto port = area.removeFromRight (70);
                const auto host = area.removeFromRight (130);
                /*  WIDE ENOUGH FOR SEVERAL ROOTS. A desk reached directly can
                    answer at three - "/channel /console /digico" - and a column
                    that clipped the third would hide the fact that it is there
                    at all. Taken from the name, which has the rest of the row. */
                const auto prefix = area.removeFromRight (200);

                return { area, prefix, host, port, rx, tx, bundles, doh, rollback, sent, heard, problem, kind, cross,
                         perTick };
            }

            /*  What a click at this x is on, by the same arithmetic. Named
                rather than an index, because a column moving should break a
                compile and not a gesture. */
            enum class Cell { name, prefix, host, port, rx, tx, bundles, doh, rollback, none, problem, kind, cross,
                              topics,     // topics is no column: edited over the host cell, from its menu (MQ.6)
                              secondHost, // nor is its other machine's address (namespace draft §208)
                              perTick };

            static Cell cellAt (int x, int width)
            {
                const auto cells = cellsFor (juce::Rectangle<int> (0, 0, width, 34));
                const Cell order[] { Cell::name, Cell::prefix, Cell::host, Cell::port,
                                     Cell::rx, Cell::tx, Cell::bundles, Cell::doh, Cell::rollback, Cell::none,
                                     Cell::none, Cell::problem, Cell::kind, Cell::cross, Cell::perTick };

                for (auto at = 0; at < 15; ++at)
                    if (x >= cells[static_cast<std::size_t> (at)].getX()
                          && x < cells[static_cast<std::size_t> (at)].getRight())
                        return order[at];

                return Cell::none;
            }

            /*  WHAT THE DOH! CELL MEANS, on the row: the list has no tooltip
                per cell, and this is the one a person cannot guess. */
            juce::String getTooltipForRow (int) override
            {
                return "Doh!: what Doh! does with what a cue sent here. Meh (the default): it is the "
                       "device's operator's - nothing put back, nothing sent again. Undo(h): put back "
                       "where it can be read back, and sent again by the corrected GO. Rollback: under "
                       "Undo(h), the message Doh! sends to take back what nothing reads back - the desk's "
                       "own go-back command, an address then a value (/lx/key/go_back I). Empty: each "
                       "cue's previous command.";
            }

            int getNumRows() override { return static_cast<int> (rows.size()); }

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];

                g.setColour (Look::colour (theme, row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                const auto cells = cellsFor (juce::Rectangle<int> (0, 0, width, height));

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, "ink"));
                g.drawText (juce::String (entry.name), cells[0],
                            juce::Justification::centredLeft, true);

                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String (entry.prefix), cells[1], juce::Justification::centredLeft, true);

                /*  A DEVICE ON A SERIAL PORT (PC.11) says which, by the port's
                    name, and has no network port. */
                if (entry.transport == "serial")
                {
                    g.drawText ("serial: " + juce::String (serialName (entry.serial)), cells[2],
                                juce::Justification::centredLeft, true);
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x80\x93"), cells[3], juce::Justification::centredLeft);
                    g.setColour (Look::colour (theme, "ink-dim"));
                }

                /*  A DEVICE ON A MIDI PORT (DP.9) says which, by the port's
                    name, and has no network port either. */
                else if (entry.transport == "midi")
                {
                    g.drawText ("MIDI: " + juce::String (midiPortName (entry.midiPort)), cells[2],
                                juce::Justification::centredLeft, true);
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x80\x93"), cells[3], juce::Justification::centredLeft);
                    g.setColour (Look::colour (theme, "ink-dim"));
                }
                /*  A DEVICE ON AN MQTT BROKER (namespace draft §67, ANJ; MQ.6):
                    the broker, or Go.dot's own when the host is empty, and
                    1883 when the port says nothing - the one every client
                    assumes, so the cell says it rather than nothing. */
                else if (entry.transport == "mqtt")
                {
                    g.drawText (entry.host.empty() ? juce::String ("Go.dot's broker") : juce::String (entry.host),
                                cells[2], juce::Justification::centredLeft, true);
                    g.drawText (entry.port > 0 ? juce::String (entry.port) : juce::String ("1883"),
                                cells[3], juce::Justification::centredLeft);
                }
                else
                {
                    /*  A DEVICE THAT IS TWO MACHINES (namespace draft §208): the
                        one that leads, in full, then the other by the end of
                        its address - `192.168.1.10 + .11`. The cell is the width
                        of one address; the menu behind it says both whole. ONLY
                        WHERE THE OTHER IS SENT TO (audit 2027-01-02, C75), which
                        is over UDP: on a TCP connection both were drawn and the
                        backup was fed nothing. */
                    const auto other = entry.transport == "udp" ? entry.followingHost() : std::string {};
                    const auto lastDot = other.rfind ('.');

                    g.drawText (other.empty() ? juce::String (entry.host)
                                              : juce::String (entry.leadingHost()) + " + "
                                                    + juce::String (lastDot == std::string::npos ? other : other.substr (lastDot)),
                                cells[2], juce::Justification::centredLeft, true);

                    /*  A PORT OF NOUGHT IS NOT A PORT. The row's own default is
                        nothing at all, deliberately - no number could be right
                        for every device - so an empty cell is the honest drawing
                        and a bold nought would look like a decision somebody took. */
                    g.drawText (entry.port > 0 ? juce::String (entry.port) : juce::String(),
                                cells[3], juce::Justification::centredLeft);
                }

                /*  THE THREE SWITCHES, AS WORDS. WFS-DIY's ON and OFF, and the
                    word carries it rather than the colour (4.8): Rx, Tx and
                    Bundles (namespace draft 45). */
                for (auto at = 0; at < 3; ++at)
                {
                    const auto on = at == 0 ? entry.rx : at == 1 ? entry.tx : entry.bundles;

                    g.setColour (Look::colour (theme, on ? "ink" : "ink-off"));
                    g.drawText (on ? "ON" : "OFF", cells[static_cast<std::size_t> (4 + at)],
                                juce::Justification::centredLeft);
                }

                /*  DOH!'S SETTING IN WORDS (4.8): Meh, the default, or
                    Undo(h) - the author's words, 2026-10-02. */
                g.setColour (Look::colour (theme, entry.doh == "takeBack" ? "ink" : "ink-dim"));
                g.drawText (juce::String (entry.dohWord()), cells[7], juce::Justification::centredLeft, true);

                /*  The rollback, faint under Meh, which never reads it. */
                g.setColour (Look::colour (theme, entry.doh == "takeBack" ? "ink" : "ink-off"));
                g.drawText (juce::String (entry.dohRollback), cells[8], juce::Justification::centredLeft, true);

                /*  How many datagrams it is given a tick (§88), as a number. */
                g.setColour (Look::colour (theme, "ink"));
                g.drawText (juce::String (entry.perTick), cells[14], juce::Justification::centredLeft);

                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String (entry.sent), cells[9], juce::Justification::centredLeft);
                g.drawText (juce::String (entry.heard), cells[10], juce::Justification::centredLeft);

                /*  AND WHAT IS WRONG WITH IT, in the engine's own sentence.
                    This is the whole reason the row exists rather than a line
                    on a terminal at startup: a device that can never work used
                    to look exactly like one that works, in every client, until
                    a cue failed during the show. */
                if (! entry.problem.empty())
                {
                    g.setColour (Look::colour (theme, "failed"));
                    g.drawText (juce::String (entry.problem), cells[11],
                                juce::Justification::centredLeft, true);
                }

                /*  With nothing wrong, what its LISTEN is doing while a curve is
                    armed on it (O.10), in the engine's word: a word that fails
                    is drawn as a failure, so the word carries it and not only
                    the colour (4.8). */
                else if (entry.listen != "off")
                {
                    const auto failing = entry.listen == "unreachable" || entry.listen == "unsupported";
                    g.setColour (Look::colour (theme, failing ? "failed" : "ink-dim"));
                    g.drawText ("LISTEN " + juce::String (entry.listen), cells[11],
                                juce::Justification::centredLeft, true);
                }

                /*  AND, FOR A DEVICE OVER A CONNECTION (namespace draft §57,
                    AFJ; DP.6), what the link is doing, in the engine's word:
                    open is quiet and dim; anything else is the failure it is,
                    with its sentence - the word carries it, not the colour. */
                else if (entry.transport == "tcp" || entry.transport == "mqtt" || entry.transport == "https"
                           || entry.wire == "ssc")
                {
                    /*  A base station waiting to be trusted says so first, and
                        a click on the cell offers it (§124, BET). */
                    if (model::waitsForTrust (entry))
                    {
                        g.setColour (Look::colour (theme, "failed"));
                        g.drawText ("not trusted - click to trust its certificate " + juce::String (entry.certificate),
                                    cells[11], juce::Justification::centredLeft, true);
                    }
                    else
                    {
                        g.setColour (Look::colour (theme, entry.link == "open" && entry.linkProblem.empty() ? "ink-dim" : "failed"));
                        g.drawText ("link " + juce::String (entry.link)
                                      + (entry.linkProblem.empty() ? juce::String() : ": " + juce::String (entry.linkProblem)),
                                    cells[11], juce::Justification::centredLeft, true);
                    }
                }

                /*  THE KIND, and the newer preset when one is installed: the
                    word says so (4.8), and a click on the cell moves to it. */
                g.setColour (Look::colour (theme, entry.presetUpdate.empty() ? "ink-dim" : "ink"));
                g.drawText (juce::String (model::kindWordOf (entry, presets))
                              + (entry.presetUpdate.empty() ? juce::String() : juce::String (" - update")),
                            cells[12], juce::Justification::centredLeft, true);

                if (! locked)
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[13],
                                juce::Justification::centred);
                }
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& event) override
            {
                if (locked || row < 0 || static_cast<std::size_t> (row) >= rows.size() || ! send)
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];

                /*  THE ROW'S WIDTH, NOT THE LIST'S: a scrollbar makes the two
                    differ and every cell carved from the wrong one is off by
                    its width. */
                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                   : list.getWidth();

                const auto base = "/godot/mount/" + entry.id + "/";

                switch (cellAt (event.x, width))
                {
                    case Cell::cross:  send (gesture::deleteObject (entry.id)); return;
                    case Cell::kind:
                        kindMenu (entry);
                        return;
                    case Cell::rx:     send (gesture::setNode (base + "rx", entry.rx ? "false" : "true")); return;
                    case Cell::tx:     send (gesture::setNode (base + "tx", entry.tx ? "false" : "true")); return;
                    case Cell::bundles: send (gesture::setNode (base + "bundles", entry.bundles ? "false" : "true")); return;
                    case Cell::doh:    send (gesture::setNode (base + "doh", entry.doh == "takeBack" ? "leave" : "takeBack")); return;

                    case Cell::host:     chooseWay (row, width); return;

                    case Cell::port:
                        if (entry.transport == "serial" || entry.transport == "midi")
                            return;
                        editAt (row, cellAt (event.x, width), width);
                        return;

                    case Cell::name:
                    case Cell::prefix:
                    case Cell::perTick:
                    case Cell::rollback: editAt (row, cellAt (event.x, width), width); return;

                    case Cell::problem:
                        trustMenu (entry);
                        return;

                    case Cell::topics:
                    case Cell::secondHost:
                    case Cell::none:   return;
                }
            }

            /*  TRUSTING A BASE STATION (namespace draft §124, BET): its
                certificate's fingerprint written as the device's pin - a
                decision, kept in the show and undone as any edit is - or, for
                one already trusted, forgotten. Nothing for any other device. */
            void trustMenu (const model::DeviceRow& entry)
            {
                if (entry.transport != "https" || (entry.certificate.empty() && entry.pin.empty()))
                    return;

                juce::PopupMenu menu;
                menu.addItem (1, "Trust this certificate: " + juce::String (entry.certificate),
                              model::waitsForTrust (entry), false);
                menu.addItem (2, "Forget the trusted certificate", ! entry.pin.empty(), false);

                const auto pinRow = "/godot/mount/" + entry.id + "/pin";
                const auto certificate = entry.certificate;
                menu.showMenuAsync (juce::PopupMenu::Options(), [this, pinRow, certificate] (int chosen)
                                    {
                                        if (! send)
                                            return;
                                        if (chosen == 1)
                                            send (gesture::setNode (pinRow, certificate));
                                        else if (chosen == 2)
                                            send (gesture::setNode (pinRow, ""));
                                    });
            }

            void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override {}

            /*  What a cell holds as text: what the editor opens on, and what an
                unchanged commit is compared against. */
            static juce::String cellText (const model::DeviceRow& entry, Cell cell)
            {
                switch (cell)
                {
                    case Cell::name:     return juce::String (entry.name);
                    case Cell::prefix:   return juce::String (entry.prefix);
                    case Cell::host:     return juce::String (entry.host);
                    case Cell::topics:   return juce::String (entry.topics);
                    case Cell::secondHost: return juce::String (entry.secondHost);
                    case Cell::rollback: return juce::String (entry.dohRollback);
                    case Cell::port:     return entry.port > 0 ? juce::String (entry.port) : juce::String();
                    case Cell::perTick:  return juce::String (entry.perTick);

                    case Cell::rx:
                    case Cell::tx:
                    case Cell::bundles:
                    case Cell::doh:
                    case Cell::none:
                    case Cell::problem:
                    case Cell::kind:
                    case Cell::cross:    return {};
                }

                return {};
            }

            /*  WHERE THE DEVICE IS (PC.11; DP.6): a menu first - on the network
                by datagram or over a connection, at an address, or on one of
                the show's serial ports - then the host typed in place. The
                menu always, since a connection became a way (namespace draft
                §57, AFJ): until then a show with no serial port went straight
                to the editor, and a connection would have had no door. */
            void chooseWay (int row, int width)
            {
                const auto& entry = rows[static_cast<std::size_t> (row)];

                /*  A BASE STATION OVER HTTPS (§124, BET) is reached one way
                    only: its host is typed in place, and no menu offers a way
                    its wire cannot take. */
                if (entry.transport == "https")
                {
                    editAt (row, Cell::host, width);
                    return;
                }

                juce::PopupMenu menu;
                menu.addItem (1, "On the network, by datagram (UDP), at an address...", true, entry.transport == "udp");
                menu.addItem (2, "On the network, over a connection (TCP), at an address...", true, entry.transport == "tcp");
                for (std::size_t at = 0; at < serials.size(); ++at)
                    menu.addItem (static_cast<int> (at) + 3, "On serial port " + juce::String (serials[at].name)
                                    + (serials[at].path.empty() ? juce::String() : "  (" + juce::String (serials[at].path) + ")"),
                                  true, entry.transport == "serial" && entry.serial == serials[at].id);

                /*  AND THE SHOW'S MIDI PORTS (DP.9), after the serial ones:
                    a console on a cable, the midi wire only. */
                const auto firstMidi = static_cast<int> (serials.size()) + 3;

                for (std::size_t at = 0; at < midiPorts.size(); ++at)
                    menu.addItem (firstMidi + static_cast<int> (at), "On MIDI port " + juce::String (midiPorts[at].name.empty()
                                                                                                        ? midiPorts[at].id
                                                                                                        : midiPorts[at].name),
                                  true, entry.transport == "midi" && entry.midiPort == midiPorts[at].id);

                /*  AND A BROKER (namespace draft §67, ANJ; MQ.6), after the
                    ports: one at an address, or Go.dot's own; and, for a
                    device already on one, its topics typed in place. */
                const auto firstMqtt = firstMidi + static_cast<int> (midiPorts.size());
                const bool onMqtt = entry.transport == "mqtt";
                menu.addItem (firstMqtt, "On an MQTT broker, at an address...", true, onMqtt && ! entry.host.empty());
                menu.addItem (firstMqtt + 1, "On Go.dot's MQTT broker", true, onMqtt && entry.host.empty());
                menu.addItem (firstMqtt + 2, "Topics: " + juce::String (entry.topics) + "...", onMqtt, false);

                /*  AND ITS OTHER MACHINE (namespace draft §208): a processor's
                    backup, which gets every message the first does. A
                    processor that says it is one of two fills this itself;
                    typed empty, the device is one machine again. Which of the
                    two leads is said, never chosen here: the machines decide. */
                if (entry.transport == "udp" || ! entry.secondHost.empty())
                {
                    menu.addSeparator();
                    menu.addItem (firstMqtt + 3,
                                  entry.secondHost.empty() ? juce::String ("It is two machines: the other one, at an address...")
                                                           : "Its other machine: " + juce::String (entry.secondHost)
                                                                 + (entry.transport == "udp" ? "..." : " (sent to over UDP only)..."),
                                  true, ! entry.secondHost.empty());

                    if (! entry.secondHost.empty())
                        menu.addItem (-1, "Leads now: " + juce::String (entry.leader.empty() ? entry.host : entry.leader),
                                      false, false);
                }

                const auto id = entry.id;
                const auto ports = serials;
                const auto cables = midiPorts;
                menu.showMenuAsync (juce::PopupMenu::Options(),
                                    [this, id, ports, cables, width, firstMidi, firstMqtt] (int chosen)
                                    {
                                        /*  THE DEVICE'S ROW AS IT IS NOW, FOUND BY ITS NAME
                                            (audit 2026-12-24, A58; namespace draft §185).
                                            The row's number was kept from when the menu
                                            opened; a device made or deleted while it was
                                            open - by another window, by the page - moved
                                            the rows, and the address then typed in place
                                            went into another device. Gone meanwhile, there
                                            is no row and nothing is opened. */
                                        auto rowNow = static_cast<int> (rows.size());

                                        for (std::size_t at = 0; at < rows.size(); ++at)
                                            if (rows[at].id == id)
                                                rowNow = static_cast<int> (at);

                                        if (chosen == firstMqtt + 3)
                                        {
                                            if (rowNow < static_cast<int> (rows.size()))
                                                editAt (rowNow, Cell::secondHost, width);
                                            return;
                                        }

                                        if (chosen >= firstMqtt && send)
                                        {
                                            if (chosen == firstMqtt + 2)
                                            {
                                                if (rowNow < static_cast<int> (rows.size()))
                                                    editAt (rowNow, Cell::topics, width);
                                                return;
                                            }

                                            const bool own = chosen == firstMqtt + 1;
                                            for (const auto& device : rows)
                                                if (device.id == id && (device.transport != "mqtt" || device.host.empty() != own))
                                                    send (gesture::setNodes (model::deviceOnMqtt (id, own)));
                                            if (! own && rowNow < static_cast<int> (rows.size()))
                                                editAt (rowNow, Cell::host, width);
                                            return;
                                        }

                                        if (chosen >= firstMidi && send)
                                        {
                                            const auto at = static_cast<std::size_t> (chosen - firstMidi);
                                            if (at < cables.size())
                                                send (gesture::setNodes (model::deviceOnMidiPort (id, cables[at].id)));
                                            return;
                                        }
                                        if (chosen <= 0 || ! send)
                                            return;
                                        if (chosen == 1 || chosen == 2)
                                        {
                                            const std::string wanted = chosen == 1 ? "udp" : "tcp";
                                            for (const auto& device : rows)
                                                if (device.id == id && device.transport != wanted)
                                                    send (gesture::setNodes (chosen == 1 ? model::deviceOnNetwork (id)
                                                                                         : model::deviceOnTcp (id)));
                                            if (rowNow < static_cast<int> (rows.size()))
                                                editAt (rowNow, Cell::host, width);
                                            return;
                                        }
                                        const auto at = static_cast<std::size_t> (chosen - 3);
                                        if (at < ports.size())
                                            send (gesture::setNodes (model::deviceOnSerial (id, ports[at].id)));
                                    });
            }

            std::string serialName (const std::string& id) const
            {
                for (const auto& port : serials)
                    if (port.id == id)
                        return port.name.empty() ? port.id : port.name;
                return id.empty() ? std::string ("none") : id;
            }

            std::string midiPortName (const std::string& id) const
            {
                for (const auto& port : midiPorts)
                    if (port.id == id)
                        return port.name.empty() ? port.id : port.name;
                return id.empty() ? std::string ("none") : id;
            }

        public:
            /*  The show's serial ports, for the Where menu and a serial device's
                row (PC.11): read beside the devices every pass. */
            /*  And the show's MIDI ports (DP.9), for the same menu and a
                device on one's row. */
            void showPorts (std::vector<model::PortRow> ports)
            {
                auto same = ports.size() == midiPorts.size();

                for (std::size_t at = 0; same && at < ports.size(); ++at)
                    same = ports[at].id == midiPorts[at].id && ports[at].name == midiPorts[at].name;

                if (same)
                    return;

                midiPorts = std::move (ports);
                list.repaint();
            }

            void showSerials (std::vector<model::SerialRow> ports)
            {
                if (ports == serials)
                    return;
                serials = std::move (ports);
                list.repaint();
            }

            /*  THE REMOTES CONNECTED TO THIS MACHINE (namespace draft §68, ANT),
                a Find for each, on a line of their own above the filter's:
                rebuilt only when who is connected changes, so a button is not
                taken from under the pointer every pass. Not the show's - a fact
                about tonight - so Find works under the lock as Identify does. */
            void showRemotes (std::vector<model::RemoteRow> now)
            {
                const auto same = now.size() == remotes.size()
                                    && std::equal (now.begin(), now.end(), remotes.begin(),
                                                   [] (const model::RemoteRow& a, const model::RemoteRow& b)
                                                   {
                                                       return a.id == b.id && a.name == b.name && a.origin == b.origin;
                                                   });
                if (same)
                    return;

                remotes = std::move (now);
                findButtons.clear();

                for (const auto& remote : remotes)
                {
                    const auto named = remote.name.empty() ? remote.address() : remote.name;
                    auto* button = findButtons.add (new juce::TextButton ("Find " + juce::String (named)));
                    button->setTooltip (juce::String (named) + ", at " + juce::String (remote.address())
                                        + ": its screen flashes and it sounds until somebody touches it,"
                                          " or for thirty seconds. Asks for its find password first.");
                    button->onClick = [this, id = remote.id, named]
                    {
                        askFindPassword (id, named);
                    };
                    addAndMakeVisible (button);
                }

                remotesLabel.setText (remotes.empty() ? "Remotes: none connected." : "Remotes:",
                                      juce::dontSendNotification);
                resized();
            }

        private:
            /*  THE FIND PASSWORD, asked as WFS-DIY's Find My Remote asks it
                (namespace draft §126, BFJ): the tablet shows itself when it
                has none of its own or when this is the same. Sent empty all
                the same - a tablet without one answers, one with one does
                not. The last typed is offered again while Go.dot runs, and
                kept nowhere else: not the show's, and never in the log. */
            void askFindPassword (const std::string& id, const std::string& named)
            {
                auto* ask = new juce::AlertWindow ("Find " + juce::String (named),
                                                   "Its screen and camera light flash, it sounds its alarm and"
                                                   " vibrates until somebody touches it, or for thirty seconds."
                                                   " A tablet with a find password - set on its Connections tab -"
                                                   " answers only to it; leave this empty for one without.",
                                                   juce::MessageBoxIconType::NoIcon);
                ask->addTextEditor ("password", lastFindPassword(), "Find password", true);
                ask->addButton ("Find", 1, juce::KeyPress (juce::KeyPress::returnKey));
                ask->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

                ask->enterModalState (true, juce::ModalCallbackFunction::create (
                    [this, ask, id, safe = juce::Component::SafePointer<NetworkPage> (this)] (int result)
                    {
                        const auto password = ask->getTextEditorContents ("password");

                        if (safe == nullptr || result != 1 || ! send)
                            return;

                        lastFindPassword() = password;
                        send (gesture::findRemote (id, password.toStdString()));
                    }), true);
            }

            static juce::String& lastFindPassword()
            {
                static juce::String password;
                return password;
            }

            std::vector<model::SerialRow> serials;
            std::vector<model::PortRow> midiPorts;
            std::vector<model::RemoteRow> remotes;
            juce::OwnedArray<juce::TextButton> findButtons;
            juce::Label remotesLabel { {}, "Remotes: none connected." };

            /*  EDITED IN PLACE, the output list's gesture exactly: one click
                opens an editor over the cell, Return or clicking away commits,
                Escape puts it back. */
            void editAt (int row, Cell cell, int width)
            {
                const auto& entry = rows[static_cast<std::size_t> (row)];

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                const auto cells = cellsFor (place.withWidth (width).withX (list.getX()));
                const auto index = cell == Cell::name ? 0 : cell == Cell::prefix ? 1
                                 : cell == Cell::host || cell == Cell::topics || cell == Cell::secondHost ? 2
                                 : cell == Cell::rollback ? 8
                                 : cell == Cell::perTick ? 14 : 3;

                editing = entry.id;
                editingCell = cell;

                cellEditor.setBounds (cells[static_cast<std::size_t> (index)]);
                cellEditor.setText (cellText (entry, cell), juce::dontSendNotification);
                cellEditor.setVisible (true);
                cellEditor.showEditor();
            }

            void commitCell()
            {
                const auto id = editing;
                const auto cell = editingCell;

                editing.clear();
                cellEditor.setVisible (false);

                if (id.empty() || cellEditor.untouched() || ! send)
                    return;

                const auto typed = cellEditor.getText().trim();

                for (const auto& entry : rows)
                {
                    if (entry.id != id)
                        continue;

                    /*  UNCHANGED IS NOT A WRITE. Every one of these is an undo
                        step and a line in the log, so a click that opened an
                        editor and a click that closed it must not leave a
                        record of somebody deciding nothing. */
                    if (typed == cellText (entry, cell))
                        return;

                    /*  ITS OTHER MACHINE IS AN ADDRESS OR NOTHING (namespace
                        draft §208): the engine sends to a literal address
                        only, and reads anything else as no second machine -
                        which a cell showing a name would hide. */
                    if (cell == Cell::secondHost && typed.isNotEmpty() && juce::IPAddress (typed).toString() != typed)
                        return;

                    const auto name = cell == Cell::name     ? "name"
                                    : cell == Cell::prefix   ? "prefix"
                                    : cell == Cell::host     ? "host"
                                    : cell == Cell::topics   ? "topics"
                                    : cell == Cell::secondHost ? "secondHost"
                                    : cell == Cell::rollback ? "dohRollback"
                                    : cell == Cell::perTick  ? "perTick" : "port";

                    send (gesture::setNode ("/godot/mount/" + id + "/" + name,
                                            typed.toStdString()));
                    return;
                }
            }

            /*  FOUND'S MENU: what answered, a device already made from it ticked;
                why nothing did, when something is wrong; then "At an address...".
                The network is asked again as it opens, as the MIDI menus look
                for devices - the next opening has what answers to that. */
            void openFoundMenu()
            {
                if (send)
                    send (gesture::browseNetwork());

                juce::PopupMenu menu;
                const auto servers = answered.found;

                if (servers.empty())
                    menu.addItem (-1, answered.mode == "off" ? "Go.dot is not asking the network"
                                                            : "Nothing has announced itself on the network yet",
                                  false, false);

                for (std::size_t at = 0; at < servers.size(); ++at)
                    menu.addItem (static_cast<int> (at) + 1,
                                  juce::String (servers[at].name) + "  (" + juce::String (servers[at].host) + ":"
                                    + juce::String (servers[at].queryPort) + ")",
                                  true, ! model::deviceAt (servers[at], rows).empty());

                menu.addSeparator();
                menu.addItem (1000, "At an address...");

                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&foundButton),
                                    [this, servers] (int chosen)
                                    {
                                        if (chosen == 1000)
                                            askAddress();
                                        else if (chosen >= 1 && static_cast<std::size_t> (chosen) <= servers.size() && send)
                                        {
                                            const auto& server = servers[static_cast<std::size_t> (chosen) - 1];
                                            send (gesture::createDeviceAt (server.host, server.queryPort, server.name));
                                        }
                                    });
            }

            /*  A SERVER THAT DOES NOT ANNOUNCE ITSELF: its address and the port
                it answers OSCQuery on, as an IPv4 address - a device's host is
                one (§76.8). */
            void askAddress()
            {
                auto* ask = new juce::AlertWindow ("A device at an address",
                                                   "Go.dot asks the OSCQuery server there for its description and"
                                                   " makes a device of it, its addresses offered as menus.",
                                                   juce::MessageBoxIconType::NoIcon);
                ask->addTextEditor ("host", {}, "Address (IPv4)");
                ask->addTextEditor ("port", {}, "OSCQuery port");
                ask->addTextEditor ("name", {}, "Name (optional)");
                ask->addButton ("Make", 1, juce::KeyPress (juce::KeyPress::returnKey));
                ask->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

                ask->enterModalState (true, juce::ModalCallbackFunction::create (
                    [this, ask, safe = juce::Component::SafePointer<NetworkPage> (this)] (int result)
                    {
                        const auto host = ask->getTextEditorContents ("host").trim();
                        const auto port = ask->getTextEditorContents ("port").trim().getIntValue();
                        const auto name = ask->getTextEditorContents ("name").trim();

                        if (safe == nullptr || result != 1 || ! send)
                            return;

                        //  The engine refuses what is not an address; this says so at once.
                        if (juce::IPAddress (host).toString() != host || port < 1 || port > 65535)
                        {
                            presetsLabel.setColour (juce::Label::textColourId, Look::colour (theme, "failed"));
                            presetsLabel.setText ("Not made: \"" + host + ":" + juce::String (port)
                                                    + "\" is not an IPv4 address and a port", juce::dontSendNotification);
                            return;
                        }

                        send (gesture::createDeviceAt (host.toStdString(), port, name.toStdString()));
                    }), true);
            }

            /*  THE KIND CELL'S MENU: the newer preset when one is installed
                (namespace draft §57, AFO), and saving the device as a preset
                of yours when it has a description to save (§76, ARY). Nothing
                when it has neither. */
            void kindMenu (const model::DeviceRow& entry)
            {
                juce::PopupMenu menu;

                if (! entry.presetUpdate.empty())
                    menu.addItem (1, "Update to " + juce::String (entry.presetUpdate));

                if (model::canBeSavedAsPreset (entry))
                    menu.addItem (2, "Save as a preset...");

                if (menu.getNumItems() == 0)
                    return;

                menu.showMenuAsync (juce::PopupMenu::Options(),
                                    [this, id = entry.id, named = model::presetNameFor (entry),
                                     device = entry.name.empty() ? entry.prefix : entry.name] (int chosen)
                                    {
                                        if (chosen == 1 && send)
                                            send (gesture::refreshPreset (id));
                                        else if (chosen == 2)
                                            askPresetName (id, named, device);
                                    });
            }

            /*  THE NAME IT IS SAVED UNDER, asked as a template's is: the
                preset it came from, else its own name made one. A name of a
                preset already there is saved over it, one version on. */
            void askPresetName (const std::string& id, const std::string& named, const std::string& device)
            {
                auto* ask = new juce::AlertWindow ("Save as a preset",
                                                   "Saves the description of " + juce::String (device) + " to your"
                                                   " device presets, so a device can be made from it in any show on"
                                                   " this machine - or on another, once the file is copied there."
                                                   " Lower-case letters, digits and dashes.",
                                                   juce::MessageBoxIconType::NoIcon);
                ask->addTextEditor ("name", juce::String (named), "Name");
                ask->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
                ask->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

                ask->enterModalState (true, juce::ModalCallbackFunction::create (
                    [this, ask, id, safe = juce::Component::SafePointer<NetworkPage> (this)] (int result)
                    {
                        const auto name = ask->getTextEditorContents ("name").trim().toStdString();

                        if (safe == nullptr || result != 1 || name.empty() || ! send)
                            return;

                        send (gesture::savePreset (id, name));
                    }), true);
            }

            /*  A PREFIX NOTHING ELSE IS USING, so `ADD` always makes a device
                rather than a refusal. `/device1`, `/device2`: a word a person
                can read in an address, and one they will rename anyway. */
            std::string freePrefix() const
            {
                for (auto at = 1; at < 1000; ++at)
                {
                    const auto candidate = "/device" + std::to_string (at);
                    auto taken = false;

                    for (const auto& entry : rows)
                        if (entry.prefix == candidate)
                            taken = true;

                    if (! taken)
                        return candidate;
                }

                return "/device";
            }

            const model::Theme& theme;
            std::function<void (Event)> send;

            juce::ListBox list;
            juce::TextButton addDevice { "ADD" };
            juce::TextButton addPreset { "PRESET" };
            CellChooser presetChooser;
            std::vector<model::PresetRow> presets, presetsOffered;
            juce::TextButton showPresets { "Show presets folder" };
            juce::Label presetsLabel;
            model::PresetBank bank;
            juce::TextButton foundButton { "FOUND" };
            model::Discovery answered;
            juce::TextButton filter { "OSC Filter: Accept All" };
            juce::TextButton brokerButton { "MQTT broker: Off" };
            juce::Label brokerPortBox;
            model::BrokerRow broker;
            juce::Label summary;
            juce::Rectangle<int> heading;

            typedBox::CellLabel cellEditor;
            std::string editing;
            Cell editingCell = Cell::name;

            std::vector<model::DeviceRow> rows;
            bool locked = false, strict = false;
            int refused = 0;
        };

        /*  THE BOXES OF FADERS AND PADS THIS SHOW PLAYS FROM, THE STRIPS ON
            THEM, AND THE DCAs THOSE STRIPS CAN RIDE (PRD §3.16, §3.27, §3.28;
            namespace draft §16.7).

            THE MIDI TAB'S SHAPE, THREE TIMES OVER: rows painted by hand, one
            floating editor and one floating chooser moved to whichever cell
            was clicked, and every cell one `node.set` that lands at once. A
            surface has no hardware for this window to reopen - the engine
            re-reads the declarations after the tick (§16.6) - so nothing here
            is applied, as nothing on the Network tab is.

            THE STRIPS ARE THE PICKED SURFACE'S. A click anywhere on a
            surface's row picks it and the list under it follows; the first
            surface is picked until somebody picks another. Picking is this
            window's and never the show's, so it still works under the lock
            when nothing else on the page does.

            THREE BUTTONS, THREE DIFFERENT WORDS. A person scanning a tab reads
            the word on a button, and so does a test - which takes the first
            button it finds with a given word, and would never reach a second
            ADD.

            THE BUG ROUND OF 2026-10-05 (namespace draft §30, S4): "adding some
            DCA ... did not show the DCA anywhere and there is no way to
            rearrange the order". A strip's Role is now one menu that also
            names the DCA - one choice, a `node.set` of the role and then one
            of the DCA - and the DCA column that hid behind it is gone; each
            DCA says which faders ride it, "no fader" in words; and a strip is
            dragged to a new place on its surface, one `object.move`. */
        //==========================================================================
        /*  A STREAM DECK ON THE SURFACES PAGE (namespace draft §95), where a
            surface's strips would be - a deck has none: which deck it is, the
            cart its keys show, whether the show's keys are on it, how bright,
            and a picture of its keys drawn by the engine's own painter, so
            what is here is what the deck shows. Plugged in or not: with no
            deck found the keys are laid out as an MK.2's.

            THE PICTURE PLAYS, for trying a deck with no deck: a pad pressed
            here is pressed (`cue.press`, `cue.release` on letting go), GO is
            GO, Esc Esc, Doh! Doh!, the arrows the standby's. A page key is the
            deck's own and does nothing here.

            ELGATO'S APP HOLDS THE DECKS while it runs: the button shows while
            it does, and asks before anything is closed. */
        class DeckPanel final : public juce::Component
        {
        public:
            DeckPanel (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                for (auto* box : { &deckBox, &cartBox })
                    addAndMakeVisible (*box);

                deckBox.setTooltip ("Which Stream Deck this surface is, by its serial: the first one plugged"
                                    " in that no other surface names, or one in particular.");
                cartBox.setTooltip ("The cart whose cues fill the keys, from the top left in the cart's order.");

                deckBox.onChange = [this]
                {
                    const auto at = deckBox.getSelectedItemIndex();

                    if (! quiet && at >= 0 && static_cast<std::size_t> (at) < deckMenu.size())
                        write ("device", deckMenu[static_cast<std::size_t> (at)].first);
                };

                cartBox.onChange = [this]
                {
                    const auto at = cartBox.getSelectedItemIndex();

                    if (! quiet && at >= 0 && static_cast<std::size_t> (at) < cartMenu.size())
                        write ("cart", cartMenu[static_cast<std::size_t> (at)].first);
                };

                showKeysButton.setTooltip ("GO, Esc, Doh! and the standby's arrows at the end of the deck's"
                                           " last row, as many as it has room for.");
                showKeysButton.onClick = [this]
                {
                    if (! quiet)
                        write ("showKeys", showKeysButton.getToggleState() ? "true" : "false");
                };
                addAndMakeVisible (showKeysButton);

                brightnessLabel.setText ("Brightness", juce::dontSendNotification);
                brightnessLabel.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));
                addAndMakeVisible (brightnessLabel);

                brightness.setRange (0.0, 100.0, 1.0);
                brightness.setSliderStyle (juce::Slider::LinearHorizontal);
                brightness.setTextBoxStyle (juce::Slider::TextBoxRight, false, 44, 20);
                brightness.setTextValueSuffix (" %");
                brightness.setTooltip ("How bright the deck's keys are.");
                brightness.onDragEnd = [this]
                {
                    if (quiet)
                        return;

                    brightnessAnswer.wrote();
                    write ("brightness", std::to_string (static_cast<int> (brightness.getValue())));
                };
                addAndMakeVisible (brightness);

                closeAppButton.setTooltip ("Elgato's Stream Deck app is holding the decks. Close it so Go.dot"
                                           " can drive them?");
                closeAppButton.onClick = [this]
                {
                    juce::AlertWindow::showAsync (
                        juce::MessageBoxOptions()
                            .withIconType (juce::MessageBoxIconType::QuestionIcon)
                            .withTitle ("Close Elgato's Stream Deck app?")
                            .withMessage ("Elgato's Stream Deck app holds every deck while it runs, so Go.dot"
                                          " cannot drive this one. Close the app? Its own profiles come back"
                                          " when it is started again.")
                            .withButton ("Close the app", 1)
                            .withButton ("Leave it", 0)
                            .withAssociatedComponent (this),
                        [safe = juce::Component::SafePointer<DeckPanel> (this)] (int result)
                        {
                            if (result == 1 && safe != nullptr && safe->send)
                                safe->send (gesture::streamDeckCloseApp());
                        });
                };
                addChildComponent (closeAppButton);
            }

            void show (const model::SurfaceRow& deck, std::vector<std::pair<std::string, std::string>> decksNow,
                       std::vector<std::pair<std::string, std::string>> cartsNow, bool appHolds, bool editable)
            {
                const juce::ScopedValueSetter<bool> hush (quiet, true);

                const auto picked = deck.id != surfaceId;
                surfaceId = deck.id;

                //  Neither menu while a hand is in it or has just picked (MenuHold.h).
                const auto deckHeld = ! picked && deckHold.holds (deckBox);
                const auto cartHeld = ! picked && cartHold.holds (cartBox);

                if (! deckHeld && (picked || decksNow != deckMenu))
                {
                    deckMenu = std::move (decksNow);
                    fill (deckBox, deckMenu);
                }

                if (! cartHeld && (picked || cartsNow != cartMenu))
                {
                    cartMenu = std::move (cartsNow);
                    fill (cartBox, cartMenu);
                }

                if (! deckHeld) select (deckBox, deckMenu, deck.device);
                if (! cartHeld) select (cartBox, cartMenu, deck.cart);
                showKeysButton.setToggleState (deck.showKeys, juce::dontSendNotification);

                if (! brightness.isMouseButtonDown())
                    typedBox::follow (brightness, static_cast<double> (deck.brightness), brightnessAnswer);

                for (juce::Component* control : { static_cast<juce::Component*> (&deckBox),
                                                  static_cast<juce::Component*> (&cartBox),
                                                  static_cast<juce::Component*> (&showKeysButton),
                                                  static_cast<juce::Component*> (&brightness) })
                    control->setEnabled (editable);

                //  A Stream Deck+ shows no cart: its keys are its pages'.
                cartBox.setVisible (deck.model != "plus");

                if (closeAppButton.isVisible() != appHolds)
                {
                    closeAppButton.setVisible (appHolds);
                    resized();
                }

                const auto grid = model::deckGrid (deck.model);

                if (deck.keys != keysText || grid != columnsRows || deck.problem != problem)
                {
                    keysText = deck.keys;
                    keys = model::deckKeysOf (keysText);
                    columnsRows = grid;
                    problem = deck.connected ? std::string {} : deck.problem;
                    drawn.clear();
                    repaint();
                }
            }

            void resized() override
            {
                auto area = getLocalBounds();
                auto bar = area.removeFromTop (30).reduced (0, 3);

                deckBox.setBounds (bar.removeFromLeft (260));
                bar.removeFromLeft (8);

                if (cartBox.isVisible())
                {
                    cartBox.setBounds (bar.removeFromLeft (200));
                    bar.removeFromLeft (8);
                }

                showKeysButton.setBounds (bar.removeFromLeft (110));
                bar.removeFromLeft (8);

                if (closeAppButton.isVisible())
                    closeAppButton.setBounds (bar.removeFromRight (170));

                brightnessLabel.setBounds (bar.removeFromLeft (76));
                brightness.setBounds (bar.removeFromLeft (juce::jmin (220, bar.getWidth())));

                problemLine = area.removeFromBottom (20);
                picture = area.reduced (0, 6);
                drawn.clear();
            }

            void paint (juce::Graphics& g) override
            {
                //  Why the deck shows nothing, in the engine's sentence (§4.8: words, not a colour).
                if (! problem.empty())
                {
                    g.setFont (Look::font (theme, 12.0f));
                    g.setColour (Look::colour (theme, "failed"));
                    g.drawText (juce::String (problem), problemLine, juce::Justification::centredLeft, true);
                }

                const auto size = keySize();

                if (size <= 0 || keys.empty())
                    return;

                if (drawn.size() != keys.size())
                {
                    drawn.clear();

                    for (const auto& key : keys)
                        drawn.push_back (imageOf (key, size));
                }

                for (std::size_t at = 0; at < keys.size(); ++at)
                    g.drawImageAt (drawn[at], keyBounds (static_cast<int> (at)).getX(),
                                   keyBounds (static_cast<int> (at)).getY());
            }

            /*  A KEY PER FINGER (namespace draft §125, BFA): each pointer
                presses its own key and its lift lets go of that one
                (`model::DeckPresses`) - two fingers on two cue keys are two
                held clips, each released by its own finger. */
            void mouseDown (const juce::MouseEvent& event) override
            {
                const auto at = keyAt (event.getPosition());

                if (at < 0 || ! send)
                    return;

                const auto index = static_cast<std::size_t> (at);

                for (auto& command : presses.press (pointerKeyOf (event.source), index, keys[index], draggingPointers()))
                    send (std::move (command));
            }

            void mouseUp (const juce::MouseEvent& event) override
            {
                if (! send)
                    return;

                for (auto& command : presses.release (pointerKeyOf (event.source)))
                    send (std::move (command));
            }

            ~DeckPanel() override
            {
                //  A key still held by a hand is let go: its lift will never reach a panel that is gone.
                if (send)
                    for (auto& command : presses.releaseAll())
                        send (std::move (command));
            }

        private:
            const model::Theme& theme;
            std::function<void (Event)> send;

            juce::ComboBox deckBox, cartBox;
            MenuHold deckHold, cartHold;
            juce::ToggleButton showKeysButton { "Show keys" };
            juce::Label brightnessLabel;
            juce::Slider brightness;
            typedBox::Answer<double> brightnessAnswer;
            juce::TextButton closeAppButton { "Close Elgato's app..." };

            std::string surfaceId;
            std::vector<std::pair<std::string, std::string>> deckMenu, cartMenu;
            std::string keysText, problem;
            model::DeckPresses presses;
            std::vector<model::DeckKeyRow> keys;
            std::pair<int, int> columnsRows { 5, 3 };
            std::vector<juce::Image> drawn;
            juce::Rectangle<int> picture, problemLine;
            bool quiet = false;

            void write (const char* row, const std::string& value)
            {
                if (send && ! surfaceId.empty())
                    send (gesture::setNode ("/godot/surface/" + surfaceId + "/" + row, value));
            }

            static void fill (juce::ComboBox& box, const std::vector<std::pair<std::string, std::string>>& menu)
            {
                box.clear (juce::dontSendNotification);

                for (std::size_t at = 0; at < menu.size(); ++at)
                    box.addItem (juce::String::fromUTF8 (menu[at].second.c_str()), static_cast<int> (at) + 1);
            }

            static void select (juce::ComboBox& box, const std::vector<std::pair<std::string, std::string>>& menu,
                                const std::string& value)
            {
                for (std::size_t at = 0; at < menu.size(); ++at)
                    if (menu[at].first == value)
                    {
                        box.setSelectedItemIndex (static_cast<int> (at), juce::dontSendNotification);
                        return;
                    }
            }

            /*  THE KEYS AS LARGE AS THE ROOM ALLOWS, up to a Stream Deck+'s own
                120 pixels, a sixth of one between them. */
            int keySize() const
            {
                const auto [columns, rows] = columnsRows;

                if (columns <= 0 || rows <= 0 || picture.isEmpty())
                    return 0;

                const auto across = picture.getWidth() * 6 / (columns * 7 + 1);
                const auto down = picture.getHeight() * 6 / (rows * 7 + 1);
                return juce::jlimit (0, 120, juce::jmin (across, down));
            }

            juce::Rectangle<int> keyBounds (int index) const
            {
                const auto [columns, rows] = columnsRows;
                const auto size = keySize();
                const auto gap = size / 6;
                const auto column = columns > 0 ? index % columns : 0;
                const auto row = columns > 0 ? index / columns : 0;

                juce::ignoreUnused (rows);
                return { picture.getX() + gap + column * (size + gap), picture.getY() + gap + row * (size + gap),
                         size, size };
            }

            int keyAt (juce::Point<int> where) const
            {
                for (std::size_t at = 0; at < keys.size(); ++at)
                    if (keyBounds (static_cast<int> (at)).contains (where))
                        return static_cast<int> (at);

                return -1;
            }

            static wfg::surface::KeyPicture pictureOf (const model::DeckKeyRow& key)
            {
                using Glyph = wfg::surface::KeyPicture::Glyph;

                wfg::surface::KeyPicture picture;
                picture.top = key.top;
                picture.label = key.label;
                picture.bottom = key.bottom;
                picture.lit = key.lit;
                picture.dim = key.dim;

                const auto& a = key.action;
                picture.glyph = a == "go" ? Glyph::go
                              : a == "esc" ? Glyph::esc
                              : a == "doh" ? Glyph::doh
                              : a == "pause" ? Glyph::pause
                              : a == "standbyUp" ? Glyph::standbyUp
                              : a == "standbyDown" ? Glyph::standbyDown
                              : a == "cartPage" ? Glyph::pageNext
                              : a == "aimPrevious" ? Glyph::aimPrevious
                              : a == "aimNext" ? Glyph::aimNext
                              : a == "controlsPrevious" ? Glyph::controlsPrevious
                              : a == "controlsNext" ? Glyph::controlsNext
                              : a == "send" ? Glyph::pageSend
                              : a == "eq" ? Glyph::pageEq
                              : a == "fx" ? Glyph::pageFx
                              : a == "loop" ? Glyph::pageLoop
                                            : Glyph::none;

                const auto colour = juce::Colour::fromString ("ff" + juce::String (key.colour).trimCharactersAtStart ("#"));

                if (key.colour.size() == 7)
                    picture.background = { colour.getRed(), colour.getGreen(), colour.getBlue() };

                return picture;
            }

            static juce::Image imageOf (const model::DeckKeyRow& key, int size)
            {
                const auto pixels = wfg::surface::painter::key (pictureOf (key), size);
                juce::Image image (juce::Image::RGB, juce::jmax (1, pixels.width), juce::jmax (1, pixels.height), true);

                if (pixels.rgb.size() < static_cast<std::size_t> (pixels.width * pixels.height * 3))
                    return image;

                juce::Image::BitmapData data (image, juce::Image::BitmapData::writeOnly);

                for (int y = 0; y < pixels.height; ++y)
                    for (int x = 0; x < pixels.width; ++x)
                    {
                        const auto at = static_cast<std::size_t> ((y * pixels.width + x) * 3);
                        data.setPixelColour (x, y, juce::Colour (pixels.rgb[at], pixels.rgb[at + 1], pixels.rgb[at + 2]));
                    }

                return image;
            }
        };

        class SurfacesPage final : public juce::Component,
                                   public juce::DragAndDropContainer,
                                   public juce::DragAndDropTarget
        {
        public:
            SurfacesPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                for (auto* list : { &surfaceList, &stripList, &dcaList })
                {
                    list->setRowHeight (rowHeight);
                    list->setOutlineThickness (0);
                    list->setColour (juce::ListBox::backgroundColourId,
                                     Look::colour (themeToUse, "panel-in"));
                    addAndMakeVisible (*list);
                }

                surfaceList.setModel (&surfaceLister);
                stripList.setModel (&stripLister);
                dcaList.setModel (&dcaLister);

                /*  A STRIP ROW IS DRAGGED AND CLICKED BOTH (namespace draft
                    §30, S4), so its click waits for the hand to come up: a
                    press that turns into a drag is a move, and must not also
                    have opened the Role menu under it on the way down. */
                stripList.setRowSelectedOnMouseDown (false);

                for (auto* button : { &addSurfaceButton, &addStripButton, &addDcaButton })
                    addAndMakeVisible (*button);

                addSurfaceButton.setTooltip ("Declare a surface: the virtual panel this client draws"
                                             " under Show > Surfaces..., a Mackie Control unit, an"
                                             " Asparion D700, a pad controller or a Stream Deck. Its"
                                             " strips come with it; a Stream Deck has keys instead."
                                             " Once the show has a Mackie or a D700, the menu adds"
                                             " an extension to it: eight more faders on a port of"
                                             " their own, on a line under it.");
                addStripButton.setTooltip ("One more strip at the end of the surface picked above.");
                addDcaButton.setTooltip ("Declare a DCA: a trim that the cues and groups marked"
                                         " with it follow. A fader rides it once a strip's Role,"
                                         " above, names it.");

                /*  WHICH KIND OF SURFACE IS ASKED FIRST, in a popup of the
                    four profiles - the one chooser this page moves about,
                    opened over the button - because the profile decides how
                    many strips the surface is made with. */
                addSurfaceButton.onClick = [this] { chooseProfile(); };

                addStripButton.onClick = [this]
                {
                    if (send && ! locked && ! picked.empty())
                        send (gesture::createStrip (picked));
                };

                addDcaButton.onClick = [this]
                {
                    if (send && ! locked)
                        send (gesture::createDca (freeDcaName()));
                };

                /*  HIDDEN UNTIL A CELL IS CLICKED, and a child of the page
                    rather than of a list, so scrolling cannot leave either one
                    drawn over the wrong row: each is placed from the row's live
                    position when it opens. */
                addChildComponent (cellEditor);
                cellEditor.setEditable (false, true, false);
                cellEditor.setColour (juce::Label::backgroundColourId,
                                      Look::colour (themeToUse, "panel-in"));
                cellEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                cellEditor.onEditorHide = [this] { commitText(); };

                //  A save writes it and leaves it over the same cell (second reading 2026-12-28).
                cellEditor.stay = [this]
                {
                    return [this, field = editing, id = editingId]
                    {
                        editing = field;
                        editingId = id;
                    };
                };

                addChildComponent (chooser);
                chooser.onChange = [this] { commitChoice(); };

                /*  3DCONNEXION'S DRIVER, CLOSED ONLY WHEN ASKED (O.11, ZF): the
                    button shows while it holds the puck, and asks again before
                    anything is closed - it is another company's program. */
                closeDriverButton.setTooltip ("3Dconnexion's driver is holding the SpaceMouse. Close it so Go.dot"
                                              " can read the puck?");
                closeDriverButton.onClick = [this]
                {
                    juce::AlertWindow::showAsync (
                        juce::MessageBoxOptions()
                            .withIconType (juce::MessageBoxIconType::QuestionIcon)
                            .withTitle ("Close 3Dconnexion's driver?")
                            .withMessage ("3Dconnexion's driver is holding the SpaceMouse, so Go.dot cannot read"
                                          " it. Close the driver? Other programs that use the puck through it"
                                          " will lose it until it is started again.")
                            .withButton ("Close the driver", 1)
                            .withButton ("Leave it", 0)
                            .withAssociatedComponent (this),
                        [safe = juce::Component::SafePointer<SurfacesPage> (this)] (int result)
                        {
                            if (result == 1 && safe != nullptr && safe->send)
                                safe->send (gesture::spaceMouseCloseDriver());
                        });
                };
                addChildComponent (closeDriverButton);
            }

            /*  WHAT THE ENGINE'S SPACEMOUSE READER IS DOING (O.11), for the line
                beside the surfaces' title. */
            void showSpaceMouse (const std::string& statusNow, const std::string& nameNow)
            {
                if (statusNow == spaceMouseStatus && nameNow == spaceMouseName)
                    return;

                spaceMouseStatus = statusNow;
                spaceMouseName = nameNow;
                closeDriverButton.setVisible (spaceMouseStatus == "driver");
                repaint();
            }

            const std::string& spaceMouseWord() const noexcept { return spaceMouseStatus; }

            /*  WHAT A STREAM DECK'S PANEL OFFERS (namespace draft §95): the decks
                plugged in, the show's carts, and whether Elgato's app holds
                them - read off the snapshot every pass, after `show`. */
            void showDecks (const tree::TreeSnapshot& snapshot)
            {
                const auto* surface = surfaceOf (picked);
                deckMenu = model::deckChoices (snapshot, surface != nullptr ? surface->device : std::string {});
                cartMenu = model::cartChoices (snapshot);
                deckAppHolds = model::isYes (model::flag (snapshot, "/godot/engine/streamDeckApp"));
                placeDeckPanel();
            }
            juce::Button& closeDriver() noexcept { return closeDriverButton; }

            void show (std::vector<model::SurfaceRow> surfacesNow, std::vector<model::StripRow> stripsNow,
                       std::vector<model::DcaRow> dcasNow, std::vector<model::PortRow> portsNow,
                       bool editable)
            {
                const auto wasLocked = locked;
                const auto surfacesWere = surfacesKey();
                const auto stripsWere = stripsKey();
                const auto dcasWere = dcasKey();

                surfaces = std::move (surfacesNow);
                listed = model::surfaceLines (surfaces);
                allStrips = std::move (stripsNow);
                dcas = std::move (dcasNow);
                ports = std::move (portsNow);
                dcaMenu = model::dcaChoices (dcas);
                locked = ! editable;

                //  The picked surface stays picked while it exists.
                if (surfaceOf (picked) == nullptr)
                    picked = surfaces.empty() ? std::string {} : surfaces.front().id;

                strips = model::stripsOf (allStrips, picked);

                for (auto* button : { &addSurfaceButton, &addStripButton, &addDcaButton })
                    button->setVisible (editable);

                addStripButton.setEnabled (! picked.empty());
                placeDeckPanel();

                /*  THE LOCK TAKES AN EDIT THAT WAS UNDER WAY WITH IT, rather
                    than letting it land a moment after the show said no. The
                    state is cleared first, so the editor's own hide commits
                    nothing. */
                if (locked && ! wasLocked)
                {
                    editing = Field::none;
                    editingId.clear();

                    if (cellEditor.isBeingEdited())
                        cellEditor.hideEditor (true);

                    cellEditor.setVisible (false);

                    choosing = Choice::none;
                    choosingId.clear();
                    chooser.setVisible (false);

                    //  And a strip in the air lands nowhere: the drop is refused under the lock.
                    dropRow = -1;
                    repaint();
                }

                /*  A POPUP DISMISSED WITHOUT A CHOICE says nothing to the
                    chooser but that it is no longer open; the chooser goes back
                    under the cell it was covering on the next pass. */
                if (chooser.isVisible() && ! popupPending && ! chooser.isPopupActive())
                    chooser.setVisible (false);

                /*  REDRAWN WHEN SOMETHING DRAWN HAS MOVED, and not otherwise:
                    this is asked twenty-five times a second, and a strip's word
                    changes at run rate while its role does not. */
                const auto lockMoved = wasLocked != locked;

                refreshList (surfaceList, surfacesWere != surfacesKey(), lockMoved);
                refreshList (stripList, stripsWere != stripsKey(), lockMoved);
                refreshList (dcaList, dcasWere != dcasKey(), lockMoved);

                if (stripsWere != stripsKey())
                    repaint();      // the strips' title names the picked surface
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);

                const auto chrome = 3 * (barHeight + headingHeight) + 2 * sectionGap;
                const auto room = juce::jmax (0, area.getHeight() - chrome);

                /*  THE STRIPS GET THE MOST ROOM, being the longest list: eight
                    or sixteen to a surface, against a handful of surfaces and
                    DCAs. A Stream Deck's keys more still, drawn as keys (§95). */
                const auto middle = pickedIsDeck() ? 56 : 42;
                const auto top = pickedIsDeck() ? 20 : 30;
                const int heights[] { room * top / 100, room * middle / 100,
                                      room - room * top / 100 - room * middle / 100 };
                juce::ListBox* lists[] { &surfaceList, &stripList, &dcaList };
                juce::TextButton* buttons[] { &addSurfaceButton, &addStripButton, &addDcaButton };

                for (std::size_t at = 0; at < 3; ++at)
                {
                    if (at > 0)
                        area.removeFromTop (sectionGap);

                    auto bar = area.removeFromTop (barHeight);
                    titles[at] = bar.removeFromLeft (240);
                    buttons[at]->setBounds (bar.removeFromLeft (128).reduced (3, 1));

                    //  The SpaceMouse's line, right of the surfaces' button (O.11).
                    if (at == 0)
                    {
                        closeDriverButton.setBounds (bar.removeFromRight (150).reduced (3, 1));
                        spaceMouseLine = bar.reduced (12, 0);
                    }

                    headings[at] = area.removeFromTop (headingHeight);
                    lists[at]->setBounds (area.removeFromTop (heights[at]));

                    if (at == 1)
                    {
                        deckArea = headings[1].getUnion (lists[1]->getBounds());

                        if (deckPanel != nullptr)
                            deckPanel->setBounds (deckArea);
                    }
                }
            }

            void paint (juce::Graphics& g) override
            {
                const auto* pickedSurface = surfaceOf (picked);

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, "ink"));
                g.drawText ("Surfaces", titles[0], juce::Justification::centredLeft);
                g.drawText (pickedSurface != nullptr ? (pickedIsDeck() ? "Keys of " : "Strips of ")
                                                         + juce::String (pickedSurface->label())
                                                     : juce::String ("Strips"),
                            titles[1], juce::Justification::centredLeft, true);
                g.drawText ("DCAs", titles[2], juce::Justification::centredLeft);

                /*  THE SPACEMOUSE, in the engine's word (O.11): off until a curve
                    with a movement is armed, then searching, connected and its
                    name, or held by 3Dconnexion's driver - a word that fails is
                    drawn as one, the word carrying it (4.8). */
                {
                    const auto word = spaceMouseStatus.empty() ? std::string ("off") : spaceMouseStatus;
                    auto line = juce::String ("SpaceMouse: ") + juce::String (word);

                    if (word == "connected" && ! spaceMouseName.empty())
                        line << " - " << juce::String (spaceMouseName);
                    else if (word == "driver")
                        line = "SpaceMouse: held by 3Dconnexion's driver";

                    g.setFont (Look::font (theme, 12.0f));
                    g.setColour (Look::colour (theme, word == "driver" ? "failed" : "ink-dim"));
                    g.drawText (line, spaceMouseLine, juce::Justification::centredRight, true);
                    g.setFont (Look::font (theme, 13.0f));
                    g.setColour (Look::colour (theme, "ink"));
                }

                /*  THE COLUMN NAMES, painted and carved from each list's own
                    row width, as the MIDI tab carves them: a scrollbar makes a
                    row narrower than its list, and a heading carved from the
                    wrong one slides off the column it names. */
                g.setFont (Look::font (theme, 11.0f));
                g.setColour (Look::colour (theme, "ink-off"));

                const auto surfaceHeads = surfaceCells (headings[0].withWidth (rowWidth (surfaceList)));
                const char* surfaceNames[] { "Name", "Profile", "Port", "Preset", "Enabled", "State" };

                for (std::size_t at = 0; at < 6; ++at)
                    g.drawText (surfaceNames[at], surfaceHeads[at], juce::Justification::centredLeft);

                const auto stripHeads = stripCells (headings[1].withWidth (rowWidth (stripList)));
                const char* stripNames[] { "Strip", "Role", "State" };

                for (std::size_t at = 0; at < 3 && ! pickedIsDeck(); ++at)
                    g.drawText (stripNames[at], stripHeads[at], juce::Justification::centredLeft);

                const auto dcaHeads = dcaCells (headings[2].withWidth (rowWidth (dcaList)));
                const char* dcaNames[] { "Name", "Short name", "Fader", "Inside" };

                for (std::size_t at = 0; at < 4; ++at)
                    g.drawText (dcaNames[at], dcaHeads[at], juce::Justification::centredLeft);
            }

            /*  WHERE A DRAGGED STRIP WOULD LAND, drawn between two rows rather
                than on one, as the output list draws it: the gap is what a
                move names, and a lit row would read as "replace this". */
            void paintOverChildren (juce::Graphics& g) override
            {
                if (dropRow < 0)
                    return;

                const auto* viewport = stripList.getViewport();
                const auto y = stripList.getY() + dropRow * stripList.getRowHeight()
                                 - (viewport != nullptr ? viewport->getViewPositionY() : 0);

                g.setColour (Look::colour (theme, "picked"));
                g.fillRect (stripList.getX(), y - 1, stripList.getWidth(), 2);
            }

        private:
            static constexpr int rowHeight = 28;
            static constexpr int barHeight = 28;
            static constexpr int headingHeight = 18;
            static constexpr int sectionGap = 8;

            std::string spaceMouseStatus = "off", spaceMouseName;
            juce::Rectangle<int> spaceMouseLine;
            juce::TextButton closeDriverButton { "Close 3DxWare..." };

            enum class Which { surfaces, strips, dcas };

            /*  WHICH LIST IS ASKING. A `ListBoxModel` is told the row and never
                the list, so each of the three has its own small model that
                says which one it is and asks the page. */
            struct Lister final : public juce::ListBoxModel
            {
                Lister (SurfacesPage& ownerToUse, Which whichToUse) : owner (ownerToUse), which (whichToUse) {}

                int getNumRows() override { return owner.rowsIn (which); }

                void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
                {
                    owner.paintRow (which, row, g, width, height);
                }

                void listBoxItemClicked (int row, const juce::MouseEvent& event) override
                {
                    owner.clickRow (which, row, event);
                }

                //  One click opens the editor; a second lands in it (the output list's reason).
                void listBoxItemDoubleClicked (int, const juce::MouseEvent&) override {}

                juce::var getDragSourceDescription (const juce::SparseSet<int>& selected) override
                {
                    return owner.dragOf (which, selected);
                }

                SurfacesPage& owner;
                Which which;
            };

            /*  WHAT THE ONE EDITOR IS OVER, and what the one chooser is
                choosing - named rather than numbered, so a new column breaks a
                compile and not a gesture. */
            enum class Field { none, surfaceName, surfacePreset, dcaName, dcaShort };
            enum class Choice { none, addSurface, profile, port, role, dcaParent };

            enum class SurfaceCell { name, profile, port, preset, enabled, state, cross };
            enum class StripCell { index, role, word, cross };
            enum class DcaCell { name, shortName, faders, inside, cross, none };

            /*  ONE CARVE PER LIST, used by the painter, the hit test and the
                headings, so a click cannot land somewhere the eye says is
                another column. Carved from the right, the cross last where a
                delete belongs; the name takes what is left. */
            static std::array<juce::Rectangle<int>, 7> surfaceCells (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);

                const auto cross = area.removeFromRight (24);

                /*  "Enabled" needs more than 48 px at the headings' size, and
                    ran into "State": the room comes out of State, so every
                    cell to the left stays where it was. */
                const auto state = area.removeFromRight (134);
                const auto enabled = area.removeFromRight (64);
                const auto preset = area.removeFromRight (116);

                /*  ONE PORT A LINE (namespace draft §172): a master section's
                    port on its own line, each extension's on the line under it
                    - the room the two bank columns had. */
                const auto port = area.removeFromRight (208);
                const auto profile = area.removeFromRight (112);

                return { area, profile, port, preset, enabled, state, cross };
            }

            /*  THE ROLE CELL HAS THE OLD DCA CELL'S ROOM TOO (namespace draft
                §30, S4): it says "DCA: <name>" now, and the DCA column it
                replaces is gone - one cell, one menu. The strip's number keeps
                a grip at its left, drawn while a row can be dragged. */
            static constexpr int gripWidth = 18;

            static std::array<juce::Rectangle<int>, 4> stripCells (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);

                const auto cross = area.removeFromRight (24);
                const auto number = area.removeFromLeft (56);
                const auto role = area.removeFromLeft (juce::jmin (360, area.getWidth() / 2));

                return { number, role, area, cross };
            }

            static std::array<juce::Rectangle<int>, 5> dcaCells (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);

                /*  THE FADERS TAKE UP TO HALF OF WHAT IS LEFT: with two surfaces
                    each is named ("Asparion D700 · faders 3 and 7; Virtual
                    panel · fader 2"), and a DCA's name is short. */
                const auto cross = area.removeFromRight (24);
                const auto inside = area.removeFromRight (220);
                const auto faders = area.removeFromRight (juce::jmin (440, area.getWidth() / 2));
                const auto shortName = area.removeFromRight (140);

                return { area, shortName, faders, inside, cross };
            }

            static SurfaceCell surfaceCellAt (int x, int width)
            {
                const auto cells = surfaceCells (juce::Rectangle<int> (0, 0, width, rowHeight));
                const SurfaceCell order[] { SurfaceCell::name, SurfaceCell::profile, SurfaceCell::port,
                                            SurfaceCell::preset, SurfaceCell::enabled, SurfaceCell::state,
                                            SurfaceCell::cross };

                for (std::size_t at = 0; at < cells.size(); ++at)
                    if (x >= cells[at].getX() && x < cells[at].getRight())
                        return order[at];

                return SurfaceCell::state;
            }

            static StripCell stripCellAt (int x, int width)
            {
                const auto cells = stripCells (juce::Rectangle<int> (0, 0, width, rowHeight));
                const StripCell order[] { StripCell::index, StripCell::role, StripCell::word, StripCell::cross };

                for (std::size_t at = 0; at < cells.size(); ++at)
                    if (x >= cells[at].getX() && x < cells[at].getRight())
                        return order[at];

                return StripCell::word;
            }

            static DcaCell dcaCellAt (int x, int width)
            {
                const auto cells = dcaCells (juce::Rectangle<int> (0, 0, width, rowHeight));
                const DcaCell order[] { DcaCell::name, DcaCell::shortName, DcaCell::faders, DcaCell::inside,
                                        DcaCell::cross };

                for (std::size_t at = 0; at < cells.size(); ++at)
                    if (x >= cells[at].getX() && x < cells[at].getRight())
                        return order[at];

                return DcaCell::none;   // the margin either side: nothing to do
            }

            static std::string profileLabel (const std::string& profile)
            {
                for (const auto& choice : model::profileChoices())
                    if (choice.first == profile)
                        return choice.second;

                return profile;
            }

            static std::string joined (const std::vector<std::string>& parts)
            {
                std::string line;

                for (const auto& part : parts)
                    line += (line.empty() ? "" : " ") + part;

                return line;
            }

            static void addTo (std::string& key, const std::string& part)
            {
                key += part;
                key += '\x1f';
            }

            //  What each list draws, as one string: a change is a redraw.
            std::string surfacesKey() const
            {
                auto key = picked;
                addTo (key, locked ? "locked" : "open");

                for (const auto& entry : surfaces)
                {
                    for (const auto* part : { &entry.id, &entry.name, &entry.profile, &entry.preset,
                                              &entry.problem })
                        addTo (key, *part);

                    addTo (key, joined (entry.ports));
                    addTo (key, entry.enabled ? "on" : "off");
                    addTo (key, entry.stateWord());
                }

                for (const auto& port : ports)
                {
                    addTo (key, port.id);
                    addTo (key, port.label());
                }

                return key;
            }

            std::string stripsKey() const
            {
                auto key = picked;

                /*  AND ITS LINES, which say which of a D700's strips are on no
                    fader (§172). */
                if (const auto* pickedSurface = surfaceOf (picked))
                {
                    addTo (key, pickedSurface->label());
                    addTo (key, joined (pickedSurface->ports));
                }

                for (const auto& entry : strips)
                {
                    for (const auto* part : { &entry.id, &entry.role, &entry.dca, &entry.word })
                        addTo (key, *part);

                    addTo (key, std::to_string (entry.index));
                }

                for (const auto& choice : dcaMenu)
                {
                    addTo (key, choice.first);
                    addTo (key, choice.second);
                }

                return key;
            }

            std::string dcasKey() const
            {
                std::string key;

                /*  AND WHICH FADERS RIDE EACH, which changes with a strip's
                    role, a strip moved and a surface renamed - none of them a
                    change to the DCA itself. */
                for (const auto& entry : dcas)
                {
                    for (const auto* part : { &entry.id, &entry.name, &entry.shortName, &entry.parent })
                        addTo (key, *part);

                    addTo (key, model::fadersRiding (entry.id, allStrips, surfaces));
                }

                return key;
            }

            static void refreshList (juce::ListBox& list, bool changed, bool lockMoved)
            {
                if (changed)
                    list.updateContent();

                if (changed || lockMoved)
                    list.repaint();
            }

            int rowWidth (const juce::ListBox& list) const
            {
                if (const auto* viewport = list.getViewport())
                    if (const auto* viewed = viewport->getViewedComponent())
                        if (viewed->getWidth() > 0)
                            return viewed->getWidth();

                return list.getWidth();
            }

            //  Where a row of a list is, in this page's coordinates: where the editor and chooser go.
            static juce::Rectangle<int> rowOnPage (const juce::ListBox& list, int row, int width)
            {
                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                return place.withWidth (width).withX (list.getX());
            }

            const model::SurfaceRow* surfaceOf (const std::string& id) const
            {
                for (const auto& entry : surfaces)
                    if (entry.id == id)
                        return &entry;

                return nullptr;
            }

            const model::StripRow* stripOf (const std::string& id) const
            {
                for (const auto& entry : allStrips)
                    if (entry.id == id)
                        return &entry;

                return nullptr;
            }

            const model::DcaRow* dcaOf (const std::string& id) const
            {
                for (const auto& entry : dcas)
                    if (entry.id == id)
                        return &entry;

                return nullptr;
            }

            const model::PortRow* portOf (const std::string& id) const
            {
                for (const auto& entry : ports)
                    if (entry.id == id)
                        return &entry;

                return nullptr;
            }

            //  The DCA a menu names this identifier as, or nothing for one the show does not declare.
            const std::string* dcaLabel (const std::string& id) const
            {
                for (const auto& choice : dcaMenu)
                    if (! choice.first.empty() && choice.first == id)
                        return &choice.second;

                return nullptr;
            }

            int rowsIn (Which which) const
            {
                switch (which)
                {
                    case Which::surfaces: return static_cast<int> (listed.size());
                    case Which::strips:   return static_cast<int> (strips.size());
                    case Which::dcas:     return static_cast<int> (dcas.size());
                }

                return 0;
            }

            void paintRow (Which which, int row, juce::Graphics& g, int width, int height)
            {
                /*  A LIST ASKS FOR ROWS PAST ITS END to fill the space under
                    the last one, and that space is the list's own ground. */
                if (row < 0 || row >= rowsIn (which))
                    return;

                g.setColour (Look::colour (theme, row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                switch (which)
                {
                    case Which::surfaces: paintSurface (row, g, width, height); return;
                    case Which::strips:   paintStrip (row, g, width, height); return;
                    case Which::dcas:     paintDca (row, g, width, height); return;
                }
            }

            /*  A DASH AND NOT A BLANK for a cell nobody has filled - an empty
                cell reads as a value that failed to draw (the MIDI tab's
                rule). */
            void drawDash (juce::Graphics& g, juce::Rectangle<int> cell) const
            {
                g.setColour (Look::colour (theme, "ink-off"));
                g.drawText (juce::String::fromUTF8 ("\xe2\x80\x93"), cell, juce::Justification::centredLeft);
            }

            void drawCross (juce::Graphics& g, juce::Rectangle<int> cell) const
            {
                if (locked)
                    return;

                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cell, juce::Justification::centred);
            }

            void paintSurface (int row, juce::Graphics& g, int width, int height)
            {
                if (row < 0 || static_cast<std::size_t> (row) >= listed.size())
                    return;

                const auto line = listed[static_cast<std::size_t> (row)];
                const auto& entry = surfaces[line.surface];
                const auto isPicked = entry.id == picked;
                const auto cells = surfaceCells (juce::Rectangle<int> (0, 0, width, height));

                /*  THE PICKED SURFACE IS MARKED WITH A SHAPE as well as a
                    shade (§4.8): the strips below are its, and which row that
                    is must be readable without telling two greys apart. Its
                    extensions' lines are shaded with it, being the same box. */
                if (isPicked)
                {
                    g.setColour (Look::colour (theme, "panel-high"));
                    g.fillRect (0, 0, width, height - 1);
                }

                auto nameCell = cells[0];
                const auto mark = nameCell.removeFromLeft (14);

                /*  AN EXTENSION'S LINE (namespace draft §172): which one, and the
                    faders it carries, in words, set in under its master; its
                    port, and its cross. The profile, the preset, the switch and
                    the state are the master's, and said once, on its line. */
                if (line.extension())
                {
                    g.setFont (Look::font (theme, 12.0f));
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String::fromUTF8 (model::extensionWords (line.bank).c_str()),
                                nameCell.withTrimmedLeft (16), juce::Justification::centredLeft, true);

                    paintPort (g, entry, line.bank, cells[2]);
                    drawCross (g, cells[6]);
                    return;
                }

                if (isPicked)
                {
                    g.setColour (Look::colour (theme, "ink"));
                    g.setFont (Look::font (theme, 11.0f));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x96\xb8"), mark, juce::Justification::centredLeft);
                }

                //  Unnamed, it is called what its profile is, drawn dimmer as not somebody's word.
                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, entry.name.empty() ? "ink-dim" : "ink"));
                g.drawText (juce::String (entry.label()), nameCell, juce::Justification::centredLeft, true);

                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String (profileLabel (entry.profile)), cells[1],
                            juce::Justification::centredLeft, true);

                paintPort (g, entry, 0, cells[2]);

                /*  WHAT THE HARDWARE MUST BE SET TO, written down because it
                    cannot be detected (docs/godot-asparion-d700-protocol-0.1.md
                    §5): a D700 that nobody has said anything about is told what
                    it needs, greyed as advice rather than as a value. */
                if (entry.preset.empty() && entry.profile == "d700")
                {
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.drawText ("set it to Mackie", cells[3], juce::Justification::centredLeft, true);
                }
                else if (entry.preset.empty())
                    drawDash (g, cells[3]);
                else
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String (entry.preset), cells[3], juce::Justification::centredLeft, true);
                }

                //  The switch, as a word (WFS-DIY's ON and OFF, as on the Network tab).
                g.setColour (Look::colour (theme, entry.enabled ? "ink" : "ink-off"));
                g.drawText (entry.enabled ? "ON" : "OFF", cells[4], juce::Justification::centredLeft);

                /*  THE STATE IN WORDS, and the engine's own sentence when
                    something is wrong - never a colour on its own. */
                const auto word = entry.stateWord();
                const auto failing = ! entry.problem.empty() && word == entry.problem;

                g.setColour (Look::colour (theme, failing ? "failed" : "ink-dim"));
                g.drawText (juce::String (word), cells[5], juce::Justification::centredLeft, true);

                drawCross (g, cells[6]);
            }

            void paintPort (juce::Graphics& g, const model::SurfaceRow& entry, std::size_t bank,
                            juce::Rectangle<int> cell) const
            {
                //  The panel is this client and has no cable; a Stream Deck is on USB.
                if (! model::takesPorts (entry.profile))
                {
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.drawText ("no port needed", cell, juce::Justification::centredLeft, true);
                    return;
                }

                //  A line whose port is not chosen yet - written `-` (§172) - is a dash, as an empty cell is.
                const auto id = model::portOf (entry, bank);

                if (id.empty())
                {
                    drawDash (g, cell);
                    return;
                }

                /*  A PORT THE SHOW NO LONGER DECLARES IS STILL SHOWN, by its
                    identifier and marked, rather than as a blank: the surface
                    still names it, and a cell that hid it would make choosing
                    another port look like a fix rather than a change. */
                if (const auto* port = portOf (id))
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String (port->label()), cell, juce::Justification::centredLeft, true);
                }
                else
                {
                    g.setColour (Look::colour (theme, "failed"));
                    g.drawText (juce::String (id) + "  (not declared)", cell,
                                juce::Justification::centredLeft, true);
                }
            }

            void paintStrip (int row, juce::Graphics& g, int width, int height)
            {
                if (row < 0 || static_cast<std::size_t> (row) >= strips.size())
                    return;

                const auto& entry = strips[static_cast<std::size_t> (row)];
                const auto cells = stripCells (juce::Rectangle<int> (0, 0, width, height));

                /*  THE GRIP FIRST, because a row that can be dragged has to look
                    like one (the output list's rule), and left out under the
                    lock, which takes the move away with the rest of the
                    structure. Its room is kept either way, so the number does
                    not jump when the show is locked. */
                auto number = cells[0];
                const auto grip = number.removeFromLeft (gripWidth);

                if (! locked)
                {
                    g.setFont (Look::font (theme, 13.0f));
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x89\xa1"), grip, juce::Justification::centredLeft);
                }

                //  Fader one is strip one: the index is from nought, the drawing is not.
                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String (entry.index + 1), number, juce::Justification::centredLeft);

                /*  THE ROLE AND ITS DCA IN ONE CELL, in the words its menu
                    offers (namespace draft §30, S4): "Sampler", "DCA: Band". A
                    DCA strip riding none is drawn dimmer, and one naming a DCA
                    the show no longer declares in the failure tone - and the
                    words say both, never the colour alone (§4.8). */
                const auto riding = entry.role == "dca";
                const auto colour = ! riding                      ? "ink"
                                  : entry.dca.empty()             ? "ink-off"
                                  : dcaLabel (entry.dca) == nullptr ? "failed"
                                                                    : "ink";

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, colour));
                g.drawText (juce::String::fromUTF8 (model::roleWords (entry, dcas, bindingMenu).c_str()), cells[1],
                            juce::Justification::centredLeft, true);

                //  What it is doing, in the engine's word (§4.8).
                g.setFont (Look::font (theme, 12.0f));

                /*  A D700'S STRIP PAST ITS FADERS IS ON NONE (§172, BTF): its
                    strips are never banked, so after an extension is taken
                    away the ones it carried are out of reach until it comes
                    back - said, where the strip is, in words. */
                if (const auto* owner = surfaceOf (picked);
                    owner != nullptr && ! model::stripOnAFader (*owner, entry.index))
                {
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.drawText ("not on a fader", cells[2], juce::Justification::centredLeft, true);
                }
                else
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String (entry.word), cells[2], juce::Justification::centredLeft, true);
                }

                drawCross (g, cells[3]);
            }

            void paintDca (int row, juce::Graphics& g, int width, int height)
            {
                if (row < 0 || static_cast<std::size_t> (row) >= dcas.size())
                    return;

                const auto& entry = dcas[static_cast<std::size_t> (row)];
                const auto cells = dcaCells (juce::Rectangle<int> (0, 0, width, height));

                g.setFont (Look::font (theme, 13.0f));

                if (entry.name.empty())
                    drawDash (g, cells[0]);
                else
                {
                    g.setColour (Look::colour (theme, "ink"));
                    g.drawText (juce::String (entry.name), cells[0], juce::Justification::centredLeft, true);
                }

                /*  NO SHORT NAME IS A DASH, and a display then cuts the name to
                    its width: the short name is somebody's own, never the
                    machine's (PRD §3.16). */
                g.setFont (Look::font (theme, 12.0f));

                if (entry.shortName.empty())
                    drawDash (g, cells[1]);
                else
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String (entry.shortName), cells[1], juce::Justification::centredLeft, true);
                }

                /*  WHICH FADERS RIDE IT, read and never edited here (namespace
                    draft §30, S4): a DCA no fader rides says "no fader" in
                    words, so one made with ADD DCA and never put on a strip
                    is seen at once. A fader is given its DCA in its own row's
                    Role, above. */
                const auto riders = model::fadersRiding (entry.id, allStrips, surfaces);
                const auto ridden = std::any_of (allStrips.begin(), allStrips.end(),
                                                 [&entry] (const model::StripRow& strip)
                                                 { return strip.role == "dca" && strip.dca == entry.id; });

                g.setColour (Look::colour (theme, ridden ? "ink-dim" : "ink-off"));
                g.drawText (juce::String (riders), cells[2], juce::Justification::centredLeft, true);

                if (entry.parent.empty())
                    drawDash (g, cells[3]);
                else if (const auto* named = dcaLabel (entry.parent))
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String (*named), cells[3], juce::Justification::centredLeft, true);
                }
                else
                {
                    g.setColour (Look::colour (theme, "failed"));
                    g.drawText (juce::String (entry.parent) + "  (not declared)", cells[3],
                                juce::Justification::centredLeft, true);
                }

                drawCross (g, cells[4]);
            }

            juce::ListBox& listFor (Which which)
            {
                switch (which)
                {
                    case Which::surfaces: return surfaceList;
                    case Which::strips:   return stripList;
                    case Which::dcas:     return dcaList;
                }

                return surfaceList;
            }

            void clickRow (Which which, int row, const juce::MouseEvent& event)
            {
                /*  THE ROW'S WIDTH, NOT THE LIST'S: a scrollbar makes the two
                    differ, and every cell carved from the wrong one is off by
                    its width. */
                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                   : listFor (which).getWidth();

                switch (which)
                {
                    case Which::surfaces: clickSurface (row, event.x, width); return;
                    case Which::strips:   clickStrip (row, event.x, width); return;
                    case Which::dcas:     clickDca (row, event.x, width); return;
                }
            }

            void pick (const std::string& id)
            {
                if (id == picked)
                    return;

                picked = id;
                strips = model::stripsOf (allStrips, picked);
                addStripButton.setEnabled (! picked.empty());
                placeDeckPanel();

                surfaceList.repaint();
                stripList.updateContent();
                stripList.repaint();
                repaint();
            }

            void clickSurface (int row, int x, int width)
            {
                if (row < 0 || static_cast<std::size_t> (row) >= listed.size())
                    return;

                //  Copies: picking rereads the strips, and nothing here should hold a row across that.
                const auto line = listed[static_cast<std::size_t> (row)];
                const auto entry = surfaces[line.surface];

                pick (entry.id);

                if (locked || ! send)
                    return;

                const auto cells = surfaceCells (rowOnPage (surfaceList, row, width));
                const auto base = "/godot/surface/" + entry.id + "/";

                /*  AN EXTENSION'S LINE HAS ITS PORT AND ITS CROSS (§172): the
                    cross takes that line away - the lines after it move up a
                    bank, its strips kept (BTA) - and every other cell is its
                    master's, on the line above. */
                if (line.extension())
                {
                    switch (surfaceCellAt (x, width))
                    {
                        case SurfaceCell::port:
                            choosePort (entry, line.bank, cells[2]);
                            return;

                        case SurfaceCell::cross:
                            send (gesture::setNode (base + "ports", model::portsWithoutLine (entry, line.bank)));
                            return;

                        case SurfaceCell::name:
                        case SurfaceCell::profile:
                        case SurfaceCell::preset:
                        case SurfaceCell::enabled:
                        case SurfaceCell::state:
                            return;
                    }

                    return;
                }

                /*  THE MASTER'S CROSS DELETES THE SURFACE, its extensions with it
                    - they are lines of the one object - and ADD SURFACE offers
                    the master section again (BTB). */
                switch (surfaceCellAt (x, width))
                {
                    case SurfaceCell::cross:   send (gesture::deleteObject (entry.id)); return;
                    case SurfaceCell::enabled: send (gesture::setNode (base + "enabled",
                                                                       entry.enabled ? "false" : "true")); return;
                    case SurfaceCell::name:    editAt (cells[0], Field::surfaceName, entry.id, entry.name); return;
                    case SurfaceCell::preset:  editAt (cells[3], Field::surfacePreset, entry.id, entry.preset); return;
                    case SurfaceCell::profile: openChooser (cells[1], Choice::profile, entry.id,
                                                            model::profileChoices(), entry.profile); return;
                    case SurfaceCell::port:    choosePort (entry, 0, cells[2]); return;
                    case SurfaceCell::state:   return;
                }
            }

            /*  ONE LINE'S PORT (§172). A line whose port is not chosen yet
                keeps its place (`-`), so any line may be chosen in any order
                and "(none)" puts a line back to waiting: the old rule that a
                second bank waited for the first is gone with the gap it
                guarded against. */
            void choosePort (const model::SurfaceRow& entry, std::size_t bank, juce::Rectangle<int> cell)
            {
                if (! model::takesPorts (entry.profile))
                    return;

                openChooser (cell, Choice::port, entry.id, model::portChoices (ports), model::portOf (entry, bank));
                choosingBank = bank;
            }

            void clickStrip (int row, int x, int width)
            {
                if (locked || ! send || row < 0 || static_cast<std::size_t> (row) >= strips.size())
                    return;

                const auto entry = strips[static_cast<std::size_t> (row)];
                const auto cells = stripCells (rowOnPage (stripList, row, width));

                switch (stripCellAt (x, width))
                {
                    case StripCell::cross: send (gesture::deleteObject (entry.id)); return;
                    case StripCell::role:  chooseRole (cells[1], entry); return;
                    case StripCell::index:
                    case StripCell::word:  return;
                }
            }

            /*  THE ROLE MENU (namespace draft §30, S4): Sampler, then a DCA
                for each the show declares, greyed "no DCA yet" when there is
                none. The page's one chooser carries it like any other, keyed by
                the item's place in `roleMenu`, which `commitChoice` reads back:
                a choice is two words, a role and a DCA, and a chooser value is
                one. */
            void chooseRole (juce::Rectangle<int> cell, const model::StripRow& entry)
            {
                roleMenu = model::roleChoices (entry, dcas, bindingMenu);

                std::vector<std::pair<std::string, std::string>> items;
                std::string current;

                for (std::size_t at = 0; at < roleMenu.size(); ++at)
                {
                    items.push_back ({ std::to_string (at), roleMenu[at].label });

                    if (roleMenu[at].now)
                        current = items.back().first;
                }

                openChooser (cell, Choice::role, entry.id, items, current);

                //  The chooser numbers its items from one, in the order they were given.
                for (std::size_t at = 0; at < roleMenu.size(); ++at)
                    if (! roleMenu[at].enabled)
                        chooser.setItemEnabled (static_cast<int> (at) + 1, false);
            }

            void clickDca (int row, int x, int width)
            {
                if (locked || ! send || row < 0 || static_cast<std::size_t> (row) >= dcas.size())
                    return;

                const auto entry = dcas[static_cast<std::size_t> (row)];
                const auto cells = dcaCells (rowOnPage (dcaList, row, width));

                switch (dcaCellAt (x, width))
                {
                    case DcaCell::cross:     send (gesture::deleteObject (entry.id)); return;
                    case DcaCell::name:      editAt (cells[0], Field::dcaName, entry.id, entry.name); return;
                    case DcaCell::shortName: editAt (cells[1], Field::dcaShort, entry.id, entry.shortName); return;
                    case DcaCell::inside:
                    {
                        /*  EVERY DCA BUT THIS ONE. A cycle further up is the
                            engine's to refuse, and it does, by name; a DCA
                            inside itself is not worth offering at all. */
                        auto choices = dcaMenu;
                        choices.erase (std::remove_if (choices.begin(), choices.end(),
                                                       [&entry] (const auto& choice)
                                                       { return choice.first == entry.id; }),
                                       choices.end());

                        openChooser (cells[3], Choice::dcaParent, entry.id, choices, entry.parent);
                        return;
                    }

                    case DcaCell::faders:   //  a read-out: a fader is given its DCA in its own row
                    case DcaCell::none:
                        return;
                }
            }

            //==========================================================================
            /*  EDITED IN PLACE, the output list's gesture: one click opens the
                editor over the cell, Return or clicking away commits, Escape
                puts it back. */
            void editAt (juce::Rectangle<int> cell, Field field, const std::string& id,
                         const std::string& current)
            {
                editing = field;
                editingId = id;

                cellEditor.setBounds (cell);
                cellEditor.setText (juce::String (current), juce::dontSendNotification);
                cellEditor.setVisible (true);
                cellEditor.showEditor();
            }

            void commitText()
            {
                const auto field = editing;
                const auto id = editingId;

                editing = Field::none;
                editingId.clear();
                cellEditor.setVisible (false);

                if (id.empty() || cellEditor.untouched() || ! send || locked)
                    return;

                const auto typed = cellEditor.getText().trim().toStdString();

                /*  UNCHANGED IS NOT A WRITE: every one of these is an undo
                    step and a line in the log, so a click that opened the
                    editor and a click that closed it must leave no record of
                    somebody deciding nothing. And a row that has gone while it
                    was being typed into takes the edit with it. */
                const auto* surface = surfaceOf (id);
                const auto* dca = dcaOf (id);

                switch (field)
                {
                    case Field::surfaceName:
                        if (surface != nullptr && typed != surface->name)
                            send (gesture::setNode ("/godot/surface/" + id + "/name", typed));
                        return;

                    case Field::surfacePreset:
                        if (surface != nullptr && typed != surface->preset)
                            send (gesture::setNode ("/godot/surface/" + id + "/preset", typed));
                        return;

                    case Field::dcaName:
                        if (dca != nullptr && typed != dca->name)
                            send (gesture::setNode ("/godot/dca/" + id + "/name", typed));
                        return;

                    case Field::dcaShort:
                        if (dca != nullptr && typed != dca->shortName)
                            send (gesture::setNode ("/godot/dca/" + id + "/shortName", typed));
                        return;

                    case Field::none:
                        return;
                }
            }

            //==========================================================================
            /*  ONE CHOOSER, MOVED TO WHICHEVER CELL WAS CLICKED and filled at
                that moment. A value the menu does not offer - a port or a DCA
                the show no longer declares - is still in it, at the end and
                marked, rather than silently absent: the show names it, and a
                menu that dropped it would make choosing anything else look
                like a correction rather than a change.

                THE POPUP IS POSTED, NOT OPENED HERE, as JUCE's own ComboBox
                posts it: the click that asked for it may still be closing
                another popup. A later open supersedes an earlier one that has
                not appeared yet, by its ticket. */
            void openChooser (juce::Rectangle<int> cell, Choice what, const std::string& id,
                              const std::vector<std::pair<std::string, std::string>>& choices,
                              const std::string& current)
            {
                choosing = what;
                choosingId = id;
                choiceValues.clear();

                chooser.clear (juce::dontSendNotification);
                chooser.setTextWhenNothingSelected (what == Choice::addSurface ? "choose a profile" : "");

                auto selected = 0;

                for (const auto& choice : choices)
                {
                    choiceValues.push_back (choice.first);

                    const auto item = static_cast<int> (choiceValues.size());
                    chooser.addItem (juce::String (choice.second), item);

                    if (what != Choice::addSurface && choice.first == current)
                        selected = item;
                }

                if (selected == 0 && what != Choice::addSurface && ! current.empty())
                {
                    choiceValues.push_back (current);
                    selected = static_cast<int> (choiceValues.size());
                    chooser.addItem (juce::String (current) + "  (not declared)", selected);
                }

                chooser.setSelectedId (selected, juce::dontSendNotification);
                chooser.setBounds (cell);
                chooser.setVisible (true);
                chooser.toFront (false);

                popupPending = true;
                const auto ticket = ++popupTicket;

                juce::MessageManager::callAsync ([safe = juce::Component::SafePointer<SurfacesPage> (this), ticket]
                {
                    if (safe != nullptr && safe->popupTicket == ticket)
                        safe->popUp();
                });
            }

            void popUp()
            {
                popupPending = false;

                if (chooser.isVisible() && ! chooser.isPopupActive())
                    chooser.showPopup();
            }

            /*  ADD SURFACE'S MENU IS READ FROM THE SHOW (§172, BTB): a Mackie's
                and a D700's master section until the show has one, its
                extension in its place from then on. Keyed by the item's place
                in `addMenu`, as the role menu is: an item is a profile or a
                surface to extend, and a chooser value is one word. */
            void chooseProfile()
            {
                if (locked || ! send)
                    return;

                addMenu = model::addChoices (surfaces);

                std::vector<std::pair<std::string, std::string>> items;

                for (std::size_t at = 0; at < addMenu.size(); ++at)
                    items.push_back ({ std::to_string (at), addMenu[at].label });

                openChooser (addSurfaceButton.getBounds(), Choice::addSurface, {}, items, {});
            }

            /*  WHERE THE ADD MENU LANDS: one `surface.create`, with the
                profile's word and no name, so the surface is called what its
                profile is until somebody names it - or one `surface.extend` on
                the surface an extension item names, its port chosen after. */
            void addSurface (const model::AddChoice& choice)
            {
                if (! send || locked)
                    return;

                send (choice.extends.empty() ? gesture::createSurface (choice.profile)
                                             : gesture::extendSurface (choice.extends));
            }

            void commitChoice()
            {
                const auto what = choosing;
                const auto id = choosingId;
                const auto bank = choosingBank;
                const auto at = chooser.getSelectedId() - 1;

                choosing = Choice::none;
                choosingId.clear();
                choosingBank = 0;
                chooser.setVisible (false);

                if (! send || locked || at < 0 || at >= static_cast<int> (choiceValues.size()))
                    return;

                const auto value = choiceValues[static_cast<std::size_t> (at)];

                /*  CHOOSING WHAT IS ALREADY THERE IS NOT A WRITE, for the
                    reason typing it is not: each of these is an undo step. */
                switch (what)
                {
                    case Choice::addSurface:
                    {
                        const auto item = static_cast<std::size_t> (std::stoul (value));

                        if (item < addMenu.size())
                            addSurface (addMenu[item]);

                        return;
                    }

                    case Choice::profile:
                        if (const auto* entry = surfaceOf (id); entry != nullptr && entry->profile != value)
                            send (gesture::setNode ("/godot/surface/" + id + "/profile", value));
                        return;

                    /*  ONE LINE REWRITTEN, THE OTHERS KEPT (§172): the row is
                        every line's port, space-separated in bank order, `-`
                        for one not chosen yet, and a chooser is about one. */
                    case Choice::port:
                        if (const auto* entry = surfaceOf (id))
                            if (const auto line = model::portsWithLine (*entry, bank, value);
                                line != joined (entry->ports))
                                send (gesture::setNode ("/godot/surface/" + id + "/ports", line));
                        return;

                    case Choice::role:
                    {
                        /*  THE ROLE, THEN THE DCA, as one choice (namespace
                            draft §30, S4) - and worked out against the strip
                            as it is now rather than as it was when the menu
                            opened, so nothing already so is written again.
                            Gathered before the first is sent: a write may
                            refresh the rows under `entry`.

                            ONE CHOICE, ONE STEP (namespace draft §30.11): the
                            two writes go as one `node.setMany`, the role
                            first, so one press of Undo takes back both - TA's
                            two steps were the engine's to merge, and now are. */
                        const auto* entry = stripOf (id);
                        const auto chosen = static_cast<std::size_t> (at);

                        if (entry == nullptr || chosen >= roleMenu.size())
                            return;

                        /*  "BINDING: A NEW ONE" (§162): one is made, its control
                            this fader, and the strip given it as it arrives. */
                        if (roleMenu[chosen].makes)
                        {
                            std::vector<std::string> known;
                            for (const auto& binding : bindingMenu)
                                known.push_back (binding.id);

                            stripAwaiting = AwaitedBinding { id, std::move (known), juce::Time::getMillisecondCounter() };
                            send ({ origin::window, "binding.create",
                                    { osc::Value::string (""), osc::Value::string (""),
                                      osc::Value::string ("source"), osc::Value::string ("strip") } });
                            return;
                        }

                        const auto writes = model::roleWrites (*entry, roleMenu[chosen]);

                        if (! writes.empty())
                            send (gesture::setNodes (writes));

                        return;
                    }

                    case Choice::dcaParent:
                        if (const auto* entry = dcaOf (id); entry != nullptr && entry->parent != value)
                            send (gesture::setNode ("/godot/dca/" + id + "/dca", value));
                        return;

                    case Choice::none:
                        return;
                }
            }

            //==========================================================================
            /*  STRIPS ARE REORDERED BY DRAGGING (namespace draft §30, S4: "there
                is no way to rearrange the order"), as the outputs, the inputs
                and a rack chain are. A strip's place on its surface IS its
                fader number (§16.2) and the order a sampler group fills them
                in, so the move is the one `object.move` into the strip's own
                surface, and the engine renumbers the rest.

                THE IDENTIFIER, never the row number, tagged so nothing else
                dropped here is mistaken for a strip: a drag that carried a
                position would name a row that may have moved by the time it
                lands. Only the strips' list drags, and not under the lock. */
            juce::var dragOf (Which which, const juce::SparseSet<int>& selected) const
            {
                if (which != Which::strips || locked || ! send || selected.isEmpty())
                    return {};

                const auto row = selected[0];

                if (row < 0 || static_cast<std::size_t> (row) >= strips.size())
                    return {};

                return juce::var ("strip:" + juce::String (strips[static_cast<std::size_t> (row)].id));
            }

            bool isInterestedInDragSource (const SourceDetails& details) override
            {
                return ! locked && details.description.toString().startsWith ("strip:");
            }

            void itemDragMove (const SourceDetails& details) override
            {
                const auto gap = dropRowAt (details.localPosition);

                if (gap != dropRow)
                {
                    dropRow = gap;
                    repaint();
                }
            }

            void itemDragExit (const SourceDetails&) override
            {
                dropRow = -1;
                repaint();
            }

            void itemDropped (const SourceDetails& details) override
            {
                const auto gap = dropRowAt (details.localPosition);
                const auto id = details.description.toString()
                                  .fromFirstOccurrenceOf ("strip:", false, false).toStdString();

                dropRow = -1;
                repaint();

                if (locked || ! send || id.empty())
                    return;

                auto from = -1;

                for (std::size_t at = 0; at < strips.size(); ++at)
                    if (strips[at].id == id)
                        from = static_cast<int> (at);

                //  Nothing when it lands where it was, or off the list (model::stripMovePosition).
                if (const auto to = model::stripMovePosition (from, gap, rowsIn (Which::strips)))
                    send (gesture::moveObject (id, strips[static_cast<std::size_t> (from)].surface, *to));
            }

            /*  Which gap between the strips a point on this page is nearest:
                0 above the first and the count below the last, half a row down
                being what turns "on this row" into "after it". -1 off the list. */
            int dropRowAt (juce::Point<int> where) const
            {
                if (! stripList.getBounds().expanded (0, rowHeight / 2).contains (where))
                    return -1;

                const auto* viewport = stripList.getViewport();
                const auto inList = where.y - stripList.getY()
                                      + (viewport != nullptr ? viewport->getViewPositionY() : 0);
                const auto height = juce::jmax (1, stripList.getRowHeight());

                return juce::jlimit (0, rowsIn (Which::strips), (inList + height / 2) / height);
            }

            /*  A name nothing else is using, so ADD DCA always makes a DCA
                rather than two called the same thing. */
            std::string freeDcaName() const
            {
                for (auto at = 1; at < 1000; ++at)
                {
                    const auto candidate = "DCA " + std::to_string (at);

                    if (std::none_of (dcas.begin(), dcas.end(),
                                      [&candidate] (const model::DcaRow& entry) { return entry.name == candidate; }))
                        return candidate;
                }

                return "DCA";
            }

            const model::Theme& theme;
            std::function<void (Event)> send;

            /*  A STREAM DECK PICKED SHOWS ITS PANEL where the strips would be
                (namespace draft §95): a deck has no strips. Made the first time
                a deck is picked; a show with none never has one. */
            std::unique_ptr<DeckPanel> deckPanel;
            juce::Rectangle<int> deckArea;
            std::vector<std::pair<std::string, std::string>> deckMenu, cartMenu;
            bool deckAppHolds = false;

            bool pickedIsDeck() const
            {
                const auto* surface = surfaceOf (picked);
                return surface != nullptr && surface->profile == "streamDeck";
            }

            void placeDeckPanel()
            {
                const auto deck = pickedIsDeck();

                if (deck && deckPanel == nullptr)
                {
                    deckPanel = std::make_unique<DeckPanel> (theme, send);
                    addChildComponent (*deckPanel);
                    deckPanel->setBounds (deckArea);
                }

                //  The room moves with it (see `resized`).
                if (deckPanel != nullptr && deckPanel->isVisible() != deck)
                {
                    deckPanel->setVisible (deck);
                    resized();
                }

                stripList.setVisible (! deck);
                addStripButton.setVisible (! deck && ! locked);

                if (deck)
                    if (const auto* surface = surfaceOf (picked))
                        deckPanel->show (*surface, deckMenu, cartMenu, deckAppHolds, ! locked);
            }

            Lister surfaceLister { *this, Which::surfaces };
            Lister stripLister { *this, Which::strips };
            Lister dcaLister { *this, Which::dcas };

            juce::ListBox surfaceList, stripList, dcaList;
            juce::TextButton addSurfaceButton { "ADD SURFACE" }, addStripButton { "ADD STRIP" },
                             addDcaButton { "ADD DCA" };

            juce::Rectangle<int> titles[3], headings[3];

            typedBox::CellLabel cellEditor;
            Field editing = Field::none;
            std::string editingId;

            CellChooser chooser;
            Choice choosing = Choice::none;
            std::string choosingId;
            std::size_t choosingBank = 0;              // the line whose port the chooser is over (§172)
            std::vector<std::string> choiceValues;
            std::vector<model::RoleChoice> roleMenu;   // what the role chooser offers, by item
            std::vector<model::AddChoice> addMenu;     // what ADD SURFACE offers, by item (§172)

            /*  THE SHOW'S BINDINGS, as a fader's role menu offers them (§162),
                and a strip waiting for the binding "a new one" made. */
            std::vector<model::BindingChoice> bindingMenu;

            struct AwaitedBinding
            {
                std::string strip;
                std::vector<std::string> known;
                juce::uint32 at = 0;
            };

            std::optional<AwaitedBinding> stripAwaiting;

        public:
            /*  The bindings, read every pass (§162): what the role menu offers,
                and the strip waiting for a new one given it as it arrives - or
                nothing after three seconds, the show having refused it. */
            void showBindings (const std::vector<model::BindingRow>& rows)
            {
                bindingMenu.clear();

                for (const auto& row : rows)
                    bindingMenu.push_back ({ row.id, "Binding: " + (row.name.empty() ? row.id : row.name) });

                if (! stripAwaiting.has_value())
                    return;

                for (const auto& row : rows)
                    if (std::find (stripAwaiting->known.begin(), stripAwaiting->known.end(), row.id)
                          == stripAwaiting->known.end())
                    {
                        if (const auto* entry = stripOf (stripAwaiting->strip); entry != nullptr && send)
                        {
                            model::RoleChoice choice;
                            choice.role = "binding";
                            choice.binding = row.id;

                            if (const auto writes = model::roleWrites (*entry, choice); ! writes.empty())
                                send (gesture::setNodes (writes));
                        }

                        stripAwaiting.reset();
                        return;
                    }

                if (juce::Time::getMillisecondCounter() - stripAwaiting->at > 3000u)
                    stripAwaiting.reset();
            }

        private:
            bool popupPending = false;
            int popupTicket = 0;

            std::vector<model::SurfaceRow> surfaces;
            std::vector<model::SurfaceLine> listed;    // the surfaces list's rows: a master, then its extensions (§172)
            std::vector<model::StripRow> allStrips, strips;
            std::vector<model::DcaRow> dcas;
            std::vector<model::PortRow> ports;
            std::vector<std::pair<std::string, std::string>> dcaMenu;
            std::string picked;
            bool locked = false;
            int dropRow = -1;                          // the gap a dragged strip would land in
        };
        /*  THE PLUGINS TAB (Phase 9a, PR 9a.9). Two lists: what this machine's
            scan found, and the show's set - each entry with what became of it
            tonight in a WORD (loaded, loading, missing, failed) and its
            sentence beside it, never a colour alone (PRD §4.8). Add puts a
            known plugin in the set with the four words a replay needs; Remove
            is object.delete; Restart is plugin.restart, for an entry that
            failed; Preset file… copies a .vstpreset into the bundle's plugins/
            folder and names it on the row, the way a media file is named
            (§17.7).

            SCANNING IS HERE TOO (2026-09-26, the author's decision): Scan, with
            a menu of the formats, and Scan a folder… for one outside the
            formats' own - the command line's scan run as a child, its progress
            said in words under the list; the files a scan gave up on listed
            below it, each with Retry; and Load now, lit when the set differs
            from the audio graph, which rebuilds it. Scanning, adding and
            loading are refused while the show is locked, and say so. */
        class PluginsPage final : public juce::Component
        {
        public:
            PluginsPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch)),
                  knownLister (*this, Which::known), setLister (*this, Which::set),
                  skippedLister (*this, Which::skipped)
            {
                for (auto* list : { &knownList, &setList, &skippedList })
                {
                    list->setRowHeight (rowHeight);
                    list->setOutlineThickness (0);
                    list->setColour (juce::ListBox::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                    addAndMakeVisible (*list);
                }

                knownList.setModel (&knownLister);
                setList.setModel (&setLister);
                skippedList.setModel (&skippedLister);

                for (auto* label : { &knownHeading, &setHeading, &notice, &skippedHeading })
                {
                    label->setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                    addAndMakeVisible (*label);
                }

                knownHeading.setText ("This machine", juce::dontSendNotification);
                setHeading.setText ("The show's set, in chain order", juce::dontSendNotification);
                skippedHeading.setText ("Skipped by a scan", juce::dontSendNotification);
                notice.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));
                notice.setJustificationType (juce::Justification::centredLeft);

                for (auto* button : { &addButton, &removeButton, &restartButton, &presetButton,
                                      &scanButton, &folderButton, &retryButton, &loadButton })
                    addAndMakeVisible (*button);

                scanButton.onClick = [this] { chooseFormat(); };
                folderButton.onClick = [this] { chooseFolder(); };

                retryButton.setTooltip ("Scan the picked file again, alone - one that hung the scan or took"
                                        " it down. It is skipped by every scan until it is tried again.");
                retryButton.onClick = [this]
                {
                    if (send && ! locked && ! scanning() && pickedSkipped >= 0
                          && pickedSkipped < static_cast<int> (skipped.size()))
                        send (gesture::retryScan (skipped[static_cast<std::size_t> (pickedSkipped)]));
                };

                loadButton.onClick = [this]
                {
                    if (send && ! locked && setChanged)
                        send (gesture::loadPlugins());
                };

                addButton.setTooltip ("Declare the picked plugin in the show's set: every voice carries"
                                      " it, and an audio cue switches it in from its FX.");
                removeButton.setTooltip ("Take the picked entry out of the set. Cues that switched it in"
                                         " keep their Fx, aimed at nothing.");
                restartButton.setTooltip ("A fresh child process for the picked entry - for one that"
                                          " failed, or that stays down after failing twice.");
                presetButton.setTooltip ("A .vstpreset file for the picked entry, copied into the bundle's"
                                         " plugins/ folder and applied when the show opens.");

                addButton.onClick = [this]
                {
                    if (send && ! locked && pickedKnown >= 0 && pickedKnown < static_cast<int> (known.size()))
                    {
                        const auto& k = known[static_cast<std::size_t> (pickedKnown)];
                        send (gesture::createPlugin (k.name, k.identifier, k.format, k.path));
                    }
                };

                removeButton.onClick = [this]
                {
                    if (send && ! locked && pickedSet >= 0 && pickedSet < static_cast<int> (set.size()))
                        send (gesture::deleteObject (set[static_cast<std::size_t> (pickedSet)].id));
                };

                restartButton.onClick = [this]
                {
                    if (send && pickedSet >= 0 && pickedSet < static_cast<int> (set.size()))
                        send (gesture::restartPlugin (set[static_cast<std::size_t> (pickedSet)].id));
                };

                presetButton.onClick = [this] { choosePreset(); };
            }

            void show (std::vector<model::KnownPluginRow> knownNow, std::vector<model::PluginRow> setNow,
                       std::string bundlePathNow, bool editable, model::ScanRow scanNow,
                       std::vector<std::string> skippedNow, bool setChangedNow, std::string busyNow = {})
            {
                busy = std::move (busyNow);
                const auto knownWere = keyOf (known);
                const auto setWere = keyOf (set);
                const auto skippedWere = keyOf (skipped);
                const auto wasLocked = locked;
                const auto hadSkipped = ! skipped.empty();

                known = std::move (knownNow);
                set = std::move (setNow);
                bundlePath = std::move (bundlePathNow);
                locked = ! editable;
                scan = std::move (scanNow);
                skipped = std::move (skippedNow);
                setChanged = setChangedNow;

                if (pickedKnown >= static_cast<int> (known.size()))     pickedKnown = -1;
                if (pickedSet >= static_cast<int> (set.size()))         pickedSet = -1;
                if (pickedSkipped >= static_cast<int> (skipped.size())) pickedSkipped = -1;

                notice.setText (model::scanWords (scan, known.size()), juce::dontSendNotification);

                for (auto* button : { &addButton, &removeButton, &presetButton, &loadButton })
                    button->setVisible (editable);

                /*  SAID, NOT ONLY GREYED (PRD §4.8): what stops the scan is in
                    its tooltip, whichever it is. */
                scanButton.setTooltip (locked     ? juce::String ("The show is locked: unlock it to scan for plugins.")
                                       : scanning() ? juce::String ("A scan is running - its progress is under the list.")
                                                    : juce::String ("Scan this machine for plugins, in a process of its own:"
                                                                    " a plugin that hangs is skipped after 30 seconds."));
                folderButton.setTooltip ("Scan one folder beside the formats' own - an LV2 folder that is"
                                         " not a default one, say.");
                loadButton.setTooltip (! setChanged ? juce::String ("The audio graph holds the set as it stands.")
                                       : ! busy.empty() ? juce::String (busy) + ": Load now waits for nothing to sound."
                                                          " Stop it first - Esc."
                                       : juce::String ("The set differs from the audio graph: rebuild the graph with the"
                                                       " set as it stands. Only while nothing plays; the sound stops for"
                                                       " a moment."));

                updateButtons();

                const auto lockMoved = wasLocked != locked;

                if (knownWere != keyOf (known)) knownList.updateContent();
                if (knownWere != keyOf (known) || lockMoved) knownList.repaint();
                if (setWere != keyOf (set)) setList.updateContent();
                if (setWere != keyOf (set) || lockMoved) setList.repaint();
                if (skippedWere != keyOf (skipped)) { skippedList.updateContent(); skippedList.repaint(); }

                if (hadSkipped != ! skipped.empty())
                    resized();
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (8);
                auto left = area.removeFromLeft (area.getWidth() / 2).withTrimmedRight (4);
                auto right = area.withTrimmedLeft (4);

                knownHeading.setBounds (left.removeFromTop (22));
                notice.setBounds (left.removeFromBottom (22));

                auto machineButtons = left.removeFromBottom (26);
                addButton.setBounds (machineButtons.removeFromLeft (100));
                machineButtons.removeFromLeft (6);
                scanButton.setBounds (machineButtons.removeFromLeft (80));
                machineButtons.removeFromLeft (6);
                folderButton.setBounds (machineButtons.removeFromLeft (120));

                /*  The skipped files only when there are some: most machines
                    have none, and a list of nothing is a question nobody asked. */
                const auto showSkipped = ! skipped.empty();

                for (auto* part : { static_cast<juce::Component*> (&skippedHeading),
                                    static_cast<juce::Component*> (&skippedList),
                                    static_cast<juce::Component*> (&retryButton) })
                    part->setVisible (showSkipped);

                if (showSkipped)
                {
                    auto skippedArea = left.removeFromBottom (22 + rowHeight * 3 + 30);
                    skippedHeading.setBounds (skippedArea.removeFromTop (22));
                    retryButton.setBounds (skippedArea.removeFromBottom (26).removeFromLeft (90));
                    skippedList.setBounds (skippedArea.withTrimmedBottom (4));
                }

                knownList.setBounds (left.withTrimmedBottom (4));

                setHeading.setBounds (right.removeFromTop (22));
                auto buttons = right.removeFromBottom (26);
                removeButton.setBounds (buttons.removeFromLeft (80));
                buttons.removeFromLeft (6);
                restartButton.setBounds (buttons.removeFromLeft (80));
                buttons.removeFromLeft (6);
                presetButton.setBounds (buttons.removeFromLeft (110));
                buttons.removeFromLeft (6);
                loadButton.setBounds (buttons.removeFromLeft (90));
                setList.setBounds (right.withTrimmedBottom (4));
            }

        private:
            enum class Which { known, set, skipped };

            bool scanning() const { return scan.state == "scanning"; }

            void updateButtons()
            {
                addButton.setEnabled (pickedKnown >= 0 && ! locked);
                removeButton.setEnabled (pickedSet >= 0 && ! locked);
                presetButton.setEnabled (pickedSet >= 0 && ! locked && ! bundlePath.empty());
                restartButton.setEnabled (pickedSet >= 0);
                scanButton.setEnabled (! locked && ! scanning());
                folderButton.setEnabled (! locked && ! scanning());
                retryButton.setEnabled (pickedSkipped >= 0 && ! locked && ! scanning());
                loadButton.setEnabled (setChanged && ! locked && busy.empty());
            }

            /*  THE FORMATS, as a menu under the button: every one, or one. AU
                only where there is such a thing. */
            void chooseFormat()
            {
                if (locked || scanning() || ! send)
                    return;

                juce::PopupMenu menu;
                menu.addItem (1, "Every format");
                menu.addItem (2, "VST3");
               #if JUCE_MAC
                menu.addItem (3, "AU");
               #endif
                menu.addItem (4, "LV2");

                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&scanButton),
                                    [safe = juce::Component::SafePointer<PluginsPage> (this)] (int chosen)
                                    {
                                        if (safe == nullptr || chosen == 0 || ! safe->send)
                                            return;

                                        const char* words[] = { "", "", "vst3", "au", "lv2" };
                                        safe->send (gesture::scanPlugins (words[chosen]));
                                    });
            }

            /*  A FOLDER, for plugins outside the formats' own places; every
                format is asked about it. A member for launchAsync's reason. */
            void chooseFolder()
            {
                if (locked || scanning() || ! send)
                    return;

                chooser = std::make_unique<juce::FileChooser> ("A folder to scan for plugins", juce::File());
                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories,
                                      [safe = juce::Component::SafePointer<PluginsPage> (this)] (const juce::FileChooser& answered)
                                      {
                                          if (safe == nullptr || ! safe->send)
                                              return;

                                          const auto folder = answered.getResult();

                                          if (folder.isDirectory())
                                              safe->send (gesture::scanPlugins ({}, folder.getFullPathName().toStdString()));
                                      });
            }

            struct Lister final : public juce::ListBoxModel
            {
                Lister (PluginsPage& ownerToUse, Which whichToUse) : owner (ownerToUse), which (whichToUse) {}
                int getNumRows() override { return owner.rowsIn (which); }
                void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
                {
                    owner.paintRow (which, row, g, width, height);
                }
                void listBoxItemClicked (int row, const juce::MouseEvent&) override { owner.pick (which, row); }
                PluginsPage& owner;
                Which which;
            };

            static constexpr int rowHeight = 28;

            static std::string keyOf (const std::vector<model::KnownPluginRow>& rows)
            {
                std::string out;
                for (const auto& row : rows) out += row.identifier + '\n';
                return out;
            }

            static std::string keyOf (const std::vector<std::string>& rows)
            {
                std::string out;
                for (const auto& row : rows) out += row + '\n';
                return out;
            }

            static std::string keyOf (const std::vector<model::PluginRow>& rows)
            {
                std::string out;
                for (const auto& row : rows)
                    out += row.id + '|' + row.name + '|' + row.state + '|' + row.problem + '|' + row.preset + '|'
                             + std::to_string (row.latencySamples) + '|' + row.layout + '|' + row.late + '|'
                             + std::to_string (row.lateBlocks) + '\n';
                return out;
            }

            int rowsIn (Which which) const
            {
                return static_cast<int> (which == Which::known ? known.size()
                                       : which == Which::set   ? set.size()
                                                               : skipped.size());
            }

            void pick (Which which, int row)
            {
                if (which == Which::known)    pickedKnown = row < static_cast<int> (known.size()) ? row : -1;
                else if (which == Which::set) pickedSet = row < static_cast<int> (set.size()) ? row : -1;
                else                          pickedSkipped = row < static_cast<int> (skipped.size()) ? row : -1;

                updateButtons();
                knownList.repaint();
                setList.repaint();
                skippedList.repaint();
            }

            void paintRow (Which which, int row, juce::Graphics& g, int width, int height)
            {
                if (row < 0 || row >= rowsIn (which))
                    return;

                const auto picked = which == Which::known ? row == pickedKnown
                                  : which == Which::set   ? row == pickedSet
                                                          : row == pickedSkipped;
                g.setColour (Look::colour (theme, picked ? "panel-high" : row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);
                g.setColour (Look::colour (theme, "ink"));
                g.setFont (Look::font (theme, 14.0f));

                auto cell = juce::Rectangle<int> (0, 0, width, height).reduced (6, 0);

                if (which == Which::skipped)
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (skipped[static_cast<std::size_t> (row)], cell, juce::Justification::centredLeft, true);
                    return;
                }

                if (which == Which::known)
                {
                    const auto& k = known[static_cast<std::size_t> (row)];
                    g.drawText (k.name, cell.removeFromLeft (cell.getWidth() / 2), juce::Justification::centredLeft, true);
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (k.format + "  " + k.manufacturer, cell, juce::Justification::centredLeft, true);
                    return;
                }

                const auto& entry = set[static_cast<std::size_t> (row)];
                const auto nameCell = cell.removeFromLeft (cell.getWidth() / 3);
                g.drawText (juce::String (row + 1) + ". " + entry.name, nameCell, juce::Justification::centredLeft, true);

                /*  The state is a WORD, and the sentence follows it: what a
                    person reads at 04:12 when a strip has gone quiet. */
                juce::String said = entry.state;

                if (! entry.layout.empty())
                    said += ", " + juce::String (entry.layout);

                if (entry.latencySamples > 0)
                    said += ", " + juce::String (entry.latencySamples) + " samples late";

                if (! entry.preset.empty())
                    said += ", preset " + juce::String (entry.preset);

                if (! entry.problem.empty())
                    said += " - " + juce::String (entry.problem);

                g.setColour (Look::colour (theme, entry.state == "failed" || entry.state == "missing" ? "ink" : "ink-dim"));
                g.drawText (said, cell, juce::Justification::centredLeft, true);
            }

            /*  THE CHOOSER IS A MEMBER because launchAsync returns at once
                (Client.cpp's reason); the answer copies the file into the
                bundle's plugins/ folder and names it on the row - a file, not
                the bytes, for the reason media/file is. */
            void choosePreset()
            {
                if (pickedSet < 0 || pickedSet >= static_cast<int> (set.size()) || bundlePath.empty() || locked)
                    return;

                const auto entry = set[static_cast<std::size_t> (pickedSet)];
                chooser = std::make_unique<juce::FileChooser> ("A preset for " + entry.name, juce::File(),
                                                               "*.vstpreset;*.preset;*");

                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [safe = juce::Component::SafePointer<PluginsPage> (this), entry] (const juce::FileChooser& answered)
                                      {
                                          if (safe == nullptr)
                                              return;

                                          const auto file = answered.getResult();

                                          if (! file.existsAsFile())
                                              return;

                                          const auto folder = juce::File (juce::String (safe->bundlePath)).getChildFile ("plugins");
                                          folder.createDirectory();
                                          const auto copy = folder.getChildFile (file.getFileName());

                                          if (! audio::copyWhole (file, copy) || ! safe->send)
                                              return;

                                          safe->send (gesture::setNode ("/godot/plugin/" + entry.id + "/preset",
                                                                        file.getFileName().toStdString()));
                                      });
            }

            const model::Theme& theme;
            std::function<void (Event)> send;
            std::vector<model::KnownPluginRow> known;
            std::vector<model::PluginRow> set;
            std::vector<std::string> skipped;
            model::ScanRow scan;
            std::string bundlePath;
            bool locked = false;
            bool setChanged = false;
            std::string busy;
            int pickedKnown = -1, pickedSet = -1, pickedSkipped = -1;
            Lister knownLister, setLister, skippedLister;
            juce::ListBox knownList, setList, skippedList;
            juce::Label knownHeading, setHeading, notice, skippedHeading;
            juce::TextButton addButton { "Add to set" }, removeButton { "Remove" }, restartButton { "Restart" },
                             presetButton { "Preset file..." }, scanButton { "Scan" },
                             folderButton { "Scan a folder..." }, retryButton { "Retry" }, loadButton { "Load now" };
            std::unique_ptr<juce::FileChooser> chooser;
        };

        /*  THE RACK TAB (Phase 9b, namespace draft §18.3). The live rack's
            channels on the left, each a name, what it takes in and puts out,
            and how many plugins it carries; the picked channel's chain on the
            right, in the order it processes, each plugin with what became of
            it tonight in a word and its sentence beside it (PRD §4.8). Under
            both, what the chain would make a microphone late by with every
            plugin in, against the show's budget, in words (decision BY) - and
            Load now, which rebuilds the graph with the rack as it stands.

            EVERY ROW IS A COMMAND, as the Inputs tab's are: the three add
            buttons are `channel.create`; a double click on a name renames it
            and the class cell is a menu of the three, both `node.set`; the
            cross is `object.delete`. In the chain, Add... is `channel.plugin`
            with a plugin this machine's scan found, a dragged row is
            `object.move` within the channel, the cross takes a plugin out,
            Preset file... names a preset as the Plugins tab does, and Restart
            is `plugin.restart`. Ctrl-Z takes any edit back.

            The channels are not dragged: the rack has no order anybody hears,
            and a list that moves when dragged says it has one. */
        class RackPage final : public juce::Component,
                               public juce::DragAndDropContainer,
                               public juce::DragAndDropTarget
        {
        public:
            RackPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch)),
                  channelLister (*this, Which::channels), chainLister (*this, Which::chain)
            {
                for (auto* list : { &channelList, &chainList })
                {
                    list->setRowHeight (rowHeight);
                    list->setOutlineThickness (0);
                    list->setColour (juce::ListBox::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                    addAndMakeVisible (*list);
                }

                channelList.setModel (&channelLister);
                chainList.setModel (&chainLister);

                for (auto* label : { &channelHeading, &chainHeading, &budgetLabel, &budgetUnit, &said })
                {
                    label->setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                    addAndMakeVisible (*label);
                }

                channelHeading.setText ("Channels", juce::dontSendNotification);
                budgetLabel.setText ("Delay a mic cue's plugins may add", juce::dontSendNotification);
                budgetLabel.setJustificationType (juce::Justification::centredRight);
                budgetUnit.setText ("ms", juce::dontSendNotification);
                said.setJustificationType (juce::Justification::topLeft);

                addAndMakeVisible (budget);
                budget.setInputRestrictions (6, "0123456789.,");
                budget.setJustification (juce::Justification::centredRight);
                budget.setTooltip ("How much delay the plugins a mic cue switches in may add before the cue,"
                                   " its channel and the plugin that did it say so. Never refused and never"
                                   " compensated: crossing it is said in words.");
                budget.onReturnKey = [this] { commitBudget(); };
                budget.onFocusLost = [this] { commitBudget(); };

                addChildComponent (nameEditor);
                nameEditor.setEditable (false, true, false);
                nameEditor.setColour (juce::Label::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                nameEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                nameEditor.onEditorHide = [this] { commitName(); };

                //  A save writes it and leaves it over the same name (second reading 2026-12-28).
                nameEditor.stay = [this]
                {
                    return [this, id = editingId] { editingId = id; };
                };

                for (auto* button : { &addMono, &addWide, &addStereo, &addMonoAux, &addStereoAux, &addPlugin,
                                      &presetButton, &restartButton, &loadButton })
                    addAndMakeVisible (*button);

                addMonoAux.setTooltip ("An aux the cues send into - a reverb, a delay - taking one channel in."
                                       " Its chain, level, direct out and sends are its own, held by the show;"
                                       " a fade moves them for the night.");
                addStereoAux.setTooltip ("An aux the cues send into, taking two channels in - a stereo reverb"
                                         " return. Its chain, level, direct out and sends are its own.");

                addMono.setTooltip ("A channel for a microphone: mono in, mono out.");
                addWide.setTooltip ("A channel for a microphone through a stereo effect - a reverb, a"
                                    " chorus: mono in, stereo out.");
                addStereo.setTooltip ("A channel for a stereo line - a keyboard, another machine.");
                addPlugin.setTooltip ("Put a plugin this machine's scan found at the end of the picked"
                                      " channel's chain. It loads switched off; a mic cue switches it in.");
                presetButton.setTooltip ("A .vstpreset file for the picked plugin, copied into the bundle's"
                                         " plugins/ folder and applied when the show opens.");
                restartButton.setTooltip ("A fresh child process for the picked plugin - for one that"
                                          " failed, or that stays down after failing twice.");

                const auto add = [this] (const char* channelClass)
                {
                    if (! send || locked)
                        return;

                    /*  THE NEW CHANNEL IS PICKED when it arrives, so Add... goes
                        where somebody who just made one expects it to. */
                    channelsWhenAdded = static_cast<int> (rack.channels.size());
                    send (gesture::createRackChannel (channelClass));
                };

                addMono.onClick   = [add] { add ("mono"); };
                addWide.onClick   = [add] { add ("monoToStereo"); };
                addStereo.onClick = [add] { add ("stereo"); };

                /*  AN AUX (namespace draft §93): a shared channel, picked when
                    it arrives as a channel is. */
                const auto addAux = [this] (const char* channelClass)
                {
                    if (! send || locked)
                        return;

                    channelsWhenAdded = static_cast<int> (rack.channels.size());
                    send (gesture::createAux (channelClass));
                };

                addMonoAux.onClick   = [addAux] { addAux ("mono"); };
                addStereoAux.onClick = [addAux] { addAux ("stereo"); };
                addPlugin.onClick = [this] { choosePlugin(); };
                presetButton.onClick = [this] { choosePreset(); };

                restartButton.onClick = [this]
                {
                    if (send && ! pickedPluginId.empty())
                        send (gesture::restartPlugin (pickedPluginId));
                };

                loadButton.onClick = [this]
                {
                    if (send && ! locked && changed)
                        send (gesture::loadPlugins());
                };
            }

            void show (model::RackReading rackNow, std::string budgetTextNow,
                       std::vector<model::KnownPluginRow> knownNow, std::string bundlePathNow,
                       bool editable, bool changedNow, std::string busyNow = {})
            {
                busy = std::move (busyNow);
                const auto keyWas = keyOf (rack) + (locked ? "L" : "U");

                rack = std::move (rackNow);
                known = std::move (knownNow);
                bundlePath = std::move (bundlePathNow);
                locked = ! editable;
                changed = changedNow;

                /*  WHAT IS PICKED IS AN IDENTIFIER, kept across passes: the rows
                    are re-read every time, and a channel added above the picked
                    one must not move the pick onto its neighbour. */
                if (channelsWhenAdded >= 0 && static_cast<int> (rack.channels.size()) > channelsWhenAdded)
                {
                    pickedChannelId = rack.channels.back().id;
                    channelsWhenAdded = -1;
                }

                if (channelIndex (pickedChannelId) < 0)
                    pickedChannelId = rack.channels.empty() ? std::string {} : rack.channels.front().id;

                if (pluginIndex (pickedPluginId) < 0)
                    pickedPluginId.clear();

                if (! budget.hasKeyboardFocus (true) && budget.getText() != juce::String (budgetTextNow))
                    budget.setText (juce::String (budgetTextNow), juce::dontSendNotification);

                for (auto* button : { &addMono, &addWide, &addStereo, &addMonoAux, &addStereoAux, &addPlugin,
                                      &presetButton, &loadButton })
                    button->setVisible (editable);

                budget.setReadOnly (locked);

                /*  WHAT KEEPS IT WAITING, BY NAME (Phase 9b): the engine
                    refuses a rebuild while anything sounds, and a persistent
                    mic cue sounds all show. */
                loadButton.setTooltip (! changed ? juce::String ("The audio graph holds the rack as it stands.")
                                       : ! busy.empty() ? juce::String (busy) + ": Load now waits for nothing to sound."
                                                          " Stop it first - Esc."
                                       : juce::String ("The rack or the set differs from the audio graph: rebuild the"
                                                       " graph as they stand. Only while nothing plays; the sound"
                                                       " stops for a moment."));

                const auto* channel = pickedChannel();

                chainHeading.setText (channel == nullptr
                                        ? juce::String ("The picked channel's chain")
                                        : juce::String (channel->name) + "'s chain, in the order it processes",
                                      juce::dontSendNotification);

                said.setText (channel == nullptr
                                ? juce::String ("No rack channels yet. Add one for a microphone to pass through"
                                                " plugins of its own - a mic cue names the channel it plays through.")
                                : footWords (*channel),
                              juce::dontSendNotification);

                updateButtons();

                if (keyWas != keyOf (rack) + (locked ? "L" : "U"))
                {
                    channelList.updateContent();
                    chainList.updateContent();
                    channelList.repaint();
                    chainList.repaint();
                }
            }

            void paintOverChildren (juce::Graphics& g) override
            {
                if (dropRow < 0)
                    return;

                const auto y = chainList.getY() + dropRow * chainList.getRowHeight()
                                 - chainList.getViewport()->getViewPositionY();

                g.setColour (Look::colour (theme, "picked"));
                g.fillRect (chainList.getX(), y - 1, chainList.getWidth(), 2);
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);
                auto bar = area.removeFromTop (30);

                for (auto* button : { &addMono, &addWide, &addStereo, &addMonoAux, &addStereoAux })
                    button->setBounds (bar.removeFromLeft (button == &addWide ? 150 : 110).reduced (3, 0));

                budgetUnit.setBounds (bar.removeFromRight (30));
                budget.setBounds (bar.removeFromRight (56).reduced (0, 2));
                budgetLabel.setBounds (bar.withTrimmedLeft (8));

                area.removeFromTop (8);

                auto foot = area.removeFromBottom (44);
                loadButton.setBounds (foot.removeFromRight (100).withSizeKeepingCentre (100, 26));
                said.setBounds (foot.withTrimmedRight (8));
                area.removeFromBottom (4);

                auto left = area.removeFromLeft (area.getWidth() * 2 / 5).withTrimmedRight (4);
                auto right = area.withTrimmedLeft (4);

                channelHeading.setBounds (left.removeFromTop (22));
                channelList.setBounds (left);

                chainHeading.setBounds (right.removeFromTop (22));
                auto buttons = right.removeFromBottom (26);
                addPlugin.setBounds (buttons.removeFromLeft (90));
                buttons.removeFromLeft (6);
                presetButton.setBounds (buttons.removeFromLeft (110));
                buttons.removeFromLeft (6);
                restartButton.setBounds (buttons.removeFromLeft (80));
                chainList.setBounds (right.withTrimmedBottom (4));
            }

        private:
            enum class Which { channels, chain };

            struct Lister final : public juce::ListBoxModel
            {
                Lister (RackPage& ownerToUse, Which whichToUse) : owner (ownerToUse), which (whichToUse) {}
                int getNumRows() override { return owner.rowsIn (which); }
                void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
                {
                    owner.paintRow (which, row, g, width, height);
                }
                void listBoxItemClicked (int row, const juce::MouseEvent& event) override { owner.clicked (which, row, event); }
                void listBoxItemDoubleClicked (int row, const juce::MouseEvent& event) override
                {
                    owner.doubleClicked (which, row, event);
                }
                juce::var getDragSourceDescription (const juce::SparseSet<int>& selected) override
                {
                    return owner.dragOf (which, selected);
                }
                RackPage& owner;
                Which which;
            };

            static constexpr int rowHeight = 42;

            /*  A CHANNEL'S ROW IS TWO LINES, so its name has the column's width:
                the name above, and under it the class - a menu - and how many
                plugins the chain carries. Carved in one place so the painter and
                the click cut the same cells. */
            static constexpr int crossWidth = 24, markWidth = 14, classWidth = 118, takeWidth = 172, sideWidth = 150;

            /*  The name above, and beside it on the right the recorder (Phase
                9c) - a menu, on the line with the room; under them the class, a
                menu too, and how many plugins the chain carries. */
            struct ChannelCells
            {
                juce::Rectangle<int> mark, name, channelClass, take, count, cross;
            };

            static ChannelCells channelCells (int width, int height)
            {
                ChannelCells cells;
                auto area = juce::Rectangle<int> (0, 0, width, height).reduced (8, 0);

                cells.cross = area.removeFromRight (crossWidth);
                cells.mark = area.removeFromLeft (markWidth).removeFromTop (height / 2).withTrimmedTop (4);

                auto top = area.removeFromTop (height / 2);
                cells.take = top.removeFromRight (takeWidth).withTrimmedTop (4);
                cells.name = top.withTrimmedTop (4);
                cells.channelClass = area.removeFromLeft (classWidth).withTrimmedBottom (4);
                cells.count = area.withTrimmedBottom (4);
                return cells;
            }

            /*  WHAT THE FOOT SAYS OF THE PICKED CHANNEL: the delay against the
                budget, and on a sampling channel what its take sets aside. */
            juce::String footWords (const model::RackChannelRow& channel) const
            {
                auto words = juce::String (channel.name) + ": " + juce::String (model::budgetWords (channel, rack));

                if (const auto take = model::takeWords (channel, rack); ! take.empty())
                    words += " " + juce::String (take);

                return words;
            }

            /*  A PLUGIN'S SIDE on a sampling channel (Phase 9c, decision BZ): the
                start of its second line, a menu, where the other rows keep that
                line for what became of the plugin. */
            static juce::Rectangle<int> sideCell (int width, int height)
            {
                auto area = juce::Rectangle<int> (0, 0, width, height).reduced (8, 0);
                area.removeFromRight (crossWidth);
                area.removeFromLeft (18 + markWidth);
                return area.removeFromBottom (height / 2).withTrimmedBottom (4).removeFromLeft (sideWidth);
            }

            const model::RackChannelRow* pickedChannel() const
            {
                const auto at = channelIndex (pickedChannelId);
                return at < 0 ? nullptr : &rack.channels[static_cast<std::size_t> (at)];
            }

            int channelIndex (const std::string& id) const
            {
                for (std::size_t at = 0; at < rack.channels.size(); ++at)
                    if (rack.channels[at].id == id)
                        return static_cast<int> (at);

                return -1;
            }

            int pluginIndex (const std::string& id) const
            {
                if (const auto* channel = pickedChannel())
                    for (std::size_t at = 0; at < channel->chain.size(); ++at)
                        if (channel->chain[at].id == id)
                            return static_cast<int> (at);

                return -1;
            }

            int rowsIn (Which which) const
            {
                if (which == Which::channels)
                    return static_cast<int> (rack.channels.size());

                const auto* channel = pickedChannel();
                return channel == nullptr ? 0 : static_cast<int> (channel->chain.size());
            }

            void updateButtons()
            {
                const auto* channel = pickedChannel();

                addPlugin.setEnabled (channel != nullptr && ! locked);
                presetButton.setEnabled (! pickedPluginId.empty() && ! locked && ! bundlePath.empty());
                restartButton.setEnabled (! pickedPluginId.empty());
                loadButton.setEnabled (changed && ! locked && busy.empty());
            }

            static std::string keyOf (const model::RackReading& reading)
            {
                std::string out = std::to_string (reading.sampleRate) + '|' + std::to_string (reading.budgetMs) + '\n';

                for (const auto& channel : reading.channels)
                {
                    out += channel.id + '|' + channel.name + '|' + channel.channelClass + '|'
                             + std::to_string (channel.latencySamples) + '|' + std::to_string (channel.takeSeconds) + '|'
                             + std::to_string (channel.layers) + '|' + std::to_string (channel.takeMemoryMb) + '|'
                             + channel.takeProblem + '\n';

                    for (const auto& entry : channel.chain)
                        out += ' ' + entry.id + '|' + entry.name + '|' + entry.state + '|' + entry.problem + '|'
                                 + entry.preset + '|' + std::to_string (entry.latencySamples) + '|' + entry.layout + '|'
                                 + entry.side + '\n';
                }

                return out;
            }

            void paintRow (Which which, int row, juce::Graphics& g, int width, int height)
            {
                if (row < 0 || row >= rowsIn (which))
                    return;

                if (which == Which::channels)
                    paintChannel (rack.channels[static_cast<std::size_t> (row)], row, g, width, height);
                else
                    paintEntry (pickedChannel()->chain[static_cast<std::size_t> (row)], row, g, width, height);
            }

            void paintChannel (const model::RackChannelRow& channel, int row, juce::Graphics& g, int width, int height)
            {
                const auto isPicked = channel.id == pickedChannelId;
                const auto cells = channelCells (width, height);

                g.setColour (Look::colour (theme, isPicked ? "panel-high" : row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                /*  THE PICKED CHANNEL IS MARKED WITH A SHAPE as well as a shade
                    (§4.8), as the Surfaces tab marks its surface: the chain on
                    the right is this one's. */
                if (isPicked)
                {
                    g.setColour (Look::colour (theme, "ink"));
                    g.setFont (Look::font (theme, 11.0f));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x96\xb8"), cells.mark, juce::Justification::centredLeft);
                }

                if (! locked)
                {
                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.setFont (Look::font (theme, 13.0f));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells.cross, juce::Justification::centred);
                }

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, "ink"));
                g.drawText (juce::String (channel.name), cells.name, juce::Justification::centredLeft, true);

                /*  THE CLASS IS A MENU, and drawn as one - its word and a small
                    arrow - so that it is found by looking and not by accident. */
                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText ((channel.aux ? juce::String::fromUTF8 ("Aux \xc2\xb7 ") : juce::String())
                              + juce::String (channel.classWord()) + (locked ? juce::String() : juce::String::fromUTF8 (" \xe2\x96\xbe")),
                            cells.channelClass, juce::Justification::centredLeft, true);

                /*  THE RECORDER, a menu as the class is (Phase 9c): its word says
                    whether the channel samples, and a dot marks one that does.
                    An aux has none (namespace draft §93): it says what feeds it. */
                if (channel.aux)
                    g.drawText ("fed by the cues' sends", cells.take, juce::Justification::centredRight, true);
                else
                g.drawText ((channel.samples() ? juce::String::fromUTF8 ("\xe2\x97\x8f ") : juce::String())
                              + juce::String (channel.takeWord())
                              + (locked ? juce::String() : juce::String::fromUTF8 (" \xe2\x96\xbe")),
                            cells.take, juce::Justification::centredRight, true);

                /*  OVER BUDGET IS SAID, never only coloured (§4.8): the words go
                    after the count, and the whole sentence is at the foot. */
                g.drawText (juce::String (channel.chainWord())
                              + (model::overBudget (channel, rack) ? juce::String::fromUTF8 (" \xc2\xb7 over budget")
                                                                   : juce::String()),
                            cells.count, juce::Justification::centredLeft, true);
            }

            void paintEntry (const model::PluginRow& entry, int row, juce::Graphics& g, int width, int height)
            {
                const auto isPicked = entry.id == pickedPluginId;

                g.setColour (Look::colour (theme, isPicked ? "panel-high" : row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                auto area = juce::Rectangle<int> (0, 0, width, height).reduced (8, 0);
                auto cross = area.removeFromRight (crossWidth);

                if (! locked)
                {
                    g.setColour (Look::colour (theme, "ink-off"));
                    g.setFont (Look::font (theme, 13.0f));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x89\xa1"), area.removeFromLeft (18),
                                juce::Justification::centred);

                    g.setColour (Look::colour (theme, "ink-dim"));
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cross, juce::Justification::centred);
                }
                else
                {
                    area.removeFromLeft (18);
                }

                /*  The picked plugin - the one Preset file... and Restart act
                    on - marked with a shape as well as the shade. */
                const auto mark = area.removeFromLeft (markWidth).removeFromTop (height / 2).withTrimmedTop (4);

                g.setColour (Look::colour (theme, "ink"));

                if (isPicked)
                {
                    g.setFont (Look::font (theme, 11.0f));
                    g.drawText (juce::String::fromUTF8 ("\xe2\x96\xb8"), mark, juce::Justification::centredLeft);
                }

                /*  TWO LINES, as a channel's row: the plugin above, and under it
                    the whole of what became of it - which, for one that failed,
                    is a sentence that would never fit beside its name. */
                g.setFont (Look::font (theme, 14.0f));
                g.drawText (juce::String (row + 1) + ". " + juce::String (entry.name),
                            area.removeFromTop (height / 2).withTrimmedTop (4), juce::Justification::centredLeft, true);
                area = area.withTrimmedBottom (4);

                /*  ON A SAMPLING CHANNEL its side comes first, a menu: printed
                    into the take, or heard as it loops (decision BZ). */
                if (const auto* channel = pickedChannel(); channel != nullptr && channel->samples())
                {
                    g.setFont (Look::font (theme, 12.0f));
                    g.setColour (Look::colour (theme, "ink"));
                    g.drawText (juce::String (entry.side == "before" ? "before the recorder" : "after the player")
                                  + (locked ? juce::String() : juce::String::fromUTF8 (" \xe2\x96\xbe")),
                                area.removeFromLeft (sideWidth), juce::Justification::centredLeft, true);
                }

                /*  The state is a WORD and the sentence follows it, as on the
                    Plugins tab: what somebody reads when a voice has gone silent. */
                juce::String words = entry.state;

                if (! entry.layout.empty())
                    words += ", " + juce::String (entry.layout);

                if (entry.latencySamples > 0)
                    words += ", " + juce::String (entry.latencySamples) + " samples late";

                if (! entry.preset.empty())
                    words += ", preset " + juce::String (entry.preset);

                if (! entry.problem.empty())
                    words += " - " + juce::String (entry.problem);

                //  And one that is not keeping up, or was (namespace draft 139, BHE).
                if (! entry.late.empty())
                    words += " - " + juce::String (entry.late);
                else if (entry.lateBlocks > 0)
                    words += " - " + juce::String (model::lateSoFar (entry.lateBlocks));

                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, entry.state == "failed" || entry.state == "missing" || ! entry.late.empty()
                                                    ? "ink" : "ink-dim"));
                g.drawText (words, area, juce::Justification::centredLeft, true);
            }

            static int widthOf (const juce::MouseEvent& event, const juce::ListBox& list)
            {
                return event.eventComponent != nullptr ? event.eventComponent->getWidth() : list.getWidth();
            }

            void clicked (Which which, int row, const juce::MouseEvent& event)
            {
                if (row < 0 || row >= rowsIn (which))
                    return;

                if (which == Which::channels)
                {
                    const auto& channel = rack.channels[static_cast<std::size_t> (row)];
                    const auto cells = channelCells (widthOf (event, channelList), channelList.getRowHeight());

                    if (! locked && send && event.x >= cells.cross.getX())
                    {
                        send (gesture::deleteObject (channel.id));
                        return;
                    }

                    if (channel.id != pickedChannelId)
                    {
                        pickedChannelId = channel.id;
                        pickedPluginId.clear();
                        said.setText (footWords (channel), juce::dontSendNotification);
                        chainHeading.setText (juce::String (channel.name) + "'s chain, in the order it processes",
                                              juce::dontSendNotification);
                        chainList.updateContent();
                    }

                    if (! locked && cells.channelClass.contains (event.x, event.y))
                        chooseClass (channel);
                    else if (! locked && ! channel.aux && cells.take.contains (event.x, event.y))
                        chooseTake (channel);

                    updateButtons();
                    channelList.repaint();
                    chainList.repaint();
                    return;
                }

                const auto& entry = pickedChannel()->chain[static_cast<std::size_t> (row)];

                if (! locked && send && event.x >= widthOf (event, chainList) - 8 - crossWidth)
                {
                    send (gesture::deleteObject (entry.id));
                    return;
                }

                pickedPluginId = entry.id;

                if (! locked && pickedChannel()->samples()
                      && sideCell (widthOf (event, chainList), chainList.getRowHeight()).contains (event.x, event.y))
                    chooseSide (entry);

                updateButtons();
                chainList.repaint();
            }

            void doubleClicked (Which which, int row, const juce::MouseEvent& event)
            {
                if (which != Which::channels || locked || row < 0 || row >= rowsIn (which))
                    return;

                const auto cells = channelCells (widthOf (event, channelList), channelList.getRowHeight());

                if (! cells.name.contains (event.x, event.y))
                    return;

                auto place = channelList.getRowPosition (row, true);
                place.translate (channelList.getX(), channelList.getY());

                editingId = rack.channels[static_cast<std::size_t> (row)].id;

                nameEditor.setBounds (cells.name.translated (place.getX(), place.getY()));
                nameEditor.setText (juce::String (rack.channels[static_cast<std::size_t> (row)].name),
                                    juce::dontSendNotification);
                nameEditor.setVisible (true);
                nameEditor.showEditor();
            }

            void commitName()
            {
                const auto typed = nameEditor.getText().trim().toStdString();
                const auto id = editingId;

                editingId.clear();
                nameEditor.setVisible (false);

                if (id.empty() || typed.empty() || nameEditor.untouched() || ! send)
                    return;

                send (gesture::setNode ("/godot/slot/" + id + "/name", typed));
            }

            void commitBudget()
            {
                if (locked || ! send)
                    return;

                /*  A COMMA IS A DECIMAL POINT HERE: somebody in a French booth
                    types 2,5 - and the engine reads its own text, never the
                    locale's, so the comma becomes the point it means. */
                const auto typed = budget.getText().trim().replaceCharacter (',', '.').toStdString();

                if (typed.empty() || std::abs (osc::parseDouble (typed).value_or (-1.0) - rack.budgetMs) < 1.0e-9)
                    return;

                send (gesture::setNode ("/godot/audio/rackBudget", typed));
            }

            void chooseClass (const model::RackChannelRow& channel)
            {
                juce::PopupMenu menu;
                const std::pair<const char*, const char*> classes[] = {
                    { "mono", "Mono - mono in, mono out" },
                    { "monoToStereo", "Mono to stereo - mono in, stereo out" },
                    { "stereo", "Stereo - stereo in, stereo out" } };

                for (int at = 0; at < 3; ++at)
                    menu.addItem (at + 1, classes[at].second, true, channel.channelClass == classes[at].first);

                menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                    [safe = juce::Component::SafePointer<RackPage> (this), id = channel.id,
                                     was = channel.channelClass] (int chosen)
                                    {
                                        const char* words[] = { "", "mono", "monoToStereo", "stereo" };

                                        if (safe == nullptr || chosen <= 0 || chosen > 3 || ! safe->send
                                              || was == words[chosen])
                                            return;

                                        safe->send (gesture::setNode ("/godot/slot/" + id + "/class", words[chosen]));
                                    });
            }

            /*  THE RECORDER'S MENU (Phase 9c, namespace draft §19.2): none, or
                the longest take it records, and how many layers it keeps on
                top. Both are memory the graph sets aside at Load now. */
            void chooseTake (const model::RackChannelRow& channel)
            {
                static constexpr double lengths[] = { 0.0, 10.0, 30.0, 60.0, 120.0, 300.0, 600.0 };
                static constexpr int layerCounts[] = { 1, 2, 4, 8, 16 };

                juce::PopupMenu menu;
                auto offered = false;

                for (int at = 0; at < 7; ++at)
                {
                    const auto ticked = std::abs (channel.takeSeconds - lengths[at]) < 1.0e-9;
                    offered = offered || ticked;
                    menu.addItem (at + 1, at == 0 ? juce::String ("No recorder")
                                                  : "Records up to " + juce::String (model::secondsWords (lengths[at])),
                                  true, ticked);
                }

                /*  ANY LENGTH, TYPED (namespace draft §105, AZP): one that is
                    none of the menu's is shown ticked under them. */
                if (! offered && channel.samples())
                    menu.addItem (9, "Records up to " + juce::String (model::secondsWords (channel.takeSeconds)),
                                  true, true);

                menu.addItem (8, "Type a length...");

                juce::PopupMenu layers;

                for (int at = 0; at < 5; ++at)
                    layers.addItem (100 + at, juce::String (layerCounts[at]) + (layerCounts[at] == 1 ? " layer" : " layers"),
                                    true, channel.layers == layerCounts[at]);

                menu.addSeparator();
                menu.addSubMenu ("Layers on top of the take", layers, channel.samples());

                menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                    [safe = juce::Component::SafePointer<RackPage> (this), id = channel.id] (int chosen)
                                    {
                                        if (safe == nullptr || chosen <= 0 || ! safe->send)
                                            return;

                                        if (chosen == 8)
                                            safe->askTakeLength (id);
                                        else if (chosen >= 100 && chosen < 105)
                                            safe->send (gesture::setNode ("/godot/slot/" + id + "/layers",
                                                                          std::to_string (layerCounts[chosen - 100])));
                                        else if (chosen <= 7)
                                            safe->send (gesture::setNode ("/godot/slot/" + id + "/takeSeconds",
                                                                          std::to_string (std::llround (lengths[chosen - 1]))));
                                    });
            }

            /*  THE LONGEST TAKE, TYPED (namespace draft §105, AZP): minutes, or
                with a unit or as a clock (model::parseTakeLength), up to a day;
                what it costs is said on the Rack tab's foot as before, and the
                engine sets aside no more than half this computer (AZX). */
            void askTakeLength (const std::string& channelId)
            {
                auto* ask = new juce::AlertWindow ("The longest take",
                                                   "In minutes - or 90 s, 2 h, 1:30:00. What it costs in memory"
                                                   " is said under the list, and set aside at Load now.",
                                                   juce::MessageBoxIconType::NoIcon);
                ask->addTextEditor ("length", {}, "Records up to");
                ask->addButton ("Set", 1, juce::KeyPress (juce::KeyPress::returnKey));
                ask->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));

                ask->enterModalState (true, juce::ModalCallbackFunction::create (
                    [ask, channelId, safe = juce::Component::SafePointer<RackPage> (this)] (int result)
                    {
                        if (safe == nullptr || result != 1 || ! safe->send)
                            return;

                        const auto typed = ask->getTextEditorContents ("length").toStdString();

                        if (const auto seconds = model::parseTakeLength (typed))
                            safe->send (gesture::setNode ("/godot/slot/" + channelId + "/takeSeconds",
                                                          osc::formatDouble (*seconds)));
                        else
                            juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon, "Not set",
                                                                    "\"" + juce::String (typed) + "\" is no length up to a day"
                                                                    " - minutes, or 90 s, 2 h, 1:30:00");
                    }), true);
            }

            /*  A PLUGIN'S SIDE (decision BZ): printed into the take, or heard as
                it loops and changed without recording again. */
            void chooseSide (const model::PluginRow& entry)
            {
                juce::PopupMenu menu;
                menu.addItem (1, "Before the recorder - printed into the take", true, entry.side == "before");
                menu.addItem (2, "After the player - heard as it loops", true, entry.side != "before");

                menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition(),
                                    [safe = juce::Component::SafePointer<RackPage> (this), id = entry.id,
                                     was = entry.side] (int chosen)
                                    {
                                        if (safe == nullptr || chosen <= 0 || ! safe->send)
                                            return;

                                        const std::string side = chosen == 1 ? "before" : "after";

                                        if (side != was)
                                            safe->send (gesture::setNode ("/godot/plugin/" + id + "/side", side));
                                    });
            }

            /*  THIS MACHINE'S PLUGINS, as a menu under the button: the scan's
                list, which the Plugins tab keeps. A long list is grouped by
                maker, which is how somebody looks for one. */
            void choosePlugin()
            {
                const auto* channel = pickedChannel();

                if (channel == nullptr || locked || ! send)
                    return;

                juce::PopupMenu menu;

                if (known.empty())
                    menu.addItem (-1, "Nothing scanned yet: scan on the Plugins tab.", false);
                else if (known.size() <= 24)
                {
                    for (std::size_t at = 0; at < known.size(); ++at)
                        menu.addItem (static_cast<int> (at) + 1,
                                      juce::String (known[at].name) + "  (" + juce::String (known[at].format) + ")");
                }
                else
                {
                    std::map<std::string, juce::PopupMenu> makers;

                    for (std::size_t at = 0; at < known.size(); ++at)
                        makers[known[at].manufacturer.empty() ? std::string ("Unknown maker") : known[at].manufacturer]
                            .addItem (static_cast<int> (at) + 1,
                                      juce::String (known[at].name) + "  (" + juce::String (known[at].format) + ")");

                    for (auto& [maker, items] : makers)
                        menu.addSubMenu (juce::String (maker), items);
                }

                menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addPlugin),
                                    [safe = juce::Component::SafePointer<RackPage> (this), channelId = channel->id] (int chosen)
                                    {
                                        if (safe == nullptr || chosen <= 0 || ! safe->send
                                              || chosen > static_cast<int> (safe->known.size()))
                                            return;

                                        const auto& k = safe->known[static_cast<std::size_t> (chosen - 1)];
                                        safe->send (gesture::createChannelPlugin (channelId, k.name, k.identifier,
                                                                                  k.format, k.path));
                                    });
            }

            /*  THE CHOOSER IS A MEMBER because launchAsync returns at once; the
                answer copies the file into the bundle's plugins/ folder and
                names it on the row, as the Plugins tab does. */
            void choosePreset()
            {
                const auto at = pluginIndex (pickedPluginId);

                if (at < 0 || bundlePath.empty() || locked)
                    return;

                const auto entry = pickedChannel()->chain[static_cast<std::size_t> (at)];
                chooser = std::make_unique<juce::FileChooser> ("A preset for " + entry.name, juce::File(),
                                                               "*.vstpreset;*.preset;*");

                chooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                                      [safe = juce::Component::SafePointer<RackPage> (this), entry] (const juce::FileChooser& answered)
                                      {
                                          if (safe == nullptr)
                                              return;

                                          const auto file = answered.getResult();

                                          if (! file.existsAsFile())
                                              return;

                                          const auto folder = juce::File (juce::String (safe->bundlePath)).getChildFile ("plugins");
                                          folder.createDirectory();
                                          const auto copy = folder.getChildFile (file.getFileName());

                                          if (! audio::copyWhole (file, copy) || ! safe->send)
                                              return;

                                          safe->send (gesture::setNode ("/godot/plugin/" + entry.id + "/preset",
                                                                        file.getFileName().toStdString()));
                                      });
            }

            //==========================================================================
            /*  A CHAIN IS REORDERED BY DRAGGING, as the inputs are: the row's
                id, tagged so that nothing else dropped here is mistaken for it. */
            juce::var dragOf (Which which, const juce::SparseSet<int>& selected) const
            {
                if (which != Which::chain || locked || selected.isEmpty())
                    return {};

                const auto row = selected[0];

                if (row < 0 || row >= rowsIn (Which::chain))
                    return {};

                return juce::var ("plugin:" + juce::String (pickedChannel()->chain[static_cast<std::size_t> (row)].id));
            }

            bool isInterestedInDragSource (const SourceDetails& details) override
            {
                return ! locked && details.description.toString().startsWith ("plugin:");
            }

            void itemDragMove (const SourceDetails& details) override
            {
                const auto row = dropRowAt (details.localPosition);

                if (row != dropRow)
                {
                    dropRow = row;
                    repaint();
                }
            }

            void itemDragExit (const SourceDetails&) override
            {
                dropRow = -1;
                repaint();
            }

            void itemDropped (const SourceDetails& details) override
            {
                const auto row = dropRowAt (details.localPosition);
                const auto id = details.description.toString().fromFirstOccurrenceOf ("plugin:", false, false).toStdString();

                dropRow = -1;
                repaint();

                const auto from = pluginIndex (id);

                if (locked || ! send || from < 0 || row < 0)
                    return;

                /*  WHERE IT ENDS UP, counting the others: `object.move` within
                    one parent leaves the child at the index it is given. */
                const auto to = row > from ? row - 1 : row;

                if (to != from)
                    send (gesture::moveObject (id, pickedChannelId, to));
            }

            int dropRowAt (juce::Point<int> where) const
            {
                if (! chainList.getBounds().expanded (0, rowHeight / 2).contains (where))
                    return -1;

                const auto inList = where.y - chainList.getY() + chainList.getViewport()->getViewPositionY();
                const auto height = juce::jmax (1, chainList.getRowHeight());

                return juce::jlimit (0, rowsIn (Which::chain), (inList + height / 2) / height);
            }

            const model::Theme& theme;
            std::function<void (Event)> send;
            model::RackReading rack;
            std::vector<model::KnownPluginRow> known;
            std::string bundlePath;
            bool locked = false;
            bool changed = false;
            std::string busy;
            std::string pickedChannelId, pickedPluginId, editingId;
            int channelsWhenAdded = -1;
            int dropRow = -1;
            Lister channelLister, chainLister;
            juce::ListBox channelList, chainList;
            juce::Label channelHeading, chainHeading, budgetLabel, budgetUnit, said;
            typedBox::CellLabel nameEditor;
            juce::TextEditor budget;
            juce::TextButton addMono { "+ Mono" }, addWide { "+ Mono to stereo" }, addStereo { "+ Stereo" },
                             addMonoAux { "+ Mono aux" }, addStereoAux { "+ Stereo aux" },
                             addPlugin { "Add..." }, presetButton { "Preset file..." }, restartButton { "Restart" },
                             loadButton { "Load now" };
            std::unique_ptr<juce::FileChooser> chooser;
        };

        /*  GO AND ESC, THE WAY THIS SHOW WANTS THEM (author, 2026-09-28: "In
            the show settings, there should be a 'time between' Go's and a
            'Panic' fade duration that fades out all playing cues").

            THREE NUMBERS, EACH A `node.set` that lands at once and that Ctrl-Z
            takes back, like every row on the Outputs tab: they are the show's,
            saved with it, and nothing on this tab waits for Apply. Each says in
            a sentence what it does and what nought means, because a box that
            only reads "0.3" is one nobody dares touch in the middle of a tech.
            DOH!'S WINDOW SITS BETWEEN THE OTHER TWO (the author, 2026-09-30;
            PRD §3.32): how long after a GO it can still be taken back, the
            third level beside the other two. */
        /*  THE PICTURES' SIDE OF THE SHOW (Phase 8a, namespace draft 35, the
            author's words): the CANVASES cues are laid onto, and the OUTPUTS -
            displays on this machine - that show them, each through its own
            mapping. One tab for both (VB), canvases first: an output names a
            canvas, so the canvas is made first.

            EVERY CELL IS A `node.set` AND NOTHING IS APPLIED, as on the MIDI
            tab: a renamed canvas, a resized one, an output moved to another
            display, all land at once and are undoable; the renderer follows on
            the next tick. A display is named by the system's own name and
            remembered by the identifier this machine gave it (VL), which is
            cleared when the name is chosen again - the port's rule.

            CHOOSING THE DISPLAY THIS WINDOW IS ON ASKS FIRST: an output there
            covers Go.dot itself, GO button and all, until it is moved off. */
        class VideoPage final : public juce::Component
        {
        public:
            VideoPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch)),
                  canvasModel (*this), outputModel (*this), inputModel (*this), insertModel (*this)
            {
                for (auto* list : { &canvasList, &outputList, &inputList, &insertList })
                {
                    list->setRowHeight (34);
                    list->setOutlineThickness (0);
                    list->setColour (juce::ListBox::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                    addAndMakeVisible (*list);
                }

                canvasList.setModel (&canvasModel);
                outputList.setModel (&outputModel);
                inputList.setModel (&inputModel);
                insertList.setModel (&insertModel);

                addAndMakeVisible (addCanvas);
                addAndMakeVisible (addOutput);
                addAndMakeVisible (addInput);
                addAndMakeVisible (addInsert);

                /*  EVERY WALL AT ONCE (the author's round of 2026-11-23): each
                    output shows its own number in its own colour, so one press
                    says which projector is which. Tonight's, as each row's
                    Identify is, and so under the lock too. */
                addAndMakeVisible (identifyAll);
                identifyAll.setTooltip ("Shows every output's number, in its own colour and a thick frame, on its"
                                        " wall - the number of its row below. Press again to take them away."
                                        " Tonight's, never saved.");
                identifyAll.onClick = [this]
                {
                    if (! send || outputs.empty())
                        return;

                    const auto on = ! everyOutputIdentified();

                    for (const auto& entry : outputs)
                        if (entry.testPattern != on)
                            send (gesture::identifyVideoOutput (entry.id, on));
                };

                addInput.setTooltip ("A video input: a picture another program sends - over NDI, or on this machine"
                                     " over Spout or Syphon - which a capture cue shows.");
                addInsert.setTooltip ("A video insert: a cue's picture sent to another program and what comes back"
                                      " shown in its place. A cue switches it in, in the inspector.");

                addInput.onClick = [this]
                {
                    if (send)
                        send (gesture::createVideoInput (freeName (inputs, "Input"), model::pictureKindsHere().front()));
                };

                /*  AN INSERT BY KIND (namespace draft §47, AAK): the author, "make
                    incremental insert with the type (Syphon/Spout; NDI) and
                    leave it as is". Numbered by kind, both its names written
                    when it is made: what Go.dot sends as and what it expects
                    back - the names the other program is patched to once. */
                addInsert.onClick = [this]
                {
                    juce::PopupMenu menu;
                    const auto kinds = model::pictureKindsHere();

                    for (std::size_t at = 0; at < kinds.size(); ++at)
                        menu.addItem (static_cast<int> (at) + 1,
                                      juce::String (model::pictureKindWord (kinds[at])) + " insert");

                    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&addInsert),
                                        [safe = juce::Component::SafePointer<VideoPage> (this), kinds] (int chosen)
                                        {
                                            if (safe == nullptr || chosen <= 0 || safe->send == nullptr
                                                  || static_cast<std::size_t> (chosen) > kinds.size())
                                                return;

                                            const auto made = model::newInsertOf (safe->inserts,
                                                                                  kinds[static_cast<std::size_t> (chosen - 1)]);
                                            safe->send (gesture::createVideoInsert (made.name, made.kind,
                                                                                    made.sendName, made.returnSender));
                                        });
                };
                addCanvas.setTooltip ("A canvas: the flat picture video cues are laid onto, 1920 by 1080 until"
                                      " you say otherwise. Name it for where it is seen - Stage, Cyclo.");
                addOutput.setTooltip ("An output: a display on this machine - a projector, a monitor - showing"
                                      " one canvas. Several outputs may show the same canvas.");

                addCanvas.onClick = [this] { if (send) send (gesture::createCanvas (freeName (canvases, "Canvas"))); };
                addOutput.onClick = [this]
                {
                    if (send)
                        send (gesture::createVideoOutput (freeName (outputs, "Output"),
                                                          canvases.empty() ? std::string {} : canvases.front().id));
                };

                addChildComponent (cellEditor);
                cellEditor.setEditable (false, true, false);
                cellEditor.setColour (juce::Label::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                cellEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                cellEditor.onEditorHide = [this] { commitCell(); };

                /*  A save writes it and leaves it over the same cell (second reading
                    2026-12-28), what it wrote being what the cell was from then on. */
                cellEditor.stay = [this]
                {
                    return [this, address = editingAddress]
                    {
                        editingAddress = address;
                        editingWas = cellEditor.getText().trim().toStdString();
                    };
                };

                addChildComponent (chooser);
                chooser.onChange = [this] { commitChoice(); };

                addAndMakeVisible (summary);
                summary.setJustificationType (juce::Justification::topLeft);
            }

            void show (std::vector<model::CanvasRow> canvasRows, std::vector<model::VideoOutputRow> outputRows,
                       std::vector<std::string> displaysNow, std::string renderer, std::string rendererProblem,
                       bool editable, std::vector<std::pair<std::string, std::string>> dcaChoicesToShow,
                       std::vector<model::VideoInputRow> inputRows, std::vector<model::VideoInsertRow> insertRows,
                       std::vector<model::OfferedSender> offeredNow, model::CardsFound cardsNow = {},
                       std::vector<model::OutputRow> busesNow = {}, model::CapturesFound capturesNow = {})
            {
                /*  THE INPUTS AND INSERTS (namespace draft §44), drawn again each
                    pass: their states move while nothing about the show does. */
                inputs = std::move (inputRows);
                inserts = std::move (insertRows);
                offered = std::move (offeredNow);
                cards = std::move (cardsNow);
                buses = std::move (busesNow);
                captures = std::move (capturesNow);
                addInput.setVisible (editable);
                addInsert.setVisible (editable);
                inputList.updateContent();
                insertList.updateContent();
                inputList.repaint();
                insertList.repaint();

                const auto sameCanvases = canvasRows.size() == canvases.size()
                                            && dcaChoicesToShow == dcaChoices
                                            && std::equal (canvasRows.begin(), canvasRows.end(), canvases.begin(),
                                                           [] (const model::CanvasRow& a, const model::CanvasRow& b)
                                                           { return a.id == b.id && a.name == b.name && a.width == b.width
                                                                      && a.height == b.height && a.levelWord() == b.levelWord()
                                                                      && a.dca == b.dca && a.curveWord() == b.curveWord(); });

                dcaChoices = std::move (dcaChoicesToShow);

                const auto sameOutputs = outputRows.size() == outputs.size()
                                           && std::equal (outputRows.begin(), outputRows.end(), outputs.begin(),
                                                          [] (const model::VideoOutputRow& a, const model::VideoOutputRow& b)
                                                          { return a.id == b.id && a.name == b.name && a.canvas == b.canvas
                                                                     && a.display == b.display && a.enabled == b.enabled
                                                                     && a.bound == b.bound && a.problem == b.problem
                                                                     && a.testPattern == b.testPattern && a.grid == b.grid && a.zones == b.zones
                                                                     && a.kind == b.kind && a.sendName == b.sendName
                                                                     && std::abs (a.frameRate - b.frameRate) < 1e-9
                                                                     && a.card == b.card && a.cardName == b.cardName
                                                                     && a.videoMode == b.videoMode && a.key == b.key && a.sound == b.sound
                                                                     && std::abs (a.latencyMs - b.latencyMs) < 0.5
                                                                     && a.reference == b.reference; });

                const auto sameLock = locked == ! editable;

                canvases = std::move (canvasRows);
                outputs = std::move (outputRows);

                //  What the button would do, in words: all up, it takes them away.
                identifyAll.setButtonText (everyOutputIdentified() ? "Stop identifying" : "Identify all");
                identifyAll.setEnabled (! outputs.empty());

                /*  WITH THIS MACHINE'S OWN, as last looked for: the menu's
                    answer is a place in this list, so it is the same list on
                    every pass until the menu looks again. */
                /*  WHICH OUTPUTS LAND ON THE MAIN DISPLAY, the displays looked
                    for again only when the engine's list of them moves. */
                if (! displaysLooked || displaysNow != displaysFoundFor)
                {
                    displaysFoundFor = displaysNow;
                    lookAtDisplays();
                }

                {
                    auto onMainNow = model::outputsOnMainDisplay (outputs, displaysFound);
                    const auto sameNote = onMainNow.size() == onMainDisplay.size()
                                            && std::equal (onMainNow.begin(), onMainNow.end(), onMainDisplay.begin(),
                                                           [] (const model::VideoOutputRow& a, const model::VideoOutputRow& b)
                                                           { return a.id == b.id && a.name == b.name && a.enabled == b.enabled; });

                    if (! sameNote)
                    {
                        const auto hadNote = ! onMainDisplay.empty();
                        onMainDisplay = std::move (onMainNow);

                        if (hadNote != ! onMainDisplay.empty())
                            resized();

                        repaint();
                    }
                }

                displays = model::mergedDisplays (displaysNow, displaysHere);
                locked = ! editable;

                //  The note says whether the key works, which the lock decides.
                if (! sameLock && ! onMainDisplay.empty())
                    repaint (mainNote);

                addCanvas.setVisible (editable);
                addOutput.setVisible (editable);

                /*  THE RENDERER IN WORDS, and what this machine has: what
                    somebody looking at a black projector needs first. */
                juce::String said;

                if (renderer == "running")
                    said = "The renderer is running.";
                else if (renderer == "starting")
                    said = "The renderer is starting.";
                else if (renderer == "failed")
                    said = "The renderer stopped: " + juce::String (rendererProblem);
                else
                    said = outputs.empty() ? "No output yet: the renderer starts when the show has one switched on."
                                           : "The renderer is not running: every output is switched off.";

                said << "  " << (displays.empty() ? juce::String ("No display found yet.")
                                                  : juce::String (static_cast<int> (displays.size()))
                                                      + (displays.size() == 1 ? " display" : " displays")
                                                      + " on this machine.");

                summary.setText (said, juce::dontSendNotification);

                if (! sameCanvases)
                    canvasList.updateContent();

                if (! sameOutputs)
                    outputList.updateContent();

                if (! sameCanvases || ! sameLock)
                    canvasList.repaint();

                if (! sameOutputs || ! sameLock || ! sameCanvases)
                    outputList.repaint();
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);
                auto bar = area.removeFromTop (30);

                addCanvas.setBounds (bar.removeFromLeft (128).reduced (3, 0));
                addOutput.setBounds (bar.removeFromLeft (128).reduced (3, 0));
                addInput.setBounds (bar.removeFromLeft (128).reduced (3, 0));
                addInsert.setBounds (bar.removeFromLeft (128).reduced (3, 0));
                identifyAll.setBounds (bar.removeFromRight (150).reduced (3, 0));

                summary.setBounds (area.removeFromBottom (40));

                /*  FOUR LISTS, the outputs given the most: canvases, outputs,
                    then the pictures other programs send and the inserts. */
                const auto share = area.getHeight();
                area.removeFromTop (6);
                canvasHeading = area.removeFromTop (20);
                canvasList.setBounds (area.removeFromTop (juce::jmax (70, share / 5)));
                area.removeFromTop (8);
                outputHeading = area.removeFromTop (20);

                //  The main display's note, between the heading and its outputs, while there is one.
                mainNote = onMainDisplay.empty() ? juce::Rectangle<int>() : area.removeFromTop (46);

                if (! mainNote.isEmpty())
                    area.removeFromTop (4);

                outputList.setBounds (area.removeFromTop (juce::jmax (80, share * 3 / 10)));
                area.removeFromTop (8);
                inputHeading = area.removeFromTop (20);
                inputList.setBounds (area.removeFromTop (juce::jmax (70, share / 5)));
                area.removeFromTop (8);
                insertHeading = area.removeFromTop (20);
                insertList.setBounds (area);
            }

            void paint (juce::Graphics& g) override
            {
                g.setFont (Look::font (theme, 11.0f));
                g.setColour (Look::colour (theme, "ink-off"));

                const auto canvasCells = canvasCellsFor (canvasHeading.withWidth (canvasList.getWidth()));
                const char* canvasNames[] { "Canvas", "Width", "Height", "Level", "DCA" };

                for (auto at = 0; at < 5; ++at)
                    g.drawText (canvasNames[at], canvasCells[static_cast<std::size_t> (at)], juce::Justification::centredLeft);

                g.drawText ("Curve", canvasCells[6], juce::Justification::centredLeft);

                const auto outputCells = outputCellsFor (outputHeading.withWidth (outputList.getWidth()));
                const char* outputNames[] { "Output", "Shows", "Display", "On", "Identify", "State" };

                for (auto at = 0; at < 6; ++at)
                    g.drawText (outputNames[at], outputCells[static_cast<std::size_t> (at)], juce::Justification::centredLeft);

                g.drawText ("Warp, zones", outputCells[7], juce::Justification::centredLeft);
                g.drawText ("Grid", outputCells[8], juce::Justification::centredLeft);

                const auto inputCells = inputCellsFor (inputHeading.withWidth (inputList.getWidth()));
                const char* inputNames[] { "Input", "Kind", "Takes in from", "On", "Alpha", "If lost", "State" };

                for (auto at = 0; at < 7; ++at)
                    g.drawText (inputNames[at], inputCells[static_cast<std::size_t> (at)], juce::Justification::centredLeft);

                const auto insertCells = insertCellsFor (insertHeading.withWidth (insertList.getWidth()));
                const char* insertNames[] { "Insert", "Kind", "Go.dot sends as", "Takes back from", "State" };

                for (auto at = 0; at < 5; ++at)
                    g.drawText (insertNames[at], insertCells[static_cast<std::size_t> (at)], juce::Justification::centredLeft);

                /*  THE MAIN DISPLAY'S NOTE, meant to be seen: framed in the
                    standby's amber, a warning sign drawn beside it, and the
                    whole of it said in words (§4.8) - which outputs, what they
                    cover, the key that switches them. */
                if (! mainNote.isEmpty())
                {
                    const auto box = mainNote.toFloat().withWidth (static_cast<float> (outputList.getWidth()))
                                                       .withX (static_cast<float> (outputList.getX()));
                    const auto amber = Look::colour (theme, "standby");

                    g.setColour (Look::colour (theme, "panel-high"));
                    g.fillRoundedRectangle (box, 4.0f);
                    g.setColour (amber);
                    g.drawRoundedRectangle (box.reduced (1.0f), 4.0f, 2.0f);

                    auto inside = box.toNearestInt().reduced (10, 4);
                    const auto sign = inside.removeFromLeft (26).withSizeKeepingCentre (22, 20).toFloat();
                    inside.removeFromLeft (8);

                    juce::Path triangle;
                    triangle.addTriangle (sign.getCentreX(), sign.getY(), sign.getRight(), sign.getBottom(),
                                          sign.getX(), sign.getBottom());
                    g.fillPath (triangle);
                    g.setColour (Look::colour (theme, "ground"));
                    g.setFont (Look::font (theme, 13.0f).boldened());
                    g.drawText ("!", sign.withTrimmedTop (5.0f), juce::Justification::centred);

                    g.setColour (Look::colour (theme, "ink"));
                    g.setFont (Look::font (theme, 12.0f));
                    g.drawFittedText (mainNoteWords(), inside, juce::Justification::centredLeft, 2);
                }
            }

        private:
            /*  ONE CARVE PER LIST, for the painter and the click alike. */
            /*  THE CURVE (namespace draft §109, BBP) after the DCA it shapes, the
                seventh so the cells before it keep their numbers. */
            static std::array<juce::Rectangle<int>, 7> canvasCellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);
                const auto cross = area.removeFromRight (24);
                const auto curve = area.removeFromRight (70);
                const auto dca = area.removeFromRight (140);
                const auto level = area.removeFromRight (80);
                const auto height = area.removeFromRight (90);
                const auto width = area.removeFromRight (90);
                return { area, width, height, level, dca, cross, curve };
            }

            /*  GRID (§68, ANX) beside Identify, the eighth so the cells before
                it keep their numbers. */
            static std::array<juce::Rectangle<int>, 9> outputCellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);
                const auto cross = area.removeFromRight (24);
                const auto warp = area.removeFromRight (110);
                const auto state = area.removeFromRight (220);
                const auto grid = area.removeFromRight (56);
                const auto identify = area.removeFromRight (72);
                const auto on = area.removeFromRight (48);
                const auto display = area.removeFromRight (240);
                const auto shows = area.removeFromRight (180);
                return { area, shows, display, on, identify, state, cross, warp, grid };
            }

            /*  ALPHA (namespace draft 61, AKF): whether the program sends a
                meaningful one, which a capture of it then reads. LOST (§198,
                BYA): whether an NDI input that is lost keeps its last picture. */
            static std::array<juce::Rectangle<int>, 8> inputCellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);
                const auto cross = area.removeFromRight (24);
                const auto state = area.removeFromRight (260);
                const auto lost = area.removeFromRight (64);
                const auto alpha = area.removeFromRight (56);
                const auto on = area.removeFromRight (48);
                const auto sender = area.removeFromRight (260);
                const auto kind = area.removeFromRight (90);
                return { area, kind, sender, on, alpha, lost, state, cross };
            }

            static std::array<juce::Rectangle<int>, 6> insertCellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);
                const auto cross = area.removeFromRight (24);
                const auto state = area.removeFromRight (240);
                const auto back = area.removeFromRight (220);
                const auto sent = area.removeFromRight (200);
                const auto kind = area.removeFromRight (90);
                return { area, kind, sent, back, state, cross };
            }

            static int cellIndexAt (const juce::Rectangle<int>* cells, int count, int x)
            {
                for (auto at = 0; at < count; ++at)
                    if (x >= cells[at].getX() && x < cells[at].getRight())
                        return at;

                return -1;
            }

            //==============================================================================
            struct CanvasModel final : juce::ListBoxModel
            {
                explicit CanvasModel (VideoPage& pageToServe) : page (pageToServe) {}

                int getNumRows() override { return static_cast<int> (page.canvases.size()); }

                void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
                {
                    if (row < 0 || static_cast<std::size_t> (row) >= page.canvases.size())
                        return;

                    const auto& entry = page.canvases[static_cast<std::size_t> (row)];
                    const auto cells = canvasCellsFor ({ 0, 0, width, height });

                    g.setColour (Look::colour (page.theme, row % 2 == 0 ? "panel" : "panel-in"));
                    g.fillRect (0, 0, width, height - 1);

                    g.setFont (Look::font (page.theme, 13.0f));
                    g.setColour (Look::colour (page.theme, "ink"));
                    g.drawText (juce::String (entry.label()), cells[0], juce::Justification::centredLeft, true);

                    g.setFont (Look::font (page.theme, 12.0f));
                    g.setColour (Look::colour (page.theme, "ink-dim"));
                    g.drawText (juce::String (entry.width) + " px", cells[1], juce::Justification::centredLeft);
                    g.drawText (juce::String (entry.height) + " px", cells[2], juce::Justification::centredLeft);

                    /*  ITS LEVEL AND ITS DCA (namespace draft §38, WT), in words:
                        "no DCA" fainter than a DCA named, the word saying which. */
                    g.setColour (Look::colour (page.theme, entry.level < 100.0 ? "ink" : "ink-dim"));
                    g.drawText (juce::String (entry.levelWord()), cells[3], juce::Justification::centredLeft);

                    g.setColour (Look::colour (page.theme, entry.dca.empty() ? "ink-off" : "ink"));
                    g.drawText (page.dcaLabelOf (entry.dca), cells[4], juce::Justification::centredLeft, true);

                    //  Greyed with no DCA, which it would shape (§109, BBP).
                    g.setColour (Look::colour (page.theme, entry.dca.empty() ? "ink-off"
                                                           : entry.curveWord() != "0 %" ? "ink" : "ink-dim"));
                    g.drawText (juce::String (entry.curveWord()), cells[6], juce::Justification::centredLeft);

                    if (! page.locked)
                    {
                        g.setColour (Look::colour (page.theme, "ink-dim"));
                        g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[5], juce::Justification::centred);
                    }
                }

                void listBoxItemClicked (int row, const juce::MouseEvent& event) override
                {
                    if (page.locked || row < 0 || static_cast<std::size_t> (row) >= page.canvases.size() || ! page.send)
                        return;

                    const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                       : page.canvasList.getWidth();
                    const auto cells = canvasCellsFor ({ 0, 0, width, page.canvasList.getRowHeight() });
                    const auto& entry = page.canvases[static_cast<std::size_t> (row)];

                    switch (cellIndexAt (cells.data(), 7, event.x))
                    {
                        case 0: page.editCell (page.canvasList, row, cells[0], "/godot/canvas/" + entry.id + "/name", entry.name); return;
                        case 1: page.editCell (page.canvasList, row, cells[1], "/godot/canvas/" + entry.id + "/width", std::to_string (entry.width)); return;
                        case 2: page.editCell (page.canvasList, row, cells[2], "/godot/canvas/" + entry.id + "/height", std::to_string (entry.height)); return;
                        case 3: page.editCell (page.canvasList, row, cells[3], "/godot/canvas/" + entry.id + "/level",
                                               juce::String (entry.levelWord()).upToFirstOccurrenceOf (" ", false, false).toStdString());
                                return;
                        case 4: page.chooseDcaFor (entry.id, entry.dca); return;
                        case 5: page.send (gesture::deleteObject (entry.id)); return;
                        case 6: page.editCell (page.canvasList, row, cells[6], "/godot/canvas/" + entry.id + "/dcaCurve",
                                               juce::String (entry.curveWord()).upToFirstOccurrenceOf (" ", false, false).toStdString());
                                return;
                        default: return;
                    }
                }

                VideoPage& page;
            };

            struct OutputModel final : juce::ListBoxModel
            {
                explicit OutputModel (VideoPage& pageToServe) : page (pageToServe) {}

                int getNumRows() override { return static_cast<int> (page.outputs.size()); }

                void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
                {
                    if (row < 0 || static_cast<std::size_t> (row) >= page.outputs.size())
                        return;

                    const auto& entry = page.outputs[static_cast<std::size_t> (row)];
                    const auto cells = outputCellsFor ({ 0, 0, width, height });

                    g.setColour (Look::colour (page.theme, row % 2 == 0 ? "panel" : "panel-in"));
                    g.fillRect (0, 0, width, height - 1);

                    g.setFont (Look::font (page.theme, 13.0f));
                    g.setColour (Look::colour (page.theme, "ink"));
                    g.drawText (juce::String (entry.label()), cells[0], juce::Justification::centredLeft, true);

                    /*  A DASH AND NOT A BLANK for what nobody has chosen, as on
                        the MIDI tab. */
                    const auto dash = juce::String::fromUTF8 ("\xe2\x80\x93");

                    g.setFont (Look::font (page.theme, 12.0f));
                    g.setColour (Look::colour (page.theme, entry.canvas.empty() ? "ink-off" : "ink-dim"));
                    g.drawText (entry.canvas.empty() ? dash : juce::String (page.canvasLabel (entry.canvas)),
                                cells[1], juce::Justification::centredLeft, true);

                    /*  A SENDING OUTPUT (namespace draft §44, YA) says what it is
                        sent over, under which name, at what rate. */
                    /*  A CARD OUTPUT (§71) says its card, format, key and sound. */
                    if (entry.toCard())
                    {
                        g.setColour (Look::colour (page.theme, "ink-dim"));
                        g.drawText (juce::String::fromUTF8 (model::cardSummary (entry, page.cards, page.buses).c_str()),
                                    cells[2], juce::Justification::centredLeft, true);
                    }
                    else if (entry.sends())
                    {
                        g.setColour (Look::colour (page.theme, "ink-dim"));
                        g.drawText (juce::String (model::pictureKindWord (entry.kind)) + juce::String::fromUTF8 ("  \xc2\xb7  ")
                                      + juce::String (model::sentAs (entry))
                                      + juce::String::fromUTF8 ("  \xc2\xb7  ") + juce::String (entry.frameRate, 0) + " fps",
                                    cells[2], juce::Justification::centredLeft, true);
                    }
                    else
                    {
                        /*  ON THE MAIN DISPLAY, said on its row too (2026-12-17),
                            as the note above the list says it. */
                        const auto onMain = std::any_of (page.onMainDisplay.begin(), page.onMainDisplay.end(),
                                                         [&entry] (const model::VideoOutputRow& o) { return o.id == entry.id; });

                        g.setColour (Look::colour (page.theme, entry.display.empty() ? "ink-off" : onMain ? "ink" : "ink-dim"));
                        g.drawText (entry.display.empty() ? dash
                                                          : juce::String (entry.display)
                                                              + (onMain ? juce::String::fromUTF8 ("  \xc2\xb7  main display")
                                                                        : juce::String()),
                                    cells[2], juce::Justification::centredLeft, true);
                    }

                    g.setColour (Look::colour (page.theme, entry.enabled ? "ink" : "ink-off"));
                    g.drawText (entry.enabled ? "ON" : "OFF", cells[3], juce::Justification::centredLeft);

                    /*  IDENTIFY: the number that wall shows - its row's, from
                        one - and whether it is up, in words; while it is, a
                        swatch of the frame's colour beside them, never the
                        colour alone (§4.8). Tonight's, and never locked. */
                    {
                        auto cell = cells[4];

                        if (entry.testPattern)
                        {
                            float rgb[3] {};
                            video::identifyColour (row + 1, rgb);
                            const auto swatch = cell.removeFromLeft (12).withSizeKeepingCentre (10, 10);
                            g.setColour (juce::Colour::fromFloatRGBA (rgb[0], rgb[1], rgb[2], 1.0f));
                            g.fillRect (swatch);
                            cell.removeFromLeft (4);
                        }

                        g.setColour (Look::colour (page.theme, entry.testPattern ? "ink" : "ink-off"));
                        g.drawText (juce::String (row + 1) + (entry.testPattern ? "  ON" : "  OFF"), cell,
                                    juce::Justification::centredLeft);
                    }

                    //  GRID (§68, ANX): the alignment grid on that wall, in words, as Identify is.
                    g.setColour (Look::colour (page.theme, entry.grid ? "ink" : "ink-off"));
                    g.drawText (entry.grid ? "ON" : "OFF", cells[8], juce::Justification::centredLeft);

                    /*  THE STATE IN WORDS, never a colour alone (§4.8): showing,
                        or why not. */
                    const auto showing = entry.bound && entry.problem.empty();

                    /*  A card says how long it holds a frame and its reference,
                        when it has one (§71.3). */
                    auto shown = juce::String ("showing");

                    if (entry.toCard())
                        shown = "sending, " + juce::String (entry.latencyMs, 0) + " ms"
                              + (entry.reference == "none" ? juce::String() : ", reference " + juce::String (entry.reference));

                    g.setColour (Look::colour (page.theme, showing || ! entry.enabled ? "ink-dim" : "failed"));
                    g.drawText (showing ? shown
                                        : juce::String (entry.problem.empty() ? std::string ("not showing")
                                                        : entry.bound         ? "showing - " + entry.problem
                                                                              : entry.problem),
                                cells[5], juce::Justification::centredLeft, true);

                    if (! page.locked)
                    {
                        g.setColour (Look::colour (page.theme, "ink-dim"));
                        g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[6], juce::Justification::centred);
                    }

                    /*  ITS WARPS (namespace draft 40, WY): a door to the editor,
                        saying how many zones lie over its own canvas. Open under
                        the lock too, to look; it refuses changes there. */
                    g.setColour (Look::colour (page.theme, "ink"));
                    g.drawText (entry.zones == 0 ? juce::String ("Warp...")
                                                 : "Warp... + " + juce::String (entry.zones) + (entry.zones == 1 ? " zone" : " zones"),
                                cells[7], juce::Justification::centredLeft, true);
                }

                void listBoxItemClicked (int row, const juce::MouseEvent& event) override
                {
                    if (row < 0 || static_cast<std::size_t> (row) >= page.outputs.size() || ! page.send)
                        return;

                    const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                       : page.outputList.getWidth();
                    const auto cells = outputCellsFor ({ 0, 0, width, page.outputList.getRowHeight() });
                    const auto& entry = page.outputs[static_cast<std::size_t> (row)];
                    const auto base = "/godot/videoOutput/" + entry.id + "/";
                    const auto cell = cellIndexAt (cells.data(), 9, event.x);

                    if (cell == 7)
                    {
                        page.openWarps (entry.id);
                        return;
                    }

                    /*  IDENTIFY IS TONIGHT'S, and is answered under the lock
                        too: finding a projector is not editing the show. */
                    if (cell == 4)
                    {
                        page.send (gesture::identifyVideoOutput (entry.id, ! entry.testPattern));
                        return;
                    }

                    //  And the grid that sets the geometry, the same way (§68, ANX).
                    if (cell == 8)
                    {
                        page.send (gesture::gridVideoOutput (entry.id, ! entry.grid));
                        return;
                    }

                    if (page.locked)
                        return;

                    switch (cell)
                    {
                        case 0: page.editCell (page.outputList, row, cells[0], base + "name", entry.name); return;
                        case 1: page.chooseCanvas (row, cells[1]); return;
                        case 2: page.chooseWhere (row, cells[2]); return;
                        case 3: page.send (gesture::setNode (base + "enabled", entry.enabled ? "false" : "true")); return;
                        case 6: page.send (gesture::deleteObject (entry.id)); return;
                        default: return;
                    }
                }

                VideoPage& page;
            };

            /*  A VIDEO INPUT'S ROW (namespace draft §44, YB): its name, its kind,
                the sender it takes in - picked from what other programs offer
                now - whether it is taken in, and how it is going, in words. */
            struct InputModel final : juce::ListBoxModel
            {
                explicit InputModel (VideoPage& pageToServe) : page (pageToServe) {}

                int getNumRows() override { return static_cast<int> (page.inputs.size()); }

                void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
                {
                    if (row < 0 || static_cast<std::size_t> (row) >= page.inputs.size())
                        return;

                    const auto& entry = page.inputs[static_cast<std::size_t> (row)];
                    const auto cells = inputCellsFor ({ 0, 0, width, height });
                    const auto dash = juce::String::fromUTF8 ("\xe2\x80\x93");

                    g.setColour (Look::colour (page.theme, row % 2 == 0 ? "panel" : "panel-in"));
                    g.fillRect (0, 0, width, height - 1);

                    g.setFont (Look::font (page.theme, 13.0f));
                    g.setColour (Look::colour (page.theme, "ink"));
                    g.drawText (juce::String (entry.label()), cells[0], juce::Justification::centredLeft, true);

                    g.setFont (Look::font (page.theme, 12.0f));
                    g.setColour (Look::colour (page.theme, "ink-dim"));
                    g.drawText (juce::String (model::pictureKindWord (entry.kind)), cells[1], juce::Justification::centredLeft);

                    //  A capture input names its device with its maker, and its format unless Automatic (§72, APR).
                    auto sender = juce::String (entry.sender);

                    if (entry.kind == "device" && ! entry.sender.empty())
                        sender = juce::String::fromUTF8 (model::captureSummary (entry, page.captures).c_str());

                    g.setColour (Look::colour (page.theme, entry.sender.empty() ? "ink-off" : "ink-dim"));
                    g.drawText (entry.sender.empty() ? dash : sender, cells[2], juce::Justification::centredLeft, true);

                    g.setColour (Look::colour (page.theme, entry.enabled ? "ink" : "ink-off"));
                    g.drawText (entry.enabled ? "ON" : "OFF", cells[3], juce::Justification::centredLeft);

                    g.setColour (Look::colour (page.theme, entry.alpha ? "ink" : "ink-off"));
                    g.drawText (entry.alpha ? "SENT" : "NONE", cells[4], juce::Justification::centredLeft);

                    /*  AN NDI INPUT THAT IS LOST (§198, BYA): its last picture kept,
                        or black. The other kinds go black, and have no choice. */
                    const auto chooses = entry.kind == "ndi";
                    g.setColour (Look::colour (page.theme, chooses ? "ink" : "ink-off"));
                    g.drawText (chooses ? juce::String (entry.holdLast ? "KEEP" : "BLACK") : dash, cells[5],
                                juce::Justification::centredLeft);

                    //  In words, never a colour alone (§4.8).
                    const auto arriving = entry.connected && entry.problem.empty();
                    g.setColour (Look::colour (page.theme, arriving || ! entry.enabled ? "ink-dim" : "failed"));
                    g.drawText (arriving ? juce::String (entry.width) + juce::String::fromUTF8 (" \xc3\x97 ") + juce::String (entry.height)
                                             + ", " + juce::String (entry.frameRate, 0) + " a second"
                                             + (entry.format.empty() ? juce::String() : ", " + juce::String (entry.format))
                                         : juce::String (entry.problem.empty() ? std::string ("nothing arriving") : entry.problem),
                                cells[6], juce::Justification::centredLeft, true);

                    if (! page.locked)
                    {
                        g.setColour (Look::colour (page.theme, "ink-dim"));
                        g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[7], juce::Justification::centred);
                    }
                }

                void listBoxItemClicked (int row, const juce::MouseEvent& event) override
                {
                    if (page.locked || row < 0 || static_cast<std::size_t> (row) >= page.inputs.size() || ! page.send)
                        return;

                    const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                       : page.inputList.getWidth();
                    const auto cells = inputCellsFor ({ 0, 0, width, page.inputList.getRowHeight() });
                    const auto& entry = page.inputs[static_cast<std::size_t> (row)];
                    const auto base = "/godot/videoInput/" + entry.id + "/";

                    switch (cellIndexAt (cells.data(), 8, event.x))
                    {
                        case 0: page.editCell (page.inputList, row, cells[0], base + "name", entry.name); return;
                        case 1: page.chooseKind (base + "kind", entry.kind, model::inputKindsHere (page.captures)); return;
                        case 2:
                            if (entry.kind == "device")
                                page.chooseCapture (base, entry);
                            else
                                page.chooseSender (page.inputList, row, cells[2], base + "sender", entry.kind, entry.sender);

                            return;
                        case 3: page.send (gesture::setNode (base + "enabled", entry.enabled ? "false" : "true")); return;
                        case 4: page.send (gesture::setNode (base + "alpha", entry.alpha ? "false" : "true")); return;
                        case 5:
                            if (entry.kind == "ndi")
                                page.send (gesture::setNode (base + "holdLast", entry.holdLast ? "false" : "true"));

                            return;
                        case 7: page.send (gesture::deleteObject (entry.id)); return;
                        default: return;
                    }
                }

                VideoPage& page;
            };

            /*  A VIDEO INSERT'S ROW (§44, YE): its name, its kind, the name the
                cue's picture is sent under, the sender it comes back from, and
                how the round trip goes. */
            struct InsertModel final : juce::ListBoxModel
            {
                explicit InsertModel (VideoPage& pageToServe) : page (pageToServe) {}

                int getNumRows() override { return static_cast<int> (page.inserts.size()); }

                void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
                {
                    if (row < 0 || static_cast<std::size_t> (row) >= page.inserts.size())
                        return;

                    const auto& entry = page.inserts[static_cast<std::size_t> (row)];
                    const auto cells = insertCellsFor ({ 0, 0, width, height });
                    const auto dash = juce::String::fromUTF8 ("\xe2\x80\x93");

                    g.setColour (Look::colour (page.theme, row % 2 == 0 ? "panel" : "panel-in"));
                    g.fillRect (0, 0, width, height - 1);

                    g.setFont (Look::font (page.theme, 13.0f));
                    g.setColour (Look::colour (page.theme, "ink"));
                    g.drawText (juce::String (entry.label()), cells[0], juce::Justification::centredLeft, true);

                    g.setFont (Look::font (page.theme, 12.0f));
                    g.setColour (Look::colour (page.theme, "ink-dim"));
                    g.drawText (juce::String (model::pictureKindWord (entry.kind)), cells[1], juce::Justification::centredLeft);
                    g.drawText (juce::String (model::sentAs (entry)), cells[2], juce::Justification::centredLeft, true);

                    g.setColour (Look::colour (page.theme, entry.returnSender.empty() ? "ink-off" : "ink-dim"));
                    g.drawText (entry.returnSender.empty() ? dash : juce::String (entry.returnSender),
                                cells[3], juce::Justification::centredLeft, true);

                    const auto backNow = entry.connected && entry.problem.empty();
                    g.setColour (Look::colour (page.theme, backNow ? "ink-dim" : "failed"));
                    g.drawText (backNow ? "back " + juce::String (entry.frameRate, 0) + " a second, "
                                            + juce::String (entry.returnAge * 1000.0, 0) + " ms ago"
                                        : juce::String (entry.problem.empty() ? std::string ("nothing coming back") : entry.problem),
                                cells[4], juce::Justification::centredLeft, true);

                    if (! page.locked)
                    {
                        g.setColour (Look::colour (page.theme, "ink-dim"));
                        g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[5], juce::Justification::centred);
                    }
                }

                void listBoxItemClicked (int row, const juce::MouseEvent& event) override
                {
                    if (page.locked || row < 0 || static_cast<std::size_t> (row) >= page.inserts.size() || ! page.send)
                        return;

                    const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                       : page.insertList.getWidth();
                    const auto cells = insertCellsFor ({ 0, 0, width, page.insertList.getRowHeight() });
                    const auto& entry = page.inserts[static_cast<std::size_t> (row)];
                    const auto base = "/godot/videoInsert/" + entry.id + "/";

                    switch (cellIndexAt (cells.data(), 6, event.x))
                    {
                        case 0: page.editCell (page.insertList, row, cells[0], base + "name", entry.name); return;
                        case 1: page.chooseKind (base + "kind", entry.kind, model::pictureKindsHere()); return;
                        case 2: page.editCell (page.insertList, row, cells[2], base + "sendName", entry.sendName); return;
                        case 3: page.chooseSender (page.insertList, row, cells[3], base + "returnSender", entry.kind, entry.returnSender); return;
                        case 5: page.send (gesture::deleteObject (entry.id)); return;
                        default: return;
                    }
                }

                VideoPage& page;
            };

            /*  A KIND FROM A MENU of what this system has (§44): NDI everywhere,
                Spout on Windows, Syphon on the Mac. */
            void chooseKind (const std::string& address, const std::string& current, const std::vector<std::string>& kinds)
            {
                juce::PopupMenu menu;

                for (std::size_t at = 0; at < kinds.size(); ++at)
                    menu.addItem (static_cast<int> (at) + 1, juce::String (model::pictureKindWord (kinds[at])), true,
                                  kinds[at] == current);

                menu.showMenuAsync (juce::PopupMenu::Options(),
                                    [safe = juce::Component::SafePointer<VideoPage> (this), address, kinds] (int chosen)
                                    {
                                        if (safe != nullptr && chosen > 0 && safe->send != nullptr)
                                            safe->send (gesture::setNode (address, kinds[static_cast<std::size_t> (chosen - 1)]));
                                    });
            }

            /*  A SENDER FROM A MENU of what other programs offer now over that
                kind (§44, YB), or a name typed - one not sending yet. */
            void chooseSender (juce::ListBox& list, int row, juce::Rectangle<int> cell, const std::string& address,
                               const std::string& kind, const std::string& current)
            {
                std::vector<std::string> names;

                /*  NEVER GO.DOT'S OWN (§47, AAK): an insert taking back what an
                    output or an insert of this show sends is a loop. */
                const auto own = model::ownSendNames (outputs, inserts);

                for (const auto& one : offered)
                    if (one.kind == kind && std::find (own.begin(), own.end(), one.name) == own.end())
                        names.push_back (one.name);

                juce::PopupMenu menu;
                menu.addItem (1, "(none)", true, current.empty());

                if (names.empty())
                    menu.addItem (2, "nothing is sending over " + juce::String (model::pictureKindWord (kind)) + " now", false);

                for (std::size_t at = 0; at < names.size(); ++at)
                    menu.addItem (static_cast<int> (at) + 10, juce::String (names[at]), true, names[at] == current);

                menu.addSeparator();
                menu.addItem (3, "Type a name...");

                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                menu.showMenuAsync (juce::PopupMenu::Options(),
                                    [safe = juce::Component::SafePointer<VideoPage> (this), address, names, current,
                                     listPointer = &list, row, cell] (int chosen)
                                    {
                                        if (safe == nullptr || chosen <= 0 || safe->send == nullptr)
                                            return;

                                        if (chosen == 1)
                                            safe->send (gesture::setNode (address, {}));
                                        else if (chosen == 3)
                                            safe->editCell (*listPointer, row, cell, address, current);
                                        else if (chosen >= 10 && static_cast<std::size_t> (chosen - 10) < names.size())
                                            safe->send (gesture::setNode (address, names[static_cast<std::size_t> (chosen - 10)]));
                                    });
            }

            /*  WHAT A VIDEO CAPTURE INPUT TAKES IN (namespace draft §71 APM, §72
                APR): a card's input or a camera, each named with its maker, and
                the format - Automatic (found by a card, chosen for a camera) or
                one it takes in. A camera's formats are known once it has been
                opened; why a card is missing - Desktop Video not installed - is
                said under them. */
            void chooseCapture (const std::string& base, const model::VideoInputRow& entry)
            {
                std::vector<std::pair<std::string, std::string>> taking;

                for (const auto& device : captures.devices)
                    taking.push_back ({ device.id, device.shown() });

                const auto* current = captures.device (entry.sender);
                std::vector<std::string> formats { "auto" };

                if (current != nullptr)
                    formats.insert (formats.end(), current->formats.begin(), current->formats.end());

                juce::PopupMenu menu;
                menu.addItem (1, "(none)", true, entry.sender.empty());

                for (std::size_t at = 0; at < taking.size(); ++at)
                    menu.addItem (static_cast<int> (at) + 10, juce::String::fromUTF8 (taking[at].second.c_str()), true,
                                  taking[at].first == entry.sender);

                if (taking.empty())
                    menu.addItem (2, "nothing brings a picture in here", false);

                if (! cards.problem.empty())
                    menu.addItem (3, juce::String::fromUTF8 (cards.problem.c_str()), false);

                juce::PopupMenu format;

                for (std::size_t at = 0; at < formats.size(); ++at)
                    format.addItem (static_cast<int> (at) + 300, at == 0 ? juce::String ("Automatic") : juce::String (formats[at]),
                                    true, formats[at] == entry.videoMode);

                if (current != nullptr && current->maker == "camera" && current->formats.empty())
                    format.addItem (4, "its formats are listed once it has been opened", false);

                menu.addSeparator();
                menu.addSubMenu ("Format", format);

                menu.showMenuAsync (juce::PopupMenu::Options(),
                                    [safe = juce::Component::SafePointer<VideoPage> (this), base, taking, formats] (int chosen)
                                    {
                                        if (safe == nullptr || chosen <= 0 || safe->send == nullptr)
                                            return;

                                        if (chosen == 1)
                                            safe->send (gesture::setNode (base + "sender", {}));
                                        else if (chosen >= 300 && static_cast<std::size_t> (chosen - 300) < formats.size())
                                            safe->send (gesture::setNode (base + "videoMode", formats[static_cast<std::size_t> (chosen - 300)]));
                                        else if (chosen >= 10 && static_cast<std::size_t> (chosen - 10) < taking.size())
                                            safe->send (gesture::setNode (base + "sender", taking[static_cast<std::size_t> (chosen - 10)].first));
                                    });
            }

            /*  WHERE AN OUTPUT'S PICTURE GOES (§44, YA): one of this machine's
                displays, or sent over a kind this system has - and, sent, the
                name it goes under and its rate. */
            void chooseWhere (int row, juce::Rectangle<int> cell)
            {
                /*  THE DISPLAYS LOOKED FOR AGAIN AS THE MENU OPENS (author,
                    2026-10-15): asked of the lister the renderer uses, here, in
                    this process - a screen plugged in a moment ago is offered
                    whether or not the renderer is running to see it. */
                displaysHere.clear();
                lookAtDisplays();

                for (const auto& display : displaysFound)
                    displaysHere.push_back (display.name);

                displays = model::mergedDisplays (displays, displaysHere);

                const auto entry = outputs[static_cast<std::size_t> (row)];
                const auto base = "/godot/videoOutput/" + entry.id + "/";
                const auto kinds = model::pictureKindsHere();

                juce::PopupMenu menu;
                menu.addSectionHeader ("Shown on a display");
                menu.addItem (1, "(none)", true, ! entry.sends() && entry.display.empty());

                for (std::size_t at = 0; at < displays.size(); ++at)
                    menu.addItem (static_cast<int> (at) + 100, juce::String (displays[at]), true,
                                  ! entry.sends() && displays[at] == entry.display);

                /*  A DISPLAY THE SHOW NAMES AND THIS MACHINE LACKS stays in the
                    menu, marked, as a MIDI device does: the show travelled. */
                if (! entry.display.empty() && std::find (displays.begin(), displays.end(), entry.display) == displays.end())
                    menu.addItem (99, juce::String (entry.display) + "  (not on this machine)", false, ! entry.sends());

                menu.addSectionHeader ("Sent to other programs");

                for (std::size_t at = 0; at < kinds.size(); ++at)
                    menu.addItem (static_cast<int> (at) + 10, "Sent over " + juce::String (model::pictureKindWord (kinds[at])), true,
                                  entry.kind == kinds[at]);

                if (entry.sends())
                {
                    menu.addSeparator();
                    menu.addItem (2, "Sent as...");
                    menu.addItem (3, "Frames a second...");
                }

                /*  SENT TO A VIDEO CARD (namespace draft §71, §72 APR): each card that
                    sends pictures, the one the show names marked even when this
                    machine has not got it, and why there is none when Desktop
                    Video says so. Then, for a card output, its format, its key
                    and its sound, each a menu of what the card can do. */
                std::vector<const model::CardRow*> sending;

                for (const auto& card : cards.cards)
                    if (card.output)
                        sending.push_back (&card);

                const auto* chosenCard = cards.card (entry.card);

                if (! sending.empty() || ! cards.problem.empty() || entry.toCard())
                {
                    menu.addSectionHeader ("Sent to a video card");

                    for (std::size_t at = 0; at < sending.size(); ++at)
                        menu.addItem (static_cast<int> (at) + 200, juce::String::fromUTF8 (sending[at]->name.c_str()), true,
                                      entry.toCard() && entry.card == sending[at]->id);

                    if (entry.toCard() && ! entry.card.empty() && chosenCard == nullptr)
                        menu.addItem (199, juce::String::fromUTF8 ((entry.cardName.empty() ? entry.card : entry.cardName).c_str())
                                             + "  (not on this machine)", false, true);

                    if (sending.empty() && ! cards.problem.empty())
                        menu.addItem (198, juce::String::fromUTF8 (cards.problem.c_str()), false);
                }

                std::vector<std::string> formats;

                if (entry.toCard())
                {
                    formats = chosenCard != nullptr ? chosenCard->sends : std::vector<std::string> { entry.videoMode };

                    juce::PopupMenu format;

                    for (std::size_t at = 0; at < formats.size(); ++at)
                        format.addItem (static_cast<int> (at) + 300, juce::String (formats[at]), true, formats[at] == entry.videoMode);

                    juce::PopupMenu key;
                    key.addItem (400, "Off", true, entry.key == "off");
                    key.addItem (401, "External", chosenCard == nullptr || chosenCard->externalKey, entry.key == "external");
                    key.addItem (402, "Internal", chosenCard == nullptr || chosenCard->internalKey, entry.key == "internal");

                    juce::PopupMenu sound;

                    for (std::size_t at = 0; at < buses.size(); ++at)
                        sound.addItem (static_cast<int> (at) + 500, juce::String::fromUTF8 (buses[at].name.c_str()), true,
                                       std::find (entry.sound.begin(), entry.sound.end(), buses[at].id) != entry.sound.end());

                    if (buses.empty())
                        sound.addItem (499, "the show has no outputs", false);

                    menu.addSeparator();
                    menu.addSubMenu ("Format", format);
                    menu.addSubMenu ("Key", key);
                    menu.addSubMenu ("Sound", sound);
                }

                std::vector<std::pair<std::string, std::string>> cardChoices;

                for (const auto* card : sending)
                    cardChoices.push_back ({ card->id, card->name });

                menu.showMenuAsync (juce::PopupMenu::Options(),
                                    [safe = juce::Component::SafePointer<VideoPage> (this), base, kinds, entry, row, cell,
                                     cardChoices, formats] (int chosen)
                                    {
                                        if (safe == nullptr || chosen <= 0 || safe->send == nullptr)
                                            return;

                                        //  A card: its kind, the card and its name as one edit.
                                        if (chosen >= 200 && static_cast<std::size_t> (chosen - 200) < cardChoices.size())
                                        {
                                            const auto& picked = cardChoices[static_cast<std::size_t> (chosen - 200)];
                                            safe->send (gesture::setNodes ({ { base + "kind", "card" },
                                                                             { base + "card", picked.first },
                                                                             { base + "cardName", picked.second } }));
                                            return;
                                        }

                                        if (chosen >= 300 && chosen < 400)
                                        {
                                            if (static_cast<std::size_t> (chosen - 300) < formats.size())
                                                safe->send (gesture::setNode (base + "videoMode", formats[static_cast<std::size_t> (chosen - 300)]));

                                            return;
                                        }

                                        if (chosen >= 400 && chosen <= 402)
                                        {
                                            static constexpr const char* keys[] { "off", "external", "internal" };
                                            safe->send (gesture::setNode (base + "key", keys[chosen - 400]));
                                            return;
                                        }

                                        //  A bus: carried, or no longer - in the order first picked.
                                        if (chosen >= 500 && static_cast<std::size_t> (chosen - 500) < safe->buses.size())
                                        {
                                            const auto& bus = safe->buses[static_cast<std::size_t> (chosen - 500)].id;
                                            auto carried = entry.sound;
                                            const auto at = std::find (carried.begin(), carried.end(), bus);

                                            if (at != carried.end())
                                                carried.erase (at);
                                            else
                                                carried.push_back (bus);

                                            std::string text;

                                            for (const auto& one : carried)
                                                text += (text.empty() ? "" : " ") + one;

                                            safe->send (gesture::setNode (base + "sound", text));
                                            return;
                                        }

                                        if (chosen >= 198 && chosen < 200)
                                            return;

                                        if (chosen == 2)
                                        {
                                            safe->editCell (safe->outputList, row, cell, base + "sendName", entry.sendName);
                                            return;
                                        }

                                        if (chosen == 3)
                                        {
                                            safe->editCell (safe->outputList, row, cell, base + "frameRate",
                                                            juce::String (entry.frameRate, 0).toStdString());
                                            return;
                                        }

                                        if (chosen >= 10 && chosen < 100)
                                        {
                                            safe->send (gesture::setNode (base + "kind", kinds[static_cast<std::size_t> (chosen - 10)]));
                                            return;
                                        }

                                        //  A display: shown, no longer sent - and chosen as the old menu chose it.
                                        if (entry.sends() || entry.toCard())
                                            safe->send (gesture::setNode (base + "kind", "display"));

                                        safe->choosingOutput = entry.id;
                                        safe->choosingDisplay = true;
                                        safe->chooser.clear (juce::dontSendNotification);
                                        safe->chooser.addItem ("(none)", 1);

                                        for (std::size_t at = 0; at < safe->displays.size(); ++at)
                                            safe->chooser.addItem (juce::String (safe->displays[at]), static_cast<int> (at) + 2);

                                        safe->chooser.setSelectedId (chosen == 1 ? 1 : chosen - 100 + 2, juce::dontSendNotification);
                                        safe->commitChoice();
                                    });
            }

            //==============================================================================
            std::string canvasLabel (const std::string& id) const
            {
                for (const auto& canvas : canvases)
                    if (canvas.id == id)
                        return canvas.label();

                return id + " (not a canvas)";
            }

            /*  A DCA by the name a menu gives it, or "no DCA" (namespace draft §38). */
            juce::String dcaLabelOf (const std::string& id) const
            {
                if (id.empty())
                    return "no DCA";

                for (const auto& [key, label] : dcaChoices)
                    if (key == id)
                        return juce::String (label);

                return "?";
            }

            /*  A CANVAS'S DCA FROM A MENU of the show's, "(none)" first, the one
                it has ticked - the Outputs tab's menu, for a picture. */
            void chooseDcaFor (const std::string& canvasId, const std::string& current)
            {
                if (dcaChoices.size() <= 1)
                {
                    juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::InfoIcon, "No DCA yet",
                                                            "The show has no DCA to assign. DCAs are made on the"
                                                            " Surfaces tab.");
                    return;
                }

                juce::PopupMenu menu;
                int item = 1;

                for (const auto& [key, label] : dcaChoices)
                    menu.addItem (item++, juce::String (label), true, key == current);

                menu.showMenuAsync (juce::PopupMenu::Options(),
                                    [safe = juce::Component::SafePointer<VideoPage> (this), canvasId] (int chosen)
                                    {
                                        if (safe == nullptr || chosen <= 0 || safe->send == nullptr)
                                            return;

                                        const auto at = static_cast<std::size_t> (chosen - 1);

                                        if (at < safe->dcaChoices.size())
                                            safe->send (gesture::setNode ("/godot/canvas/" + canvasId + "/dca",
                                                                          safe->dcaChoices[at].first));
                                    });
            }

            void editCell (juce::ListBox& list, int row, juce::Rectangle<int> cell, std::string address, const std::string& now)
            {
                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                editingAddress = std::move (address);
                editingWas = now;
                cellEditor.setBounds (cell.withY (place.getY()).withHeight (place.getHeight()).translated (list.getX(), 0));
                cellEditor.setText (juce::String (now), juce::dontSendNotification);
                cellEditor.setVisible (true);
                cellEditor.showEditor();
            }

            void commitCell()
            {
                const auto address = editingAddress;
                editingAddress.clear();
                cellEditor.setVisible (false);

                auto typed = cellEditor.getText().trim().toStdString();

                /*  A DECIMAL COMMA, in the cells that hold a number (audit 2026-12-27,
                    window-7): a level of 87,5 was refused without a word of why. */
                if (const auto row = address.substr (address.rfind ('/') + 1);
                      row == "level" || row == "width" || row == "height" || row == "frameRate" || row == "dcaCurve")
                    typed = model::withPoint (typed);

                if (address.empty() || typed.empty() || cellEditor.untouched() || typed == editingWas || ! send)
                    return;

                send (gesture::setNode (address, typed));
            }

            void chooseCanvas (int row, juce::Rectangle<int> cell)
            {
                const auto& entry = outputs[static_cast<std::size_t> (row)];

                choosingOutput = entry.id;
                choosingDisplay = false;
                chooser.clear (juce::dontSendNotification);
                chooser.addItem ("(none)", 1);

                auto selected = 1;

                for (std::size_t at = 0; at < canvases.size(); ++at)
                {
                    chooser.addItem (juce::String (canvases[at].label()) + juce::String::fromUTF8 ("  \xc2\xb7  ")
                                       + juce::String (canvases[at].sizeWord()),
                                     static_cast<int> (at) + 2);

                    if (canvases[at].id == entry.canvas)
                        selected = static_cast<int> (at) + 2;
                }

                openChooser (outputList, row, cell, selected);
            }

            void openChooser (juce::ListBox& list, int row, juce::Rectangle<int> cell, int selected)
            {
                auto place = list.getRowPosition (row, true);
                place.translate (list.getX(), list.getY());

                chooser.setSelectedId (selected, juce::dontSendNotification);
                chooser.setBounds (cell.withY (place.getY()).withHeight (place.getHeight()).translated (list.getX(), 0));
                chooser.setVisible (true);
                chooser.showPopup();
            }

            void commitChoice()
            {
                const auto id = choosingOutput;

                if (id.empty() || ! send)
                    return;

                const auto at = chooser.getSelectedId() - 2;
                const auto base = "/godot/videoOutput/" + id + "/";

                if (! choosingDisplay)
                {
                    if (at >= static_cast<int> (canvases.size()))
                        return;

                    send (gesture::setNode (base + "canvas", at >= 0 ? canvases[static_cast<std::size_t> (at)].id
                                                                    : std::string {}));
                    return;
                }

                if (at >= static_cast<int> (displays.size()))
                    return;   // the "not on this machine" entry: nothing changed

                const auto chosen = at >= 0 ? displays[static_cast<std::size_t> (at)] : std::string {};

                /*  ONE STEP: the display, and the remembered identifier gone, as
                    a port's goes - it names the display that was there before.
                    Over Go.dot, switched off with them (below). */
                const auto choose = [this, base, chosen] (bool switchedOff)
                {
                    std::vector<std::pair<std::string, std::string>> writes { { base + "display", chosen },
                                                                              { base + "displayId", {} } };

                    if (switchedOff)
                        writes.push_back ({ base + "enabled", "false" });

                    send (gesture::setNodes (writes));
                };

                /*  THE MAIN DISPLAY, OR THE ONE THIS WINDOW IS ON (the author,
                    2026-12-17: "a warning when the user selects the main
                    desktop output for a video display. In this case set it to
                    off by default and make an obvious note about this"): asked
                    first, and chosen SWITCHED OFF, so that choosing it never
                    covers the desktop and the GO button there and then. It is
                    switched on when somebody means it - the On column, or the
                    key the note on this page names. */
                const auto onMain = [&chosen]
                {
                    model::VideoOutputRow trial;
                    trial.display = chosen;
                    return model::landsOnMainDisplay (trial, video::listDisplays());
                }();

                if (! chosen.empty() && (onMain || chosen == displayUnderThisWindow()))
                {
                    const auto key = mainDisplayKeyWords();

                    juce::AlertWindow::showAsync (juce::MessageBoxOptions()
                                                    .withIconType (juce::MessageBoxIconType::WarningIcon)
                                                    .withTitle (onMain ? "This is the main display" : "This display shows Go.dot")
                                                    .withMessage (juce::String ("An output on ") + juce::String (chosen)
                                                                    + " covers " + (onMain ? "the desktop and Go.dot's window"
                                                                                           : "Go.dot's window")
                                                                    + " - the GO button with it - for as long as the output"
                                                                      " is switched on.\n\nIt is chosen switched OFF. Switch it"
                                                                      " on in the On column"
                                                                    + (onMain ? juce::String (", or with ") + key
                                                                                  + " in Go.dot's window, which switches it off"
                                                                                    " again from there while it covers the screen."
                                                                              : juce::String ("."))
                                                                    + "\n\nChoose it?")
                                                    .withButton ("Choose it, switched off", 1)
                                                    .withButton ("Cancel", 0)
                                                    .withAssociatedComponent (this),
                                                  [choose] (int result)
                                                  {
                                                      if (result != 0)
                                                          choose (true);
                                                  });
                    return;
                }

                choose (false);
            }

        public:
            /*  THE KEY'S NAME as this system prints it: Ctrl+Shift+V, or the
                Mac's symbols - the menu's own spelling of the same key. */
            static juce::String mainDisplayKeyWords()
            {
                return juce::KeyPress (model::mainDisplayKey,
                                       juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)
                         .getTextDescriptionWithIcons();
            }

        private:

            /*  THE DISPLAY GO.DOT'S OWN WINDOW IS ON, by the name the renderer
                would give it - asked of the same lister, here, in the same
                process. */
            std::string displayUnderThisWindow() const
            {
                const auto* top = getTopLevelComponent();

                if (top == nullptr)
                    return {};

                const auto centre = top->getScreenBounds().getCentre();

                for (const auto& display : video::listDisplays())
                    if (juce::Rectangle<int> (display.x, display.y, display.width, display.height).contains (centre))
                        return display.name;

                return {};
            }

        public:
            /*  THE WARP EDITOR (namespace draft 40; §47.12): laid over the whole
                of Show settings by the panel, which this asks. */
            std::function<void (const std::string& outputId)> onWarps;

            void openWarps (const std::string& outputId)
            {
                if (onWarps)
                    onWarps (outputId);
            }

        private:

            template <typename Row>
            static std::string freeName (const std::vector<Row>& rows, const char* stem)
            {
                for (auto at = 1; at < 1000; ++at)
                {
                    const auto candidate = std::string (stem) + " " + std::to_string (at);

                    if (std::none_of (rows.begin(), rows.end(), [&candidate] (const Row& row) { return row.name == candidate; }))
                        return candidate;
                }

                return stem;
            }

            const model::Theme& theme;
            std::function<void (Event)> send;

            CanvasModel canvasModel;
            OutputModel outputModel;
            InputModel inputModel;
            InsertModel insertModel;
            juce::ListBox canvasList, outputList, inputList, insertList;
            juce::TextButton addCanvas { "+ canvas" }, addOutput { "+ output" }, addInput { "+ input" }, addInsert { "+ insert" };
            juce::TextButton identifyAll { "Identify all" };

            bool everyOutputIdentified() const
            {
                return ! outputs.empty()
                         && std::all_of (outputs.begin(), outputs.end(),
                                         [] (const model::VideoOutputRow& entry) { return entry.testPattern; });
            }
            juce::Label summary;
            juce::Rectangle<int> canvasHeading, outputHeading, inputHeading, insertHeading;

            typedBox::CellLabel cellEditor;
            CellChooser chooser;
            std::string editingAddress, editingWas, choosingOutput;
            bool choosingDisplay = false;

            std::vector<model::CanvasRow> canvases;
            std::vector<model::VideoOutputRow> outputs;
            std::vector<model::VideoInputRow> inputs;
            std::vector<model::VideoInsertRow> inserts;
            std::vector<model::OfferedSender> offered;

            //  The video cards found, and the show's buses a card's sound picks from (§71);
            //  what brings a picture in, cards' inputs and cameras (§72).
            model::CardsFound cards;
            std::vector<model::OutputRow> buses;
            model::CapturesFound captures;
            std::vector<std::string> displays;

            //  This machine's displays when a menu last looked (§64), merged into `displays` on every pass.
            std::vector<std::string> displaysHere;
            bool locked = false;

            /*  THE MAIN DISPLAY'S NOTE (2026-12-17): this machine's displays
                whole, looked for when the engine's list changes or the menu
                opens - never on every pass - and the outputs that land on the
                main display among them; the note above the outputs while there
                is one. */
            std::vector<video::DisplayInfo> displaysFound;
            std::vector<std::string> displaysFoundFor;
            bool displaysLooked = false;
            std::vector<model::VideoOutputRow> onMainDisplay;
            juce::Rectangle<int> mainNote;

            void lookAtDisplays()
            {
                displaysFound = video::listDisplays();
                displaysLooked = true;
            }

            /*  The note's words: which outputs, what they cover, and the key. */
            juce::String mainNoteWords() const
            {
                juce::String names;

                for (std::size_t at = 0; at < onMainDisplay.size(); ++at)
                    names << (at == 0 ? "" : at + 1 == onMainDisplay.size() ? " and " : ", ")
                          << juce::String (onMainDisplay[at].label());

                const auto several = onMainDisplay.size() > 1;
                const auto anyOn = std::any_of (onMainDisplay.begin(), onMainDisplay.end(),
                                                [] (const model::VideoOutputRow& o) { return o.enabled; });

                return names + (several ? " are" : " is") + " on the main display: switched on, "
                       + (several ? "they cover" : "it covers") + " the desktop and Go.dot's window, the GO button"
                       " with them. " + mainDisplayKeyWords() + " in Go.dot's window switches "
                       + (several ? "them" : "it") + (anyOn ? " off (now on)" : " on (now off)")
                       + (locked ? ", once the show is unlocked." : ". Also in the Show menu.");
            }

            /** The show's DCAs as a canvas's menu offers them, "(none)" first. */
            std::vector<std::pair<std::string, std::string>> dcaChoices;
        };

        /*  THE SHOW'S CUE TEMPLATES (namespace draft §38): a cue's settings kept
            under a name, which the Add lists offer. Made from a picked cue -
            Edit, Save as template - and saved again the same way under the
            same name; here they are named, read and taken away. Every row is a
            command: a rename is a `node.set`, the cross an `object.delete`. */
        class TemplatesPage final : public juce::Component,
                                    private juce::ListBoxModel
        {
        public:
            TemplatesPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : theme (themeToUse), send (std::move (dispatch))
            {
                list.setModel (this);
                list.setRowHeight (34);
                list.setOutlineThickness (0);
                list.setColour (juce::ListBox::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                addAndMakeVisible (list);

                addChildComponent (nameEditor);
                nameEditor.setEditable (false, true, false);
                nameEditor.setColour (juce::Label::backgroundColourId, Look::colour (themeToUse, "panel-in"));
                nameEditor.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                nameEditor.onEditorHide = [this] { commitName(); };

                //  A save writes it and leaves it over the same name (second reading 2026-12-28).
                nameEditor.stay = [this]
                {
                    return [this, id = editing] { editing = id; };
                };

                addAndMakeVisible (explanation);
                explanation.setJustificationType (juce::Justification::topLeft);
                explanation.setText ("A template keeps a cue's settings - its level, DCA, routing, EQ, sends,"
                                     " effects and speed; a picture's canvas, geometry and grade - but never its"
                                     " file, its name or its times in the file. The Add lists offer them: new"
                                     " audio cues from a template, the files chosen next. To make one, pick a"
                                     " cue and choose Edit, Save as template; saving again under the same name"
                                     " changes the template, and no cue already made from it.",
                                     juce::dontSendNotification);
            }

            void show (std::vector<model::CueTemplateRow> templatesNow, bool editable)
            {
                const auto same = templatesNow.size() == rows.size()
                                    && std::equal (templatesNow.begin(), templatesNow.end(), rows.begin(),
                                                   [] (const model::CueTemplateRow& a, const model::CueTemplateRow& b)
                                                   { return a.id == b.id && a.name == b.name && a.kind == b.kind
                                                              && a.parts == b.parts; });
                const auto sameLock = locked == ! editable;

                rows = std::move (templatesNow);
                locked = ! editable;

                if (! same)
                    list.updateContent();

                if (! same || ! sameLock)
                    list.repaint();
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (10);
                explanation.setBounds (area.removeFromTop (64));
                area.removeFromTop (6);
                heading = area.removeFromTop (20);
                list.setBounds (area);
            }

            void paint (juce::Graphics& g) override
            {
                g.setFont (Look::font (theme, 11.0f));
                g.setColour (Look::colour (theme, "ink-off"));

                const auto cells = cellsFor (heading.withWidth (list.getWidth()));
                const char* names[] { "Template", "Makes", "Carries" };

                for (auto at = 0; at < 3; ++at)
                    g.drawText (names[at], cells[static_cast<std::size_t> (at)], juce::Justification::centredLeft);
            }

        private:
            static std::array<juce::Rectangle<int>, 4> cellsFor (juce::Rectangle<int> row)
            {
                auto area = row.reduced (8, 0);
                const auto cross = area.removeFromRight (24);
                const auto name = area.removeFromLeft (juce::jmax (120, area.getWidth() / 4));
                const auto makes = area.removeFromLeft (110);
                return { name, makes, area, cross };
            }

            int getNumRows() override { return static_cast<int> (rows.size()); }

            void paintListBoxItem (int row, juce::Graphics& g, int width, int height, bool) override
            {
                if (row < 0 || static_cast<std::size_t> (row) >= rows.size())
                    return;

                const auto& entry = rows[static_cast<std::size_t> (row)];
                const auto cells = cellsFor ({ 0, 0, width, height });

                g.setColour (Look::colour (theme, row % 2 == 0 ? "panel" : "panel-in"));
                g.fillRect (0, 0, width, height - 1);

                g.setFont (Look::font (theme, 13.0f));
                g.setColour (Look::colour (theme, "ink"));
                g.drawText (juce::String (entry.label()), cells[0], juce::Justification::centredLeft, true);

                g.setFont (Look::font (theme, 12.0f));
                g.setColour (Look::colour (theme, "ink-dim"));
                g.drawText (juce::String (entry.kindWord()), cells[1], juce::Justification::centredLeft, true);
                g.drawText (juce::String (entry.carriesWords()), cells[2], juce::Justification::centredLeft, true);

                if (! locked)
                    g.drawText (juce::String::fromUTF8 ("\xc3\x97"), cells[3], juce::Justification::centred);
            }

            void listBoxItemClicked (int row, const juce::MouseEvent& event) override
            {
                if (locked || row < 0 || static_cast<std::size_t> (row) >= rows.size() || ! send)
                    return;

                const auto width = event.eventComponent != nullptr ? event.eventComponent->getWidth()
                                                                   : list.getWidth();
                const auto cells = cellsFor ({ 0, 0, width, list.getRowHeight() });
                const auto& entry = rows[static_cast<std::size_t> (row)];

                if (cells[3].contains (event.x, cells[3].getCentreY()))
                {
                    send (gesture::deleteObject (entry.id));
                    return;
                }

                if (cells[0].contains (event.x, cells[0].getCentreY()))
                {
                    auto place = list.getRowPosition (row, true);
                    place.translate (list.getX(), list.getY());

                    editing = entry.id;
                    nameEditor.setBounds (cells[0].withY (place.getY()).withHeight (place.getHeight())
                                                  .translated (list.getX(), 0));
                    nameEditor.setText (juce::String (entry.name), juce::dontSendNotification);
                    nameEditor.setVisible (true);
                    nameEditor.showEditor();
                }
            }

            void commitName()
            {
                const auto typed = nameEditor.getText().trim().toStdString();
                const auto id = editing;

                editing.clear();
                nameEditor.setVisible (false);

                if (id.empty() || typed.empty() || nameEditor.untouched() || ! send)
                    return;

                send (gesture::setNode ("/godot/cueTemplate/" + id + "/name", typed));
            }

            const model::Theme& theme;
            std::function<void (Event)> send;
            std::vector<model::CueTemplateRow> rows;
            bool locked = false;
            juce::ListBox list;
            typedBox::CellLabel nameEditor;
            juce::Label explanation;
            juce::Rectangle<int> heading;
            std::string editing;
        };

        class PlaybackPage final : public juce::Component
        {
        public:
            PlaybackPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : send (std::move (dispatch))
            {
                /*  HOW TIMES ARE SHOWN (namespace draft §151, BKM; the author,
                    2026-11-28): seconds, or hours, minutes and seconds - for the
                    whole show and every panel of it. The words are mine. */
                timeFormatLabel.setText ("Times shown as", juce::dontSendNotification);
                timeFormat.addItem ("Seconds", 1);
                timeFormat.addItem ("Hours, minutes, seconds", 2);
                timeFormat.setTitle ("Times shown as");
                timeFormat.onChange = [this]
                {
                    const auto word = timeFormat.getSelectedId() == 2 ? std::string ("clock") : std::string ("seconds");

                    if (send && timeFormat.isEnabled() && word != timeFormatShown)
                        send (gesture::setNode ("/godot/list/timeFormat", word));
                };
                timeFormatExplanation.setText ("Every time in the show: 83.5 in seconds, or 1:23.5 - with the hours"
                                               " past an hour, 1:02:03.5. A time can be typed either way.",
                                               juce::dontSendNotification);
                timeFormatExplanation.setJustificationType (juce::Justification::topLeft);
                timeFormatExplanation.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));
                addAndMakeVisible (timeFormatLabel);
                addAndMakeVisible (timeFormat);
                addAndMakeVisible (timeFormatExplanation);

                debounce.address = "/godot/list/goDebounce";
                debounce.label.setText ("Least time between two GOs", juce::dontSendNotification);
                debounce.explanation.setText ("A GO pressed sooner than this after the last one is ignored, and"
                                              " the line at the foot of the window says so - a bounced key or a"
                                              " second hand on a GO button cannot fire the next cue by accident."
                                              " The standby stays where it was. 0 turns it off.",
                                              juce::dontSendNotification);

                dohWindow.address = "/godot/list/dohWindow";
                dohWindow.label.setText ("Doh! window (F9)", juce::dontSendNotification);
                dohWindow.explanation.setText ("How long after a GO, Doh! can still take it back: the standby goes"
                                               " back, and what that GO started comes down - over the panic fade if it"
                                               " was heard, at once if not - with no footers. Only the last GO, and not"
                                               " once a trigger has fired after it. 0 turns Doh! off.",
                                               juce::dontSendNotification);

                panicFade.address = "/godot/audio/panicFade";
                panicFade.label.setText ("Panic fade (Esc)", juce::dontSendNotification);
                panicFade.explanation.setText ("Esc and the PANIC button fade every playing cue out over this long,"
                                               " then stop it; a group's footer runs once its cues have gone. A mic"
                                               " cue's reverb rings on. Esc twice cuts everything at once, fade or"
                                               " not. 0 cuts at once.",
                                               juce::dontSendNotification);

                /*  THE PROCESS CUES' TWO (namespace draft §51, ACJ). */
                processBudget.address = "/godot/list/processBudget";
                processBudget.label.setText ("Time a tick waits for patches", juce::dontSendNotification);
                processBudget.explanation.setText ("Each process cue's patch runs on a thread of its own, and every"
                                                   " tick waits at most this long for all of them. One that takes"
                                                   " longer is late: what it sends goes out on the next tick. The show"
                                                   " never waits on a patch longer than this.",
                                                   juce::dontSendNotification);

                processStuckAfter.address = "/godot/list/processStuckAfter";
                processStuckAfter.label.setText ("A patch is stuck after", juce::dontSendNotification);
                processStuckAfter.explanation.setText ("Late this many ticks in a row - fifty is a second - a patch is"
                                                       " stuck: its run fails and says so. Nothing can stop a loop inside"
                                                       " Pure Data; patches already running carry on, and no patch opens"
                                                       " until Go.dot is started again.",
                                                       juce::dontSendNotification);

                for (auto* field : { &debounce, &dohWindow, &panicFade, &processBudget, &processStuckAfter })
                {
                    for (auto* label : { &field->label, &field->unit, &field->explanation })
                        addAndMakeVisible (*label);

                    addAndMakeVisible (field->editor);

                    field->unit.setText ("s", juce::dontSendNotification);
                    field->explanation.setJustificationType (juce::Justification::topLeft);
                    field->explanation.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));
                    field->editor.setJustification (juce::Justification::centredLeft);
                    field->editor.setInputRestrictions (5, "0123456789.,");
                    field->editor.setTitle (field->label.getText());
                    field->editor.onReturnKey = [this, field] { commit (*field); };
                    field->editor.onFocusLost = [this, field] { commit (*field); };
                }

                processBudget.unit.setText ("ms", juce::dontSendNotification);
                processStuckAfter.unit.setText ("ticks", juce::dontSendNotification);
                processStuckAfter.editor.setInputRestrictions (4, "0123456789");
            }

            void show (const std::string& debounceNow, const std::string& dohWindowNow,
                       const std::string& panicFadeNow, const std::string& budgetNow,
                       const std::string& stuckAfterNow, bool editable,
                       const std::string& timeFormatNow = "seconds")
            {
                timeFormatShown = timeFormatNow == "clock" ? "clock" : "seconds";
                timeFormat.setSelectedId (timeFormatShown == "clock" ? 2 : 1, juce::dontSendNotification);
                timeFormat.setEnabled (editable);

                for (auto [field, now] : { std::pair { &debounce, &debounceNow },
                                           std::pair { &dohWindow, &dohWindowNow },
                                           std::pair { &panicFade, &panicFadeNow },
                                           std::pair { &processBudget, &budgetNow },
                                           std::pair { &processStuckAfter, &stuckAfterNow } })
                {
                    field->shown = *now;

                    /*  Not while it is being typed into, or a refresh twenty-five
                        times a second would take the caret back on every keystroke. */
                    if (! field->editor.hasKeyboardFocus (true) && field->editor.getText() != juce::String (*now))
                        field->editor.setText (juce::String (*now), juce::dontSendNotification);

                    field->editor.setEnabled (editable);
                }
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (22);

                {
                    auto line = area.removeFromTop (30);
                    timeFormatLabel.setBounds (line.removeFromLeft (230));
                    timeFormat.setBounds (line.removeFromLeft (220).reduced (0, 2));
                    timeFormatExplanation.setBounds (area.removeFromTop (36).withTrimmedLeft (4));
                    area.removeFromTop (14);
                }

                for (auto* field : { &debounce, &dohWindow, &panicFade, &processBudget, &processStuckAfter })
                {
                    auto line = area.removeFromTop (30);
                    field->label.setBounds (line.removeFromLeft (230));
                    field->editor.setBounds (line.removeFromLeft (70).reduced (0, 2));
                    line.removeFromLeft (6);
                    field->unit.setBounds (line.removeFromLeft (30));

                    field->explanation.setBounds (area.removeFromTop (52).withTrimmedLeft (4));
                    area.removeFromTop (14);
                }
            }

        private:
            struct Field
            {
                std::string address, shown;
                juce::Label label, unit, explanation;
                juce::TextEditor editor;
            };

            void commit (Field& field)
            {
                if (! send || ! field.editor.isEnabled())
                    return;

                /*  A COMMA IS A DECIMAL POINT HERE, as on the Rack tab: somebody
                    in a French booth types 0,5, and the engine reads its own
                    text, never the locale's. */
                const auto typed = field.editor.getText().trim().replaceCharacter (',', '.').toStdString();
                const auto value = osc::parseDouble (typed);

                if (! value || std::abs (*value - osc::parseDouble (field.shown).value_or (-1.0)) < 1.0e-9)
                    return;

                send (gesture::setNode (field.address, typed));
            }

            std::function<void (Event)> send;
            juce::Label timeFormatLabel, timeFormatExplanation;
            juce::ComboBox timeFormat;
            std::string timeFormatShown = "seconds";
            Field debounce, dohWindow, panicFade, processBudget, processStuckAfter;
        };

        /*  THE SHOW'S TIMECODE (namespace draft §59, AHA, AHW; TC.8): the rate
            every timecode cue copies when it fires, the MIDI port MTC leaves
            on, the output LTC plays on and how loud it is there. Each control
            is a `node.set` on a `/godot/sync` row that lands at once, as on the
            Playback tab after it - nothing here waits for Apply - and the
            words are model/Timecode.h's: the implementer's, accepted by the
            author as offered (2026-10-12).

            THE OUTPUTS WIDER THAN ONE CHANNEL ARE IN THE MENU, DISABLED, with
            the reason after the name: LTC replaces one channel (AHI), so a
            stereo output can never carry it, and an output somebody expected
            that is simply not there reads as a fault. And while an output is
            chosen, the sentence under it says what that costs: whatever the
            show routes there is not heard. A -18 dBFS square wave in a PA is
            the one mistake on this tab that is loud.

            AND BELOW THEM, COMING IN (namespace draft §60, TG.10, the words
            model/Timecode.h's `timeGroupWords`): the input LTC comes in on and
            the port MTC does - the inputs wider than a channel listed and
            disabled, as the outputs are above - how a member that chases keeps
            up, and a line for each code the show names saying what the machine
            hears of it. The same `node.set`s on the same `/godot/sync` rows,
            landing at once. The page scrolls: the two parts are longer than
            the window is tall. */
        class TimecodePage final : public juce::Component
        {
        public:
            TimecodePage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : send (std::move (dispatch))
            {
                namespace words = model::timecodeWords;
                namespace timeWords = model::timeGroupWords;

                viewport.setViewedComponent (&inner, false);
                viewport.setScrollBarsShown (true, false);
                addAndMakeVisible (viewport);

                for (auto [label, said] : { std::pair { &rateLabel, words::frameRate },
                                            std::pair { &mtcLabel, words::mtcOut },
                                            std::pair { &ltcLabel, words::ltcOut },
                                            std::pair { &levelLabel, words::ltcLevel },
                                            std::pair { &levelUnit, words::ltcLevelUnit },
                                            std::pair { &carriesOnly, words::timecodeOnly } })
                {
                    label->setText (said, juce::dontSendNotification);
                    inner.addAndMakeVisible (*label);
                }

                /*  THE RATES ARE FIXED, so their menu is filled once: the
                    stored word is what is sent, the shown one what is read. */
                const auto& rates = model::rateChoices();

                for (std::size_t at = 0; at < rates.size(); ++at)
                    rate.addItem (juce::String (rates[at].second), static_cast<int> (at) + 1);

                for (auto [box, title] : { std::pair { &rate, words::frameRate },
                                           std::pair { &mtc, words::mtcOut },
                                           std::pair { &ltc, words::ltcOut } })
                {
                    box->setTitle (title);
                    inner.addAndMakeVisible (*box);
                }

                rate.onChange = [this] { commitRate(); };
                mtc.onChange = [this] { commitChoice (mtc, mtcChoices, "/godot/sync/mtcOut", shown.mtcOut); };
                ltc.onChange = [this] { commitChoice (ltc, ltcChoices, "/godot/sync/ltcOut", shown.ltcOut); };

                level.setJustification (juce::Justification::centredLeft);
                level.setInputRestrictions (6, "-0123456789.,");
                level.setTitle (words::ltcLevel);
                level.onReturnKey = [this] { commitLevel(); };
                level.onFocusLost = [this] { commitLevel(); };
                inner.addAndMakeVisible (level);

                carriesOnly.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));
                carriesOnly.setVisible (false);

                //  The machine's readings, quiet: nothing on them is a setting.
                late.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-faint"));
                inner.addAndMakeVisible (late);

                //  COMING IN: its heading, in the ink a heading is, then its two menus.
                comingIn.setText (timeWords::comingIn, juce::dontSendNotification);
                comingIn.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                comingIn.setFont (Look::font (themeToUse, 15.0f));
                inner.addAndMakeVisible (comingIn);

                for (auto [label, box, said] : { std::tuple { &ltcInLabel, &ltcIn, timeWords::ltcInOn },
                                                 std::tuple { &mtcInLabel, &mtcIn, timeWords::mtcInOn } })
                {
                    label->setText (said, juce::dontSendNotification);
                    inner.addAndMakeVisible (*label);
                    box->setTitle (said);
                    inner.addAndMakeVisible (*box);
                }

                ltcIn.onChange = [this] { commitChoice (ltcIn, ltcInChoices, "/godot/sync/ltcIn", shown.ltcIn); };
                mtcIn.onChange = [this] { commitChoice (mtcIn, mtcInChoices, "/godot/sync/mtcIn", shown.mtcIn); };

                /*  THE FOUR CHASE SETTINGS, each a number and its unit, written
                    as the Playback tab writes its numbers: on Return or on
                    leaving the box, a comma read as a point. */
                for (auto [field, said, unit, address] :
                     { std::tuple { &tolerance, timeWords::inStepWithin, timeWords::milliseconds, "/godot/sync/chaseTolerance" },
                       std::tuple { &jumpPast, timeWords::jumpsPast, timeWords::seconds, "/godot/sync/chaseJump" },
                       std::tuple { &catchUp, timeWords::catchesUpBy, timeWords::percent, "/godot/sync/chaseRate" },
                       std::tuple { &crossfade, timeWords::jumpCrossfade, timeWords::milliseconds, "/godot/sync/chaseCrossfade" },
                       //  The beat grid's two (namespace draft §122, BEE), written the same way.
                       std::tuple { &tempo, words::tempo, words::tempoUnit, "/godot/sync/bpm" },
                       std::tuple { &beatsPerBar, words::beatsPerBar, "", "/godot/sync/beatsPerBar" } })
                {
                    field->address = address;
                    field->label.setText (said, juce::dontSendNotification);
                    field->unit.setText (unit, juce::dontSendNotification);
                    field->editor.setJustification (juce::Justification::centredLeft);
                    field->editor.setInputRestrictions (8, "0123456789.,");
                    field->editor.setTitle (said);
                    //  A plain pointer, not the binding itself, for the two callbacks to hold.
                    Number* const number = field;
                    field->editor.onReturnKey = [this, number] { commitNumber (*number); };
                    field->editor.onFocusLost = [this, number] { commitNumber (*number); };

                    inner.addAndMakeVisible (field->label);
                    inner.addAndMakeVisible (field->editor);
                    inner.addAndMakeVisible (field->unit);
                }

                //  What the machine hears of each code the show names, as quiet as the late counts.
                for (auto* heard : { &ltcHeard, &mtcHeard })
                {
                    heard->setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-faint"));
                    inner.addAndMakeVisible (*heard);
                }
            }

            void show (const model::SyncRow& sync, std::vector<model::SyncChoice> ports,
                       std::vector<model::SyncChoice> outputs, std::vector<model::SyncChoice> inputs, bool editable)
            {
                shown = sync;

                fill (mtc, mtcHold, mtcChoices, ports, sync.mtcOut);
                fill (ltc, ltcHold, ltcChoices, std::move (outputs), sync.ltcOut);
                fill (mtcIn, mtcInHold, mtcInChoices, std::move (ports), sync.mtcIn);
                fill (ltcIn, ltcInHold, ltcInChoices, std::move (inputs), sync.ltcIn);

                auto rateId = 0;
                const auto& rates = model::rateChoices();

                for (std::size_t at = 0; at < rates.size(); ++at)
                    if (rates[at].first == sync.frameRate)
                        rateId = static_cast<int> (at) + 1;

                if (! rateHold.holds (rate) && rate.getSelectedId() != rateId)
                    rate.setSelectedId (rateId, juce::dontSendNotification);

                /*  Not while it is being typed into, or a refresh would take the
                    caret back on every keystroke - the Playback tab's rule. */
                if (! level.hasKeyboardFocus (true) && level.getText() != juce::String (sync.ltcLevel))
                    level.setText (juce::String (sync.ltcLevel), juce::dontSendNotification);

                carriesOnly.setVisible (! sync.ltcOut.empty());

                if (const auto line = juce::String (model::lateLine (sync)); late.getText() != line)
                    late.setText (line, juce::dontSendNotification);

                for (auto [field, now] : { std::pair { &tolerance, &sync.chaseTolerance },
                                           std::pair { &jumpPast, &sync.chaseJump },
                                           std::pair { &catchUp, &sync.chaseRate },
                                           std::pair { &crossfade, &sync.chaseCrossfade },
                                           std::pair { &tempo, &sync.bpm },
                                           std::pair { &beatsPerBar, &sync.beatsPerBar } })
                {
                    field->shown = *now;

                    //  Not while it is being typed into - the Playback tab's rule.
                    if (! field->editor.hasKeyboardFocus (true) && field->editor.getText() != juce::String (*now))
                        field->editor.setText (juce::String (*now), juce::dontSendNotification);

                    field->editor.setEnabled (editable);
                }

                /*  A LINE PER CODE THE SHOW NAMES, its place kept when there is
                    none so the lines do not trade places as a source comes and
                    goes. */
                for (auto [heard, line] : { std::pair { &ltcHeard, model::codeInLine ("ltc", sync.ltcHeard) },
                                            std::pair { &mtcHeard, model::codeInLine ("mtc", sync.mtcHeard) } })
                    if (heard->getText() != juce::String (line))
                        heard->setText (juce::String (line), juce::dontSendNotification);

                for (auto* control : std::initializer_list<juce::Component*> { &rate, &mtc, &ltc, &level, &ltcIn, &mtcIn })
                    control->setEnabled (editable);
            }

            void resized() override
            {
                viewport.setBounds (getLocalBounds());

                const auto width = juce::jmax (300, viewport.getWidth() - viewport.getScrollBarThickness());
                auto area = juce::Rectangle<int> (0, 0, width, 10000).reduced (22);

                const auto row = [&area] (juce::Label& label, juce::Component& control, int controlWidth)
                {
                    auto line = area.removeFromTop (30);
                    label.setBounds (line.removeFromLeft (230));
                    control.setBounds (line.removeFromLeft (controlWidth).reduced (0, 2));
                    area.removeFromTop (10);
                    return line;
                };

                row (rateLabel, rate, 220);
                row (mtcLabel, mtc, 360);
                row (ltcLabel, ltc, 360);

                /*  ITS PLACE KEPT WHEN IT IS NOT SHOWN, so choosing an output
                    does not move the level row under the hand. */
                carriesOnly.setBounds (area.removeFromTop (24).withTrimmedLeft (230));
                area.removeFromTop (8);

                auto levelLine = row (levelLabel, level, 70);
                levelLine.removeFromLeft (6);
                levelUnit.setBounds (levelLine.removeFromLeft (60));

                //  The beat grid, under the timecode rows (namespace draft §122).
                for (auto* field : { &tempo, &beatsPerBar })
                {
                    auto line = row (field->label, field->editor, 70);
                    line.removeFromLeft (6);
                    field->unit.setBounds (line.removeFromLeft (60));
                }

                area.removeFromTop (14);
                late.setBounds (area.removeFromTop (24));

                //  Coming in, under a heading of its own.
                area.removeFromTop (18);
                comingIn.setBounds (area.removeFromTop (28));
                area.removeFromTop (6);

                row (ltcInLabel, ltcIn, 360);
                row (mtcInLabel, mtcIn, 360);

                for (auto* field : { &tolerance, &jumpPast, &catchUp, &crossfade })
                {
                    auto line = row (field->label, field->editor, 70);
                    line.removeFromLeft (6);
                    field->unit.setBounds (line.removeFromLeft (60));
                }

                area.removeFromTop (4);
                ltcHeard.setBounds (area.removeFromTop (24));
                mtcHeard.setBounds (area.removeFromTop (24));

                inner.setSize (width, mtcHeard.getBottom() + 22);
            }

        private:
            /*  A MENU REFILLED ONLY WHEN WHAT IT OFFERS CHANGES, so a pass at
                the window's refresh rate does not close it under the hand. A
                value the menu does not offer - a port or an output the show no
                longer declares - is still in it, at the end and marked, as the
                Surfaces tab marks one: the show names it, and a menu that
                dropped it would make choosing anything else look like a
                correction rather than a change. */
            static void fill (juce::ComboBox& box, MenuHold& hold, std::vector<model::SyncChoice>& held,
                              std::vector<model::SyncChoice> offered, const std::string& current)
            {
                //  Not while a hand is in it or has just picked (MenuHold.h); the next pass catches up.
                if (hold.holds (box))
                    return;

                const auto known = std::any_of (offered.begin(), offered.end(),
                                                [&current] (const model::SyncChoice& choice) { return choice.id == current; });

                if (! known)
                    offered.push_back ({ current, current + "  (not declared)", true });

                if (offered != held)
                {
                    held = std::move (offered);
                    box.clear (juce::dontSendNotification);

                    for (std::size_t at = 0; at < held.size(); ++at)
                    {
                        const auto item = static_cast<int> (at) + 1;
                        box.addItem (juce::String (held[at].label), item);
                        box.setItemEnabled (item, held[at].enabled);
                    }
                }

                auto selected = 0;

                for (std::size_t at = 0; at < held.size(); ++at)
                    if (held[at].id == current)
                        selected = static_cast<int> (at) + 1;

                if (box.getSelectedId() != selected)
                    box.setSelectedId (selected, juce::dontSendNotification);
            }

            void commitChoice (const juce::ComboBox& box, const std::vector<model::SyncChoice>& held,
                               const char* address, const std::string& current)
            {
                const auto at = box.getSelectedId() - 1;

                if (! send || at < 0 || at >= static_cast<int> (held.size()))
                    return;

                //  A disabled item cannot be picked by a hand; nor by anything else.
                const auto& picked = held[static_cast<std::size_t> (at)];

                if (! picked.enabled || picked.id == current)
                    return;

                send (gesture::setNode (address, picked.id));
            }

            void commitRate()
            {
                const auto at = rate.getSelectedId() - 1;
                const auto& rates = model::rateChoices();

                if (! send || at < 0 || at >= static_cast<int> (rates.size()))
                    return;

                const auto& stored = rates[static_cast<std::size_t> (at)].first;

                if (stored != shown.frameRate)
                    send (gesture::setNode ("/godot/sync/frameRate", stored));
            }

            void commitLevel()
            {
                if (! send || ! level.isEnabled())
                    return;

                /*  A COMMA IS A DECIMAL POINT HERE, as on the Playback tab: the
                    engine reads its own text, never the locale's. Above nought
                    is no level this row holds, so a shown value that does not
                    read compares unequal to anything typed. */
                const auto typed = level.getText().trim().replaceCharacter (',', '.').toStdString();
                const auto value = osc::parseDouble (typed);

                if (! value || std::abs (*value - osc::parseDouble (shown.ltcLevel).value_or (1.0)) < 1.0e-9)
                    return;

                send (gesture::setNode ("/godot/sync/ltcLevel", typed));
            }

            /*  ONE CHASE SETTING: the row it writes, what the show says now, and
                its label, box and unit. */
            struct Number
            {
                std::string address, shown;
                juce::Label label, unit;
                juce::TextEditor editor;
            };

            void commitNumber (Number& field)
            {
                if (! send || ! field.editor.isEnabled())
                    return;

                /*  A COMMA IS A DECIMAL POINT, as for the level above; a value
                    the show already holds is not an edit. The engine judges the
                    range (`sync/chase*`'s own), as it judges every row. */
                const auto typed = field.editor.getText().trim().replaceCharacter (',', '.').toStdString();
                const auto value = osc::parseDouble (typed);

                if (! value || std::abs (*value - osc::parseDouble (field.shown).value_or (-1.0)) < 1.0e-9)
                    return;

                send (gesture::setNode (field.address, typed));
            }

            std::function<void (Event)> send;
            model::SyncRow shown;
            std::vector<model::SyncChoice> mtcChoices, ltcChoices, ltcInChoices, mtcInChoices;
            juce::Viewport viewport;
            juce::Component inner;
            juce::Label rateLabel, mtcLabel, ltcLabel, levelLabel, levelUnit, carriesOnly, late;
            juce::ComboBox rate, mtc, ltc;
            juce::TextEditor level;
            juce::Label comingIn, ltcInLabel, mtcInLabel, ltcHeard, mtcHeard;
            juce::ComboBox ltcIn, mtcIn;
            MenuHold rateHold, mtcHold, ltcHold, ltcInHold, mtcInHold;
            Number tolerance, jumpPast, catchUp, crossfade;
            Number tempo, beatsPerBar;      ///< the beat grid's rows (namespace draft §122)
        };

        /*  THIS COMPUTER IN A PAIR (namespace draft §58, RD.11; the author's
            AGP): a main and a backup each playing the show from its own copy of
            the show folder, through its own interface, the sound and the
            pictures changed over downstream on a console or a matrix - and this
            tab is where each computer is told which it is, where the other one
            is, and how long a silence loses it.

            THE MACHINE'S, NOT THE SHOW'S (AGC, AGP): the three settings are
            `pair.setRole`, `pair.setPeers` and `pair.setTimeout`, each written to
            pairing.xml in Go.dot's own folder - never a `node.set`, never a
            step of undo, never carried by a show copied to the other computer -
            and the tab says so first, because every other tab here is the show.
            Each lands at once, as the Playback tab's numbers do; nothing waits
            for Apply.

            UNDER THEM, THE OPERATOR'S FIVE, each a button and the one command
            it names, greyed where the engine would refuse it, with why beside it
            in words (§4.8) - and what it does beside it where it would be taken.
            The same five are in the Show menu (Show > Redundancy), which the
            lock does not grey as it greys this window's tabs. AND THEN WHAT THE
            PAIR SAYS NOW, read-only and live: the words model/Pair.h makes of
            the rows under `/godot/pair`, a line each - the seat, the other
            computer, the timing, the jump a changeover makes, in step, the same
            show, what went down the link. */
        class RedundancyPage final : public juce::Component
        {
        public:
            RedundancyPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : send (std::move (dispatch)), theme (themeToUse)
            {
                namespace words = model::pairWords;

                viewport.setViewedComponent (&inner, false);
                viewport.setScrollBarsShown (true, false);
                addAndMakeVisible (viewport);

                intro.setText ("These settings belong to this computer, not to the show: Go.dot keeps them in its own"
                               " folder, so a show copied to the other computer leaves them behind, and each computer"
                               " is set here on its own. Each needs its own copy of the show folder - sounds and movies"
                               " included, since files never travel between the two - and its own interface; the sound"
                               " and the pictures are changed over on a console or a matrix.",
                               juce::dontSendNotification);
                intro.setJustificationType (juce::Justification::topLeft);
                intro.setMinimumHorizontalScale (1.0f);
                intro.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
                inner.addAndMakeVisible (intro);

                for (auto [label, said] : { std::pair { &roleLabel, "This computer is" },
                                            std::pair { &peersLabel, "The other computer's address" },
                                            std::pair { &timeoutLabel, "Link lost after" },
                                            std::pair { &timeoutUnit, "s" } })
                {
                    label->setText (said, juce::dontSendNotification);
                    inner.addAndMakeVisible (*label);
                }

                role.addItem (words::notPaired, 1);
                role.addItem (words::mainRole, 2);
                role.addItem (words::backupRole, 3);
                role.setTitle (roleLabel.getText());
                role.onChange = [this] { commitRole(); };
                inner.addAndMakeVisible (role);

                peers.setJustification (juce::Justification::centredLeft);
                peers.setTitle (peersLabel.getText());
                peers.onReturnKey = [this] { commitPeers(); };
                peers.onFocusLost = [this] { commitPeers(); };
                inner.addAndMakeVisible (peers);

                timeout.setJustification (juce::Justification::centredLeft);
                timeout.setInputRestrictions (5, "0123456789.,");
                timeout.setTitle (timeoutLabel.getText());
                timeout.onReturnKey = [this] { commitTimeout(); };
                timeout.onFocusLost = [this] { commitTimeout(); };
                inner.addAndMakeVisible (timeout);

                peersExplanation.setText ("Where to find it on the network, as host:port - the port left off is 5010."
                                          " Two addresses with a space between them, for two networks between the"
                                          " computers: the link is lost only when both are silent.",
                                          juce::dontSendNotification);
                timeoutExplanation.setText ("How long the other computer may be silent before the link counts as lost"
                                            " - and a backup that follows takes over. From 0.1 to 30 seconds.",
                                            juce::dontSendNotification);

                for (auto* explanation : { &peersExplanation, &timeoutExplanation })
                {
                    //  Wrapped, never squeezed onto one line.
                    explanation->setJustificationType (juce::Justification::topLeft);
                    explanation->setMinimumHorizontalScale (1.0f);
                    explanation->setColour (juce::Label::textColourId, Look::colour (theme, "ink-dim"));
                    inner.addAndMakeVisible (*explanation);
                }

                for (auto [heading, said] : { std::pair { &nowHeading, "Now" },
                                              std::pair { &actsHeading, "What this computer can do now" } })
                {
                    heading->setText (said, juce::dontSendNotification);
                    heading->setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
                    heading->setFont (Look::font (theme, 15.0f));
                    inner.addAndMakeVisible (*heading);
                }

                for (auto& row : rows)
                {
                    row.label.setColour (juce::Label::textColourId, Look::colour (theme, "ink-dim"));
                    row.label.setJustificationType (juce::Justification::topLeft);
                    row.label.setMinimumHorizontalScale (1.0f);
                    row.value.setJustificationType (juce::Justification::topLeft);
                    row.value.setMinimumHorizontalScale (1.0f);
                    inner.addChildComponent (row.label);
                    inner.addChildComponent (row.value);
                }

                const model::PairAct order[] { model::PairAct::takeOver, model::PairAct::handOver,
                                               model::PairAct::keep, model::PairAct::realign,
                                               model::PairAct::adoptShow };

                for (std::size_t at = 0; at < acts.size(); ++at)
                {
                    auto& act = acts[at];
                    act.act = order[at];
                    act.button.setWantsKeyboardFocus (false);
                    act.button.onClick = [this, what = act.act] { if (send) send (model::eventFor (what)); };
                    act.words.setJustificationType (juce::Justification::centredLeft);
                    act.words.setMinimumHorizontalScale (1.0f);
                    inner.addAndMakeVisible (act.button);
                    inner.addAndMakeVisible (act.words);
                }

                show ({});
            }

            void show (const model::PairReading& pair)
            {
                const auto first = ! shownOnce;
                shownOnce = true;
                shown = pair;

                const auto roleId = pair.role == "main" ? 2 : pair.role == "backup" ? 3 : pair.role == "none" ? 1 : 0;

                //  Not while its list is open under the hand, nor just after a pick (MenuHold.h).
                if (! roleHold.holds (role) && role.getSelectedId() != roleId)
                    role.setSelectedId (roleId, juce::dontSendNotification);

                /*  Not while it is being typed into, or a refresh at the window's
                    rate would take the caret back on every keystroke - the
                    Playback tab's rule. */
                for (auto [box, now] : { std::pair { &peers, &pair.peers }, std::pair { &timeout, &pair.timeout } })
                    if (! box->hasKeyboardFocus (true) && box->getText() != juce::String (*now))
                        box->setText (juce::String (*now), juce::dontSendNotification);

                auto moved = first;
                const auto said = pair.lines();

                for (std::size_t at = 0; at < rows.size(); ++at)
                {
                    auto& row = rows[at];
                    const auto here = at < said.size();
                    const auto label = here ? juce::String (said[at].label) : juce::String();
                    const auto value = here ? juce::String (said[at].value) : juce::String();

                    if (row.label.getText() != label || row.value.getText() != value || row.label.isVisible() != here)
                    {
                        row.label.setText (label, juce::dontSendNotification);
                        row.value.setText (value, juce::dontSendNotification);
                        row.value.setTooltip (value);
                        row.label.setVisible (here);
                        row.value.setVisible (here);
                        moved = true;
                    }
                }

                for (auto& act : acts)
                {
                    const auto offered = pair.offer (act.act);
                    const auto caption = juce::String (pair.buttonWords (act.act));
                    const auto why = juce::String (offered.words);

                    if (act.button.getButtonText() != caption)
                        act.button.setButtonText (caption);

                    if (act.button.isEnabled() != offered.open)
                        act.button.setEnabled (offered.open);

                    if (act.words.getText() != why)
                    {
                        act.words.setText (why, juce::dontSendNotification);
                        act.words.setTooltip (why);
                    }

                    //  What it would do in the reading ink; why it will not, quieter.
                    act.words.setColour (juce::Label::textColourId,
                                         Look::colour (theme, offered.open ? "ink" : "ink-faint"));
                }

                if (moved)
                    layOut();
            }

            void resized() override
            {
                viewport.setBounds (getLocalBounds());
                layOut();
            }

        private:
            /*  A LINE AS TALL AS ITS WORDS NEED: a value is a sentence, sometimes
                two, and is wrapped rather than squeezed - at most three lines,
                the whole of it on hover. */
            static int heightFor (const juce::Label& label, int width)
            {
                const auto font = label.getFont();
                const auto wide = juce::GlyphArrangement::getStringWidthInt (font, label.getText());
                const auto lines = juce::jlimit (1, 3, width > 0 ? (wide + width - 1) / width : 1);

                return juce::roundToInt (font.getHeight() * static_cast<float> (lines)) + 8;
            }

            void layOut()
            {
                const auto width = juce::jmax (300, viewport.getWidth() - viewport.getScrollBarThickness());
                auto area = juce::Rectangle<int> (0, 0, width, 10000).reduced (22);

                intro.setBounds (area.removeFromTop (heightFor (intro, area.getWidth()) + 6));
                area.removeFromTop (10);

                const auto setting = [&area] (juce::Label& label, juce::Component& control, int controlWidth)
                {
                    auto line = area.removeFromTop (30);
                    label.setBounds (line.removeFromLeft (230));
                    control.setBounds (line.removeFromLeft (controlWidth).reduced (0, 2));
                    return line;
                };

                setting (roleLabel, role, 220);
                area.removeFromTop (10);

                setting (peersLabel, peers, 420);
                peersExplanation.setBounds (area.removeFromTop (heightFor (peersExplanation, area.getWidth() - 234))
                                              .withTrimmedLeft (234));
                area.removeFromTop (6);

                auto timeoutLine = setting (timeoutLabel, timeout, 70);
                timeoutLine.removeFromLeft (6);
                timeoutUnit.setBounds (timeoutLine.removeFromLeft (30));
                timeoutExplanation.setBounds (area.removeFromTop (heightFor (timeoutExplanation, area.getWidth() - 234))
                                                .withTrimmedLeft (234));

                /*  THE FIVE BEFORE THE READOUT: what an operator reaches for when
                    the other computer misbehaves is in view when the tab opens,
                    and the numbers under it are for whoever has time to read. */
                area.removeFromTop (16);
                actsHeading.setBounds (area.removeFromTop (28));

                for (auto& act : acts)
                {
                    auto line = area.removeFromTop (34);
                    act.button.setBounds (line.removeFromLeft (220).reduced (0, 3));
                    line.removeFromLeft (14);
                    act.words.setBounds (line);
                }

                area.removeFromTop (16);
                nowHeading.setBounds (area.removeFromTop (28));

                for (auto& row : rows)
                {
                    if (! row.label.isVisible())
                    {
                        row.label.setBounds ({});
                        row.value.setBounds ({});
                        continue;
                    }

                    const auto valueWidth = area.getWidth() - 204;
                    auto line = area.removeFromTop (heightFor (row.value, valueWidth));
                    row.label.setBounds (line.removeFromLeft (200));
                    line.removeFromLeft (4);
                    row.value.setBounds (line);
                }

                inner.setSize (width, area.getY() + 22);
            }

            void commitRole()
            {
                const auto id = role.getSelectedId();
                const char* word = id == 1 ? "none" : id == 2 ? "main" : id == 3 ? "backup" : nullptr;

                if (send && word != nullptr && shown.role != word)
                    send (gesture::setPairRole (word));
            }

            void commitPeers()
            {
                /*  AS TYPED: the engine reads it - spaces or commas between two,
                    the port left off - and answers with what it took, `host:port`
                    each, which this box then shows; a typing it cannot read is
                    refused `bad-value`, said on the transport's line. */
                const auto typed = peers.getText().trim().toStdString();

                if (send && typed != shown.peers)
                    send (gesture::setPairPeers (typed));
            }

            void commitTimeout()
            {
                /*  A COMMA IS A DECIMAL POINT HERE, as on the Playback tab: the
                    engine reads its own text, never the locale's. */
                const auto typed = timeout.getText().trim().replaceCharacter (',', '.').toStdString();
                const auto value = osc::parseDouble (typed);

                if (! send || ! value || std::abs (*value - osc::parseDouble (shown.timeout).value_or (-1.0)) < 1.0e-9)
                    return;

                send (gesture::setPairTimeout (*value));
            }

            struct Row
            {
                juce::Label label, value;
            };

            struct Act
            {
                model::PairAct act = model::PairAct::takeOver;
                juce::TextButton button;
                juce::Label words;
            };

            std::function<void (Event)> send;
            model::Theme theme;
            model::PairReading shown;
            bool shownOnce = false;

            juce::Viewport viewport;
            juce::Component inner;
            juce::Label intro, roleLabel, peersLabel, timeoutLabel, timeoutUnit, peersExplanation, timeoutExplanation,
                        nowHeading, actsHeading;
            juce::ComboBox role;
            MenuHold roleHold;
            juce::TextEditor peers, timeout;

            //  As many as `PairReading::lines` says at most; the ones a seat does not use, hidden.
            std::array<Row, 14> rows;
            std::array<Act, 5> acts;
        };

        /*  A DEVICE MENU THAT LOOKS AGAIN BEFORE IT OPENS (author, 2026-10-15:
            "Can the screen detection, MIDI detection, Audio device detection
            happen in the Show Settings panel when clicking on the drop down
            menu again and not just when the program starts?"): what was
            plugged in since the list was last filled is in it the moment it
            opens, as Rescan interfaces would have put it there. Listing reads
            what the system says is installed and opens no device - for ASIO,
            the registry - so the interface that is playing goes on playing. */
        class DeviceBox final : public juce::ComboBox
        {
        public:
            std::function<void()> beforePopup;

            void showPopup() override
            {
                if (beforePopup)
                    beforePopup();

                juce::ComboBox::showPopup();
            }
        };

        /*  WHERE EACH PAGE SITS, AND WHAT IT IS FOR: the table moved to
            model/SettingsPages.h (namespace draft §159.6) so an agent reads the
            same sentences the window shows; the order, the sections and the
            words are decided there. */
        using PageWords = model::settingsPages::PageWords;

        namespace pageName = model::settingsPages;

        constexpr const char* gettingStartedName = pageName::gettingStarted;

        /*  The page the window opens on: what a show is set up with first
            (author, 2026-09-30, "Audio stays the tab the window opens on"),
            although its section is the second. */
        constexpr const char* openingPage = pageName::audioInterface;

        constexpr const auto& pageWords = pageName::pageTable;

        /*  A section's heading, in the list down the left and on Getting
            started alike: small capitals in the dim ink, as the page's pane
            headings are drawn. */
        juce::Font headingFont (const model::Theme& theme)
        {
            return Look::font (theme, 12.0f).boldened().withExtraKerningFactor (0.06f);
        }

        /*  THE PAGES, ONE SHOWING AT A TIME: a strip of tabs with no strip,
            the list down the left being what moves it. It keeps JUCE's own
            rule that a page is a live child only while it shows - which is
            what stops a held output test when its page is left - and it is
            framed whole, since no tab bar draws its top edge any more. */
        class Pages final : public juce::TabbedComponent
        {
        public:
            Pages() : juce::TabbedComponent (juce::TabbedButtonBar::TabsAtTop)
            {
                setTabBarDepth (0);
                setOutline (0);
                getTabbedButtonBar().setVisible (false);
            }

            std::function<void (const juce::String&)> changed;

            void currentTabChanged (int, const juce::String& name) override
            {
                if (changed)
                    changed (name);
            }

            void paintOverChildren (juce::Graphics& g) override
            {
                g.setColour (findColour (juce::TabbedComponent::outlineColourId));
                g.drawRect (getLocalBounds());
            }
        };

        /*  THE LIST DOWN THE LEFT (author, 2026-10-15, choosing it over a
            second strip of tabs): every page one click away, and all of them
            in sight at once. A section's heading goes to its first page; a
            section of one page is its heading alone. The page showing has a
            bar down its row's edge and a raised panel behind it, and its
            section's heading is lit - a shape and a place as well as a
            colour (§4.8). It scrolls when the window is shorter than it. */
        class PageList final : public juce::Component
        {
        public:
            PageList (const model::Theme& themeToUse, std::function<void (const juce::String&)> goToPage)
                : goTo (std::move (goToPage))
            {
                const Style style { Look::colour (themeToUse, "ink"), Look::colour (themeToUse, "ink-dim"),
                                    Look::colour (themeToUse, "panel-high"), Look::colour (themeToUse, "picked"),
                                    Look::colour (themeToUse, "failed"),
                                    Look::font (themeToUse, 15.0f), headingFont (themeToUse) };
                std::string_view section;

                for (const auto& page : pageWords)
                {
                    const auto alone = std::string_view (page.section) == page.name;

                    if (page.section != section)
                    {
                        section = page.section;
                        add (style, page.section, page.section, page.name, alone ? page.name : "", true);

                        if (alone)
                            continue;
                    }

                    add (style, page.name, page.section, page.name, page.name, false);
                }

                /*  NEVER THE KEYBOARD'S: always showing, and the first thing in
                    the window, so a viewport wanting focus (JUCE's default)
                    would take it from the page whenever the window comes
                    forward - and a patch matrix losing focus stops its test. */
                viewport.setViewedComponent (&inner, false);
                viewport.setScrollBarsShown (true, false);
                viewport.setWantsKeyboardFocus (false);
                addAndMakeVisible (viewport);
                setComponentID ("pageList");
            }

            /*  The page now showing, marked; its section's heading lit. */
            void showing (const juce::String& name)
            {
                juce::String section;

                for (const auto& page : pageWords)
                    if (name == page.name)
                        section = page.section;

                for (auto& entry : entries)
                {
                    entry->setToggleState (entry->marks.isNotEmpty() && entry->marks == name, juce::dontSendNotification);
                    entry->lit = entry->heading && entry->section == section;
                    entry->repaint();
                }
            }

            /*  WHAT IS MISSING, PAGE BY PAGE (author, 2026-10-15: "In the Show
                settings, mark sections or tabs with problems"; namespace draft
                §64): a page with a problem wears the warning shape and how many
                at its row's end, its sentences as its tooltip, and its section's
                heading wears the sum - so a shut eye on the list finds where to
                look. The shape and the number say it, the colour a third time
                (§4.8). */
            void setProblems (const std::vector<model::PageProblems>& pages)
            {
                const auto sectionOf = [] (const std::string& name)
                {
                    for (const auto& page : pageWords)
                        if (name == page.name)
                            return juce::String (page.section);

                    return juce::String();
                };

                for (auto& entry : entries)
                {
                    auto count = 0;
                    juce::StringArray said;

                    for (const auto& page : pages)
                    {
                        const auto mine = entry->marks.isNotEmpty() ? entry->marks == juce::String (page.page)
                                                                    : entry->heading && entry->section == sectionOf (page.page);

                        if (! mine || page.page.empty())
                            continue;

                        count += static_cast<int> (page.sentences.size());

                        for (const auto& sentence : page.sentences)
                            said.add (juce::String::fromUTF8 (sentence.c_str()));
                    }

                    if (count != entry->problems)
                    {
                        entry->problems = count;
                        entry->repaint();
                    }

                    entry->setTooltip (said.size() > 8 ? said.joinIntoString ("\n", 0, 8) + "\nand "
                                                           + juce::String (said.size() - 8) + " more"
                                                       : said.joinIntoString ("\n"));
                }
            }

            void resized() override
            {
                viewport.setBounds (getLocalBounds());

                auto height = 0;
                for (const auto& entry : entries)
                    height += rowHeight (*entry);

                const auto width = viewport.getWidth() - (height > viewport.getHeight() ? viewport.getScrollBarThickness() : 0);
                auto y = 0;

                for (auto& entry : entries)
                {
                    const auto tall = rowHeight (*entry);
                    entry->setBounds (0, y + tall - rowOf (*entry), width, rowOf (*entry));
                    y += tall;
                }

                inner.setSize (width, y + 6);
            }

        private:
            struct Style
            {
                juce::Colour ink, dim, raised, picked, failed;
                juce::Font entryType, headingType;
            };

            class Entry final : public juce::Button
            {
            public:
                Entry (const Style& styleToUse, const juce::String& words, bool headingToUse)
                    : juce::Button (words), heading (headingToUse), style (styleToUse)
                {
                    setWantsKeyboardFocus (false);
                }

                const bool heading;
                juce::String section, goesTo, marks;
                bool lit = false;

                //  How many problems the page has, or its section's pages for a heading (§64).
                int problems = 0;

                void paintButton (juce::Graphics& g, bool over, bool down) override
                {
                    auto area = getLocalBounds();
                    const auto alpha = isEnabled() ? 1.0f : 0.45f;

                    if (getToggleState())
                    {
                        g.setColour (style.raised.withMultipliedAlpha (alpha));
                        g.fillRect (area);
                        g.setColour (style.picked.withMultipliedAlpha (alpha));
                        g.fillRect (area.removeFromLeft (3));
                    }
                    else if (isEnabled() && (over || down))
                    {
                        g.setColour (style.raised.withMultipliedAlpha (0.6f));
                        g.fillRect (area);
                    }

                    auto words = getLocalBounds().withTrimmedLeft (heading ? 12 : 26).withTrimmedRight (6);

                    //  A PROBLEM HERE (§64): the warning shape and how many, at the row's end.
                    if (problems > 0)
                    {
                        auto mark = words.removeFromRight (38);
                        const auto count = juce::String (problems);
                        g.setColour (style.failed.withMultipliedAlpha (alpha));
                        g.setFont (style.entryType.withHeight (style.entryType.getHeight() * 0.8f));
                        g.drawText (count, mark.removeFromRight (16), juce::Justification::centredLeft, false);
                        icons::draw (g, model::Icon::warning, mark.removeFromRight (18).toFloat().reduced (2.0f, 4.0f),
                                     style.failed.withMultipliedAlpha (alpha));
                    }

                    const auto bright = getToggleState() || lit || ! heading;
                    g.setColour ((bright ? style.ink : style.dim).withMultipliedAlpha (alpha));
                    g.setFont (heading ? style.headingType : style.entryType);
                    g.drawText (heading ? getButtonText().toUpperCase() : getButtonText(),
                                words, juce::Justification::centredLeft, true);
                }

            private:
                const Style style;
            };

            void add (const Style& style, const char* words, const char* section, const char* goesTo,
                      const char* marks, bool heading)
            {
                auto entry = std::make_unique<Entry> (style, words, heading);
                entry->section = section;
                entry->goesTo = goesTo;
                entry->marks = marks;
                entry->onClick = [this, page = entry->goesTo] { if (goTo) goTo (page); };
                inner.addAndMakeVisible (*entry);
                entries.push_back (std::move (entry));
            }

            //  A row's own height, and the room above it: a heading after the first stands clear of the section before.
            static int rowOf (const Entry& entry)  { return entry.heading ? 28 : 27; }
            int rowHeight (const Entry& entry) const
            {
                return rowOf (entry) + (entry.heading && &entry != entries.front().get() ? 10 : 0);
            }

            std::function<void (const juce::String&)> goTo;
            juce::Viewport viewport;
            juce::Component inner;
            std::vector<std::unique_ptr<Entry>> entries;
        };

        /*  WHAT TO DO FIRST, AND WHAT EACH PAGE IS FOR (author, 2026-09-30:
            "Should we add a 'Getting started' tab in the settings window
            explaining what people should do? And what each tab is for..." -
            as the LAST page, so the audio interface stays the first thing the
            window shows).

            Every other page under its section's heading, in the list's order
            (author, 2026-10-15: "Getting started should be reordered and the
            links should match the new layout"), each a button that goes there
            and one sentence on what it holds. Words only: nothing here is a
            setting, and a page that changed the show would be a page this
            list had to explain too. */
        /*  AN AGENT ON THE SHOW (namespace draft §159, MCP.6): the operator's
            two switches - an agent may connect; it may run the show - the
            address to give an agent program, and what the agent has done, each
            step taken back on its own. All of it this computer's, as the
            Redundancy page's is: the switches are named commands (`agent.allow`,
            `agent.allowRun`), machine-local, and the run switch is shut every
            time Go.dot starts (BNU). The words are mine and owed (§159.5). */
        class AgentPage final : public juce::Component
        {
        public:
            AgentPage (const model::Theme& themeToUse, std::function<void (Event)> dispatch)
                : send (std::move (dispatch)), theme (themeToUse)
            {
                namespace words = model::agentWords;

                intro.setText ("An agent program on this computer - Claude, ChatGPT, a code editor's assistant - can"
                               " read this show and edit it through Go.dot's MCP server: make cues, name them, set"
                               " their levels. Its changes are kept apart from yours: your Undo never takes them"
                               " back, and each one can be taken back below. Nothing from another computer can"
                               " connect. These settings belong to this computer, not to the show.",
                               juce::dontSendNotification);

                allowExplanation.setText ("Give the agent program the address below as an MCP server (HTTP). Go.dot"
                                          " remembers this switch on this computer.",
                                          juce::dontSendNotification);

                runExplanation.setText ("GO, Esc and double Esc, the standby, firing a cue: while this is off, the"
                                        " agent can ask for none of them, stops included. It is off every time"
                                        " Go.dot starts, and the main window says so while it is on.",
                                        juce::dontSendNotification);

                stepsHeading.setText ("What the agent did", juce::dontSendNotification);
                stepsHeading.setFont (Look::font (theme, 15.0f));
                stepsHeading.setColour (juce::Label::textColourId, Look::colour (theme, "ink"));

                for (auto* label : { &intro, &allowExplanation, &runExplanation, &state, &refusal, &empty })
                {
                    label->setJustificationType (juce::Justification::topLeft);
                    label->setMinimumHorizontalScale (1.0f);
                    label->setColour (juce::Label::textColourId,
                                      Look::colour (theme, label == &intro || label == &state ? "ink" : "ink-dim"));
                    addAndMakeVisible (*label);
                }

                empty.setText ("Nothing yet.", juce::dontSendNotification);

                allow.setButtonText (words::allow);
                allow.setClickingTogglesState (true);
                allow.onClick = [this] { if (send) send (gesture::allowAgent (allow.getToggleState())); };
                addAndMakeVisible (allow);

                allowRun.setButtonText (words::allowRun);
                allowRun.setClickingTogglesState (true);
                allowRun.onClick = [this] { if (send) send (gesture::allowAgentRun (allowRun.getToggleState())); };
                addAndMakeVisible (allowRun);

                address.setReadOnly (true);
                address.setTitle ("Address for an agent program");
                address.setJustification (juce::Justification::centredLeft);
                addAndMakeVisible (address);

                copy.setButtonText ("Copy");
                copy.onClick = [this] { juce::SystemClipboard::copyTextToClipboard (address.getText()); };
                addAndMakeVisible (copy);

                list.setViewedComponent (&listInner, false);
                list.setScrollBarsShown (true, false);
                list.setWantsKeyboardFocus (false);
                addAndMakeVisible (list);
                addAndMakeVisible (stepsHeading);

                show ({});
            }

            void show (const model::AgentReading& reading)
            {
                allow.setToggleState (reading.server != "off", juce::dontSendNotification);
                allowRun.setToggleState (reading.runAllowed, juce::dontSendNotification);
                allowRun.setEnabled (reading.listening() || reading.runAllowed);

                state.setText (reading.state(), juce::dontSendNotification);
                address.setText (reading.address(), juce::dontSendNotification);
                copy.setEnabled (reading.listening());

                refusal.setText (reading.lastRefusal.empty() ? juce::String()
                                                             : juce::String ("Not taken back - ")
                                                                 + juce::String::fromUTF8 (reading.lastRefusal.c_str()),
                                 juce::dontSendNotification);

                std::string key;

                for (const auto& step : reading.steps)
                    key += std::to_string (step.number) + (step.undone ? "u " : " ");

                if (key != shownKey)
                {
                    shownKey = key;
                    rebuild (reading.steps);
                }

                empty.setVisible (reading.steps.empty());
            }

            void resized() override
            {
                auto area = getLocalBounds().reduced (22);

                intro.setBounds (area.removeFromTop (70));
                area.removeFromTop (8);

                allow.setBounds (area.removeFromTop (28));
                allowExplanation.setBounds (area.removeFromTop (22).withTrimmedLeft (4));
                state.setBounds (area.removeFromTop (22).withTrimmedLeft (4));

                {
                    auto line = area.removeFromTop (28).withTrimmedLeft (4);
                    copy.setBounds (line.removeFromRight (80).reduced (0, 2));
                    line.removeFromRight (8);
                    address.setBounds (line.reduced (0, 2));
                }

                area.removeFromTop (16);
                allowRun.setBounds (area.removeFromTop (28));
                runExplanation.setBounds (area.removeFromTop (40).withTrimmedLeft (4));

                area.removeFromTop (16);
                stepsHeading.setBounds (area.removeFromTop (24));
                /*  One line for the two: there is nothing to refuse while
                    nothing has been done. */
                const auto said = area.removeFromTop (22);
                refusal.setBounds (said);
                empty.setBounds (said);
                list.setBounds (area);
                layoutRows();
            }

        private:
            struct Row
            {
                juce::Label words;
                juce::TextButton takeBack;
            };

            void rebuild (const std::vector<model::AgentReading::Step>& steps)
            {
                rows.clear();

                for (const auto& step : steps)
                {
                    auto row = std::make_unique<Row>();
                    row->words.setText (juce::String::fromUTF8 (model::describeAgentStep (step).c_str()),
                                        juce::dontSendNotification);
                    row->words.setColour (juce::Label::textColourId,
                                          Look::colour (theme, step.undone ? "ink-dim" : "ink"));
                    row->takeBack.setButtonText (model::agentWords::takeBack);
                    row->takeBack.setVisible (! step.undone);
                    row->takeBack.onClick = [this, number = step.number]
                    {
                        if (send)
                            send (gesture::undoAgentStep (number));
                    };

                    listInner.addAndMakeVisible (row->words);
                    listInner.addChildComponent (row->takeBack);
                    rows.push_back (std::move (row));
                }

                layoutRows();
            }

            void layoutRows()
            {
                const auto width = juce::jmax (200, list.getWidth() - list.getScrollBarThickness());
                constexpr int rowHeight = 26;

                listInner.setSize (width, rowHeight * static_cast<int> (rows.size()));

                for (std::size_t at = 0; at < rows.size(); ++at)
                {
                    auto line = juce::Rectangle<int> (0, rowHeight * static_cast<int> (at), width, rowHeight);
                    rows[at]->takeBack.setBounds (line.removeFromRight (100).reduced (0, 2));
                    rows[at]->words.setBounds (line);
                }
            }

            std::function<void (Event)> send;
            const model::Theme& theme;

            juce::Label intro, allowExplanation, runExplanation, state, stepsHeading, refusal, empty;
            juce::ToggleButton allow, allowRun;
            juce::TextEditor address;
            juce::TextButton copy;
            juce::Viewport list;
            juce::Component listInner;
            std::vector<std::unique_ptr<Row>> rows;
            std::string shownKey { "-" };
        };

        class GettingStartedPage final : public juce::Component
        {
        public:
            GettingStartedPage (const model::Theme& themeToUse, std::function<void (const juce::String&)> goToTab)
                : goTo (std::move (goToTab))
            {
                intro.setText ("A show needs to know what it plays through before it plays anything: begin with"
                               " Audio interface, under Audio. Then work down this list once for each show -"
                               " everything on these tabs is saved with it but Redundancy, which is this"
                               " computer's, so a show carried to another machine only needs its audio interface"
                               " and patches looked at again. The tabs with nothing for your show can be left as"
                               " they are.",
                               juce::dontSendNotification);

                outro.setText ("Then close this window and build the show: the Add row over the cue list makes"
                               " cues, a sound file dropped on the list becomes an audio cue, and Space is GO."
                               " Show settings... in the Show menu brings this window back.",
                               juce::dontSendNotification);

                std::string_view section;

                for (const auto& page : pageWords)
                {
                    if (page.what == nullptr)
                        continue;

                    if (page.section != section)
                    {
                        section = page.section;

                        auto heading = std::make_unique<juce::Label>();
                        heading->setText (juce::String (page.section).toUpperCase(), juce::dontSendNotification);
                        heading->setFont (headingFont (themeToUse));
                        heading->setJustificationType (juce::Justification::bottomLeft);
                        heading->setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));
                        heading->setBorderSize ({});
                        inner.addAndMakeVisible (*heading);
                        rows.push_back ({ std::move (heading), nullptr });
                    }

                    auto step = std::make_unique<Step>();
                    step->go.setButtonText (page.name);
                    step->go.setTooltip (juce::String ("Go to the ") + page.name + " tab");
                    step->go.setWantsKeyboardFocus (false);
                    step->go.onClick = [this, tab = juce::String (page.name)] { if (goTo) goTo (tab); };

                    step->what.setText (page.what, juce::dontSendNotification);
                    step->what.setJustificationType (juce::Justification::centredLeft);
                    step->what.setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink-dim"));
                    step->what.setMinimumHorizontalScale (1.0f);

                    inner.addAndMakeVisible (step->go);
                    inner.addAndMakeVisible (step->what);
                    rows.push_back ({ nullptr, std::move (step) });
                }

                for (auto* words : { &intro, &outro })
                {
                    words->setJustificationType (juce::Justification::topLeft);
                    words->setColour (juce::Label::textColourId, Look::colour (themeToUse, "ink"));
                    inner.addAndMakeVisible (*words);
                }

                /*  IT SCROLLS, because it is taller than the window opens at
                    and the last words are the ones that say what to do next
                    (author, looking at it: the last button squashed and the
                    closing sentence gone). */
                viewport.setViewedComponent (&inner, false);
                viewport.setScrollBarsShown (true, false);
                addAndMakeVisible (viewport);
            }

            void resized() override
            {
                viewport.setBounds (getLocalBounds());

                const auto width = juce::jmax (300, viewport.getWidth() - viewport.getScrollBarThickness());
                auto area = juce::Rectangle<int> (0, 0, width, 10000).reduced (22);

                intro.setBounds (area.removeFromTop (heightOf (intro, area.getWidth())));
                area.removeFromTop (4);

                for (auto& row : rows)
                {
                    if (row.heading != nullptr)
                    {
                        row.heading->setBounds (area.removeFromTop (30).withTrimmedBottom (4));
                        continue;
                    }

                    auto line = area.removeFromTop (34);
                    row.step->go.setBounds (line.removeFromLeft (140).reduced (0, 3));
                    line.removeFromLeft (14);
                    row.step->what.setBounds (line);
                }

                area.removeFromTop (12);
                outro.setBounds (area.removeFromTop (heightOf (outro, area.getWidth())));

                inner.setSize (width, outro.getBottom() + 22);
            }

        private:
            struct Step
            {
                juce::TextButton go;
                juce::Label what;
            };

            //  A heading, or a page's button and its sentence.
            struct Row
            {
                std::unique_ptr<juce::Label> heading;
                std::unique_ptr<Step> step;
            };

            /*  As tall as its words need at this width, wrapped rather than
                squeezed: the opening paragraph is longer than it was. */
            static int heightOf (const juce::Label& label, int width)
            {
                const auto font = label.getFont();
                const auto wide = juce::GlyphArrangement::getStringWidthInt (font, label.getText());
                const auto usable = juce::jmax (100, width - 60);     // what wrapping at words wastes
                const auto lines = juce::jmax (1, (wide + usable - 1) / usable);

                return juce::roundToInt (font.getHeight() * static_cast<float> (lines)) + 12;
            }

            std::function<void (const juce::String&)> goTo;
            juce::Viewport viewport;
            juce::Component inner;
            juce::Label intro, outro;
            std::vector<Row> rows;
        };
    }

    class ShowSettingsWindow::Panel final : public juce::Component
    {
    public:
        Panel (const model::Theme& theme, const tree::TreeSnapshot& snapshot,
               std::function<void (Event)> dispatch, std::function<void()> close)
            : send (std::move (dispatch))
        {
            initial = audio::readAudioSettings ([&] (const std::string& name)
            { return model::text (snapshot, "/godot/audio/" + name); });

            /*  THE DEVICE THAT IS OPEN, WHEN THE SHOW NAMES NONE (author,
                2026-09-25: "the settings panel show the system default" while
                the session ran on the MADIface). A device given on the command
                line (`--device`) is opened without being written into the show,
                so a show with no settings of its own read back here as the
                system default with the interface switched off - and Apply, as
                shown, closed the very device that was playing. The form starts
                from what is running instead, found by name among the drivers
                (names only: no second device is opened to look), and the
                status line says so; Apply and save then keep it with the show. */
            const auto running = model::text (snapshot, "/godot/audio/device");

            if (! initial.enabled && initial.outputDevice.empty() && ! running.empty()
                  && model::text (snapshot, "/godot/audio/status") == "running")
            {
                for (auto* deviceType : devices.getAvailableDeviceTypes())
                {
                    deviceType->scanForDevices();

                    if (deviceType->getDeviceNames (false).contains (juce::String (running)))
                    {
                        initial.enabled = true;
                        initial.deviceType = deviceType->getTypeName().toStdString();
                        initial.outputDevice = running;
                        runningNotSaved = true;
                        break;
                    }
                }

                if (const auto granted = juce::String (model::text (snapshot, "/godot/audio/actualBufferSize")).getIntValue();
                    runningNotSaved && granted > 0)
                    initial.bufferSize = granted;
            }

            readCapabilities (snapshot);
            std::vector<int> in, out;
            audio::readPatch (initial.inputPatch, in); audio::readPatch (initial.outputPatch, out);
            auto minimumOutputs = 2;
            for (const auto* node : snapshot.all())
                if (node->address.starts_with ("/godot/bus/") && node->address.ends_with ("/width"))
                {
                    const auto base = node->address.substr (0, node->address.size() - 6);
                    const auto first = juce::String (model::text (snapshot, base + "/firstChannel")).getIntValue();
                    minimumOutputs = std::max (minimumOutputs, first + juce::String (model::text (node)).getIntValue());
                }
            /*  AS MANY INPUT ROWS AS THE SHOW HAS INPUTS, and none for a show with
                none (the author, 2026-11-23: "channels 1 and 2 in the patch even
                when there aren't any inputs created"). */
            const auto inputRows = model::inputChannelCount (model::readInputs (snapshot));
            if (in.empty()) in = initial.inputDevice.empty() ? std::vector<int> (static_cast<std::size_t> (inputRows), -1)
                                                             : audio::identityPatch (inputRows);
            if (out.empty()) out = audio::identityPatch (minimumOutputs);
            out.resize (std::max (out.size(), static_cast<std::size_t> (minimumOutputs)), -1);
            inputs = std::make_unique<PatchPage> (theme, true, in, send);
            outputs = std::make_unique<PatchPage> (theme, false, out, send);
            outputList = std::make_unique<OutputPage> (theme, send);
            inputList = std::make_unique<InputPage> (theme, send);
            network = std::make_unique<NetworkPage> (theme, send);
            redundancy = std::make_unique<RedundancyPage> (theme, send);
            agentPage = std::make_unique<AgentPage> (theme, send);
            midi = std::make_unique<MidiPage> (theme, send);
            serialPage = std::make_unique<SerialPage> (theme, send);
            bindingsPage = std::make_unique<BindingsPage> (theme, send);
            surfaces = std::make_unique<SurfacesPage> (theme, send);
            plugins = std::make_unique<PluginsPage> (theme, send);
            rackPage = std::make_unique<RackPage> (theme, send);
            video = std::make_unique<VideoPage> (theme, send);

            /*  THE WARPS OVER EVERYTHING (namespace draft §47.12, the author's
                ask): a press on an output's Warp... opens the editor over the
                whole window on the next pass, with that pass's snapshot. */
            video->onWarps = [this] (const std::string& outputId) { pendingWarps = outputId; };
            warpTheme = theme;
            templates = std::make_unique<TemplatesPage> (theme, send);
            timecode = std::make_unique<TimecodePage> (theme, send);
            playback = std::make_unique<PlaybackPage> (theme, send);

            /*  A page is found by its name, from Getting started and from the
                list down the left alike, so neither can come apart from the
                pages when one moves. */
            gettingStarted = std::make_unique<GettingStartedPage> (theme, [this] (const juce::String& name) { showPage (name); });
            pageList = std::make_unique<PageList> (theme, [this] (const juce::String& name) { showPage (name); });
            tabs.changed = [this] (const juce::String& name) { pageList->showing (name); };

            /*  THE FIRST HAND EDIT OF THE OUTPUT PATCH IS WHAT SETTLES IT
                (PRD §6.2). Sent BEFORE the edit lands, so that the engine's own
                rule - a layout command materialises the patch it had before
                repacking - sees a settled show and keeps every output where it
                is. The other way it settles is the engine's: the first media
                run that launches with audio says so. */
            outputs->edited = [this]
            {
                if (! settled)
                {
                    settled = true;
                    send (gesture::setPatchSettled (true));
                }
            };

            outputs->follow = [this]
            {
                settled = false;
                send (gesture::setPatchSettled (false));
            };

            /*  AND THE INPUT PATCH THE SAME WAY (Phase 9b): it follows the
                named inputs until the first hand edit, and 1:1 hands it back. */
            inputs->edited = [this]
            {
                if (! inputSettled)
                {
                    inputSettled = true;
                    send (gesture::setInputPatchSettled (true));
                }
            };

            inputs->follow = [this]
            {
                inputSettled = false;
                send (gesture::setInputPatchSettled (false));
            };

            addAndMakeVisible (*pageList);
            addAndMakeVisible (tabs);

            /*  IN THE TABLE'S ORDER, each page found by its name (`pageWords`,
                above): the sections and their order are decided there. The
                audio interface's page is "Audio interface" and no longer
                "Audio", which names its section now (author, 2026-10-15). */
            const std::map<std::string_view, juce::Component*> pageFor {
                { pageName::playback, playback.get() }, { pageName::templates, templates.get() },
                { pageName::redundancy, redundancy.get() },
                { pageName::audioInterface, &interfacePage }, { pageName::outputs, outputList.get() },
                { pageName::outputPatch, outputs.get() }, { pageName::inputs, inputList.get() },
                { pageName::inputPatch, inputs.get() }, { pageName::rack, rackPage.get() }, { pageName::plugins, plugins.get() },
                { pageName::video, video.get() },
                { pageName::network, network.get() }, { pageName::midi, midi.get() }, { pageName::surfaces, surfaces.get() },
                { pageName::timecode, timecode.get() }, { pageName::serial, serialPage.get() },
                { pageName::bindings, bindingsPage.get() }, { pageName::agent, agentPage.get() },
                { pageName::gettingStarted, gettingStarted.get() },
            };

            const auto background = Look::colour (theme, "panel");

            for (const auto& page : pageWords)
            {
                const auto found = pageFor.find (page.name);
                jassert (found != pageFor.end());

                if (found != pageFor.end())
                    tabs.addTab (page.name, background, found->second, false);
            }

            showPage (openingPage);

            for (auto* component : std::initializer_list<juce::Component*> { &enabled, &type, &output, &input,
                     &buffer, &typeLabel, &outputLabel, &inputLabel, &bufferLabel, &rate, &explanation, &rescan })
                interfacePage.addAndMakeVisible (*component);
            enabled.setToggleState (initial.enabled, juce::dontSendNotification);
            typeLabel.setText ("Audio system", juce::dontSendNotification);
            outputLabel.setText ("Output interface", juce::dontSendNotification);
            inputLabel.setText ("Input interface", juce::dontSendNotification);
            bufferLabel.setText ("Buffer size", juce::dontSendNotification);
            buffer.setTooltip ("Use the device default, a supported size from the active interface, or enter a requested size in samples.");
            explanation.setText ("Sample rate follows the interface clock.\nName the show's inputs on the Inputs tab; the input patch maps them to the interface's channels.", juce::dontSendNotification);
            explanation.setJustificationType (juce::Justification::topLeft);
            type.onChange = [this] { fillDevices ({}, {}); };
            output.onChange = [this] { capabilities(); };
            input.onChange = [this] { capabilities(); };
            rescan.onClick = [this] { fillTypes (type.getText(), deviceName (output), deviceName (input)); };
            output.beforePopup = [this] { fillDevices (deviceName (output), deviceName (input)); };
            input.beforePopup = [this] { fillDevices (deviceName (output), deviceName (input)); };
            output.setComponentID ("outputInterface");
            input.setComponentID ("inputInterface");
            fillTypes (juce::String (initial.deviceType), juce::String (initial.outputDevice), juce::String (initial.inputDevice));
            buffer.setText (initial.bufferSize == 0 ? "Device default" : juce::String (initial.bufferSize), juce::dontSendNotification);
            for (auto* component : std::initializer_list<juce::Component*> { &save, &defaults, &status, &apply, &cancel })
                addAndMakeVisible (*component);
            save.setToggleState (true, juce::dontSendNotification);
            save.setTooltip ("Save the show, including any other unsaved edits, after audio settings apply successfully.");
            apply.onClick = [this] { applySettings(); };
            cancel.onClick = std::move (close);
            setSize (880, 610);
            refresh (snapshot);

            if (runningNotSaved)
                status.setText ("This session opened " + juce::String (running) + " from the command line; the show's"
                                " own settings name no interface. Apply and save to keep it with the show.",
                                juce::dontSendNotification);
        }

        void refresh (const tree::TreeSnapshot& snapshot, bool pages = true)
        {
            outputs->observeTest (juce::String (model::text (snapshot, "/godot/audio/testType")).getIntValue());

            /*  THE PAGES ARE NOT READ WHILE THE WINDOW IS CLOSED (audit
                2026-12-02): made on first open and only hidden when closed, it
                re-read the whole show 25 times a second for nobody for the
                rest of the session. What follows - an Apply or a save under
                way, the status line - goes on while closed; the window reads
                its pages again as it is opened. */
            if (pages)
                readPages (snapshot);

            if (readCapabilities (snapshot)) capabilities();
            const auto state = model::text (snapshot, "/godot/audio/settingsStatus");
            const auto error = model::text (snapshot, "/godot/audio/settingsError");
            const auto errors = model::text (snapshot, "/godot/engine/errorCount");
            if (waiting && errors != errorCountAtApply
                && model::text (snapshot, "/godot/engine/lastError").find ("audio.setup") != std::string::npos)
            {
                waiting = false; saveAfterApply = false; defaultsAfterApply = false;
                status.setText (juce::String (model::text (snapshot, "/godot/engine/lastError")), juce::dontSendNotification);
            }
            if (waiting && state == "applying") sawApplying = true;
            if (waiting && (sawApplying || model::text (snapshot, "/godot/audio/settingsRevision") != sequenceAtApply)
                && state != "applying")
            {
                // Also require the submitted settings to be visible: a UI pass
                // before the command landed must not announce a successful save.
                const auto current = audio::readAudioSettings ([&] (const std::string& name)
                { return model::text (snapshot, "/godot/audio/" + name); });
                if (current == submitted)
                {
                    waiting = false;
                    if (! error.empty()) { saveAfterApply = false; defaultsAfterApply = false; }
                    if (error.empty())
                    {
                        outputs->applied(); inputs->applied();
                        if (saveAfterApply) send ({ "window", "document.save", {} });
                        if (defaultsAfterApply) send ({ "window", "audio.defaults", {} });
                        status.setText (saveAfterApply ? "Audio settings applied. Saving show..." : "Audio settings applied. Save the show to keep them.", juce::dontSendNotification);
                    }
                }
            }
            errorCount = errors;
            sequence = model::text (snapshot, "/godot/audio/settingsRevision");
            if (! error.empty()) status.setText (juce::String (error), juce::dontSendNotification);
            else if (state == "applying") status.setText ("Restarting audio...", juce::dontSendNotification);
            const auto writeError = model::text (snapshot, "/godot/document/writeError");
            if (! writeError.empty()) status.setText (juce::String (writeError), juce::dontSendNotification);
            else if (error.empty() && ! waiting && saveAfterApply && model::text (snapshot, "/godot/document/dirty") == "false")
            { status.setText ("Audio settings applied and show saved.", juce::dontSendNotification); saveAfterApply = false; }
            rate.setText ("Current device: " + juce::String (model::text (snapshot, "/godot/audio/device"))
                + "   " + juce::String (model::text (snapshot, "/godot/audio/actualSampleRate")) + " Hz / "
                + juce::String (model::text (snapshot, "/godot/audio/actualBufferSize")) + " samples", juce::dontSendNotification);
            const auto locked = model::isYes (model::flag (snapshot, "/godot/document/locked"));
            apply.setEnabled (! waiting && state != "applying" && ! locked);
            tabs.setEnabled (! waiting && state != "applying" && ! locked);
            pageList->setEnabled (tabs.isEnabled());

            //  Said while it is so, and taken away with it (audit 2026-12-26, B162).
            static const juce::String lockSentence { "Unlock the show to change the show settings." };

            if (locked)
                status.setText (lockSentence, juce::dontSendNotification);
            else if (status.getText() == lockSentence)
                status.setText ({}, juce::dontSendNotification);
        }

        void readPages (const tree::TreeSnapshot& snapshot)
        {
            /*  THE OUTPUT LIST IS THE DOCUMENT'S, so it is re-read every pass
                rather than held as a draft: `bus.create` and the rest land at
                once and are undoable, unlike the patch below them, which is
                applied. The same rows name the patch matrix's rows and set how
                many there are. */
            {
                const auto rows = model::readOutputs (snapshot);
                const auto lockedShow = model::isYes (model::flag (snapshot, "/godot/document/locked"));
                const auto hardware = juce::String (model::text (snapshot, "/godot/audio/hardwareOutputs")).getIntValue();

                settled = model::patchHasSettled (snapshot);
                outputs->setSettled (settled);
                const auto dcas = model::readDcas (snapshot);
                outputList->show (rows, settled, ! lockedShow, hardware,
                                  juce::String (model::text (snapshot, "/godot/audio/tracks")).getIntValue(),
                                  model::dcaChoices (dcas), model::dcaTwiceSentences (snapshot, rows, dcas));

                outputs->mirror (enginePatch (model::text (snapshot, "/godot/audio/outputPatch"),
                                              model::outputChannelCount (rows), true, 2));

                /*  Unconditional: `setListRows` reads the draft back before it
                    redraws, so a rename reaches the rows without disturbing a
                    patch somebody is halfway through. */
                outputs->setListRows (model::channelLabels (rows, 0),
                                      model::outputChannelCount (rows));
            }

            /*  THE NAMED INPUTS, read every pass like the outputs, with their
                meters - which is why this list is refreshed with the window
                rather than when the show changes. The same rows name the input
                patch's rows and set how many there are (Phase 9b). */
            {
                const auto rows = model::readInputs (snapshot);
                const auto lockedShow = model::isYes (model::flag (snapshot, "/godot/document/locked"));

                inputSettled = model::inputPatchHasSettled (snapshot);
                inputs->setSettled (inputSettled);
                inputList->show (rows, inputSettled, ! lockedShow);
                inputs->mirror (enginePatch (model::text (snapshot, "/godot/audio/inputPatch"),
                                             model::inputChannelCount (rows),
                                             ! model::text (snapshot, "/godot/audio/inputDevice").empty(), 0));
                inputs->setListRows (model::inputChannelLabels (rows, 0), model::inputChannelCount (rows));
            }
            /*  THE DEVICES ARE THE DOCUMENT'S, so they are re-read every pass
                like the outputs above them rather than held as a draft:
                `mount.create` and every `node.set` under it land at once and
                are undoable. Nothing on that tab is applied - a device has no
                hardware to reopen, so a retyped port reaches the socket on the
                next tick through the engine's own re-read. */
            network->showSerials (model::readSerialPorts (snapshot));
            network->showPorts (model::readPorts (snapshot));
            network->showRemotes (model::readRemotes (model::text (snapshot, "/godot/network/remotes")));
            network->showPresetBank (model::readPresetBank (snapshot));
            network->showDiscovery (model::readDiscovery (snapshot));
            model::BrokerRow broker;
            broker.on = model::isYes (model::flag (snapshot, "/godot/network/broker"));
            broker.port = juce::String (model::text (snapshot, "/godot/network/brokerPort")).getIntValue();
            if (broker.port <= 0)
                broker.port = 1883;
            broker.state = model::text (snapshot, "/godot/network/brokerState");
            if (broker.state.empty())
                broker.state = "off";
            broker.problem = model::text (snapshot, "/godot/network/brokerProblem");
            broker.clients = juce::String (model::text (snapshot, "/godot/network/brokerClients")).getIntValue();

            network->show (model::readDevices (snapshot),
                           model::isYes (model::flag (snapshot, "/godot/network/strictSenders")),
                           juce::String (model::text (snapshot, "/godot/network/refused")).getIntValue(),
                           ! model::isYes (model::flag (snapshot, "/godot/document/locked")),
                           model::readPresets (snapshot), broker);

            /*  THE PAIR (RD.11): the machine's settings and what the pair says
                now, re-read every pass - every line is live, and each setting
                lands at once as its own machine-local command. */
            redundancy->show (model::readPair (snapshot));

            //  An agent on the show (§159): the switches, its address, what it did.
            agentPage->show (model::readAgent (snapshot));

            /*  The ports are the document's and the device lists are the
                engine's, both re-read every pass for the reason the outputs
                are: every cell here is a `node.set` that lands at once, and a
                cable plugged in mid-rehearsal has to reach the menu without
                the show being edited. */
            const auto ports = model::readPorts (snapshot);

            midi->show (ports,
                        model::readMidiInputs (snapshot),
                        model::readMidiOutputs (snapshot),
                        ! model::isYes (model::flag (snapshot, "/godot/document/locked")),
                        model::readMidiScans (snapshot));

            midi->showService (model::readMidiService (snapshot));

            serialPage->show (model::readSerialPorts (snapshot), model::readSystemSerialPorts (snapshot),
                              ! model::isYes (model::flag (snapshot, "/godot/document/locked")),
                              model::readSerialScans (snapshot));

            /*  THE BINDINGS (namespace draft §74, BD.11): the document's, re-read
                every pass as the ports are, each with its words - its port by the
                show's name, read just above - and the one Learn listens for. */
            {
                std::vector<BindingsPage::Shown> shown;
                auto anyButton = false;

                const auto stripsNow = model::readStrips (snapshot);
                const auto surfacesNow = model::readSurfaces (snapshot);

                for (auto& row : model::readBindings (snapshot))
                {
                    BindingsPage::Shown each;
                    each.movedBy = model::movedByWords (row, ports);

                    //  A surface's fader (§162), as the strip menu names it.
                    if (row.source == "strip")
                    {
                        const auto fader = model::stripDriving (row.id, stripsNow, surfacesNow);
                        each.movedBy = fader.empty() ? std::string ("a fader - none chosen yet") : fader;
                    }
                    each.moves = model::movesWords (row, snapshot);
                    each.live = model::liveWords (row, snapshot);
                    each.wrong = model::bindingProblem (row, snapshot);
                    anyButton = anyButton || row.control == "command";
                    each.row = std::move (row);
                    shown.push_back (std::move (each));
                }

                //  The cues a button's GO may be from (§162), read only when a button would offer them.
                bindingsPage->show (std::move (shown), model::bindingLearning (snapshot),
                                    ! model::isYes (model::flag (snapshot, "/godot/document/locked")),
                                    anyButton ? model::goFromChoices (snapshot) : std::vector<model::GoFromChoice> {});
            }

            /*  THE SURFACES, THEIR STRIPS AND THE DCAs are the document's and
                re-read every pass for the ports' reason; the strips' words are
                the engine's and move at run rate. The ports are the ones read
                just above - a surface names them, and its menus offer them. */
            surfaces->showBindings (model::readBindings (snapshot));
            surfaces->show (model::readSurfaces (snapshot), model::readStrips (snapshot),
                            model::readDcas (snapshot), ports,
                            ! model::isYes (model::flag (snapshot, "/godot/document/locked")));
            surfaces->showSpaceMouse (model::text (snapshot, "/godot/engine/spaceMouse"),
                                      model::text (snapshot, "/godot/engine/spaceMouseName"));
            surfaces->showDecks (snapshot);

            /*  THE SET AND THE MACHINE'S LIST, re-read every pass for the same
                reason; the state words are the sandbox's and move when a child
                comes up or goes down. */
            plugins->show (model::readKnownPlugins (snapshot), model::readPluginSet (snapshot),
                           model::text (snapshot, "/godot/document/path"),
                           ! model::isYes (model::flag (snapshot, "/godot/document/locked")),
                           model::readScan (snapshot), model::readSkippedPlugins (snapshot),
                           model::readSetChanged (snapshot), model::busyWords (snapshot));

            /*  THE RACK, re-read every pass for the same reason: its channels
                and chains are the document's, and its plugins' state words the
                sandbox's. `changed` is the one flag both tabs' Load now reads -
                a set or a rack that differs from the graph (Phase 9b). */
            rackPage->show (model::readRack (snapshot), model::text (snapshot, "/godot/audio/rackBudget"),
                            model::readKnownPlugins (snapshot), model::text (snapshot, "/godot/document/path"),
                            ! model::isYes (model::flag (snapshot, "/godot/document/locked")),
                            model::readSetChanged (snapshot), model::busyWords (snapshot));

            /*  THE CANVASES AND OUTPUTS, the document's, and the displays and
                the renderer's state, the engine's - re-read every pass, since
                every cell lands at once and a projector plugged in has to reach
                the menu without the show being edited (Phase 8a). */
            if (! pendingWarps.empty())
            {
                if (warps == nullptr)
                {
                    warps = std::make_unique<WarpEditorPanel> (warpTheme, send, [this]
                    {
                        if (warps != nullptr)
                            warps->setVisible (false);
                    });

                    addChildComponent (*warps);
                    warps->setBounds (getLocalBounds());
                }

                warps->open (pendingWarps, snapshot);
                warps->setVisible (true);
                warps->toFront (false);
                pendingWarps.clear();
            }
            else if (warps != nullptr && warps->isVisible())
            {
                warps->refresh (snapshot);
            }

            video->show (model::readCanvases (snapshot), model::readVideoOutputs (snapshot),
                         model::readDisplays (snapshot), model::text (snapshot, "/godot/videoOutput/renderer"),
                         model::text (snapshot, "/godot/videoOutput/rendererProblem"),
                         ! model::isYes (model::flag (snapshot, "/godot/document/locked")),
                         model::dcaChoices (model::readDcas (snapshot)),
                         model::readVideoInputs (snapshot), model::readVideoInserts (snapshot),
                         model::readOfferedSenders (snapshot), model::readCards (snapshot), model::readOutputs (snapshot),
                         model::readCaptures (snapshot));

            templates->show (model::readCueTemplates (snapshot),
                             ! model::isYes (model::flag (snapshot, "/godot/document/locked")));

            /*  THE SHOW'S TIMECODE (namespace draft §59): the document's, re-read
                every pass like the rest, since each control lands at once as a
                `node.set` - its menus made of the ports and outputs the tabs
                before it declare, its quiet line the machine's counts - and the
                codes coming in (§60), from the same ports and the named inputs,
                with what the machine hears of each. */
            timecode->show (model::readSync (snapshot), model::mtcPortChoices (ports),
                            model::ltcOutputChoices (model::readOutputs (snapshot)),
                            model::ltcInputChoices (model::readInputs (snapshot)),
                            ! model::isYes (model::flag (snapshot, "/godot/document/locked")));

            /*  GO AND ESC: the document's, re-read every pass like the outputs,
                since each lands at once as a `node.set`. */
            playback->show (model::text (snapshot, "/godot/list/goDebounce"),
                            model::text (snapshot, "/godot/list/dohWindow"),
                            model::text (snapshot, "/godot/audio/panicFade"),
                            model::text (snapshot, "/godot/list/processBudget"),
                            model::text (snapshot, "/godot/list/processStuckAfter"),
                            ! model::isYes (model::flag (snapshot, "/godot/document/locked")),
                            model::text (snapshot, "/godot/list/timeFormat"));
        }

        void stopTest() { outputs->stopTest(); }

        /*  WHAT IS MISSING, BY PAGE (§64), handed in by the client whenever it
            moves: the list marks the pages and their sections. */
        void showProblems (const std::vector<model::PageProblems>& pages)
        {
            pageList->setProblems (pages);
        }

        /*  A PAGE ASKED FOR FROM OUTSIDE - a warning in the main window that
            names the page its problem is put right on (namespace draft §64):
            the warp editor, which lies over the whole window, is put away
            first, as its own back button puts it away. */
        void turnTo (const juce::String& name)
        {
            if (warps != nullptr && warps->isVisible())
                warps->setVisible (false);

            showPage (name);
        }

        /*  What the list down the left takes from the window's width, the
            gap beside it included: the window is that much wider, so a page
            keeps the width it had under a strip of tabs. */
        static constexpr int pageListWidth = 200;

        void resized() override
        {
            auto area = getLocalBounds().reduced (14);
            pageList->setBounds (area.removeFromLeft (pageListWidth - 12));
            area.removeFromLeft (12);
            auto buttons = area.removeFromBottom (34);
            cancel.setBounds (buttons.removeFromRight (110)); buttons.removeFromRight (8);
            apply.setBounds (buttons.removeFromRight (150));
            status.setBounds (area.removeFromBottom (50));
            auto options = area.removeFromBottom (32);
            save.setBounds (options.removeFromLeft (340)); defaults.setBounds (options);
            tabs.setBounds (area);

            if (warps != nullptr)
                warps->setBounds (getLocalBounds());

            auto form = interfacePage.getLocalBounds().reduced (22);
            enabled.setBounds (form.removeFromTop (34)); form.removeFromTop (12);
            auto row = [&form] (juce::Label& label, juce::ComboBox& box)
            { auto line = form.removeFromTop (42); label.setBounds (line.removeFromLeft (170)); box.setBounds (line.reduced (0, 5)); };
            row (typeLabel, type); row (outputLabel, output); row (inputLabel, input); row (bufferLabel, buffer);
            rescan.setBounds (form.removeFromTop (34).removeFromRight (150));
            rate.setBounds (form.removeFromTop (42)); explanation.setBounds (form);
        }
    private:
        void showPage (const juce::String& name)
        {
            if (const auto at = tabs.getTabNames().indexOf (name); at >= 0)
                tabs.setCurrentTabIndex (at);
        }

        bool readCapabilities (const tree::TreeSnapshot& snapshot)
        {
            // Only the engine owns an open device. Constructing a second ASIO
            // device even just to inspect it may stop the live driver's clock.
            // Read granted capabilities through the existing snapshot door.
            const auto active = model::text (snapshot, "/godot/audio/status") == "running"
                             && model::text (snapshot, "/godot/audio/settingsStatus") == "ready";
            const auto settings = audio::readAudioSettings ([&] (const std::string& name)
            { return model::text (snapshot, "/godot/audio/" + name); });
            const auto device = model::text (snapshot, "/godot/audio/device");
            const auto ins = juce::String (model::text (snapshot, "/godot/audio/hardwareInputs")).getIntValue();
            const auto outs = juce::String (model::text (snapshot, "/godot/audio/hardwareOutputs")).getIntValue();
            const auto size = juce::String (model::text (snapshot, "/godot/audio/actualBufferSize")).getIntValue();
            const auto sizes = model::text (snapshot, "/godot/audio/availableBufferSizes");
            const auto changed = active != hasCapabilities || settings != activeSettings
                              || device != activeDevice || ins != activeInputs
                              || outs != activeOutputs || size != activeBuffer || sizes != activeBufferSizes;
            hasCapabilities = active; activeSettings = settings; activeDevice = device;
            activeInputs = ins; activeOutputs = outs; activeBuffer = size;
            activeBufferSizes = sizes;
            return changed;
        }
        /*  A DEVICE THE SHOW NAMES AND THIS MACHINE LACKS stays in the menu,
            marked, as a display and a MIDI device do (§64): the show travelled,
            or the interface was unplugged since. Its name is the device's,
            without the mark. */
        static constexpr int absentId = 9999;
        static juce::String absentWords() { return "  (not on this machine)"; }

        static juce::String deviceName (const juce::ComboBox& box)
        {
            if (box.getSelectedId() == 1)
                return {};

            const auto text = box.getText();
            return text.endsWith (absentWords()) ? text.dropLastCharacters (absentWords().length()) : text;
        }

        static void selectDevice (juce::ComboBox& box, const juce::String& name, const juce::StringArray& names)
        {
            if (name.isEmpty())
                box.setSelectedId (1, juce::dontSendNotification);
            else if (names.contains (name))
                box.setText (name, juce::dontSendNotification);
            else
            {
                box.addItem (name + absentWords(), absentId);
                box.setSelectedId (absentId, juce::dontSendNotification);
            }
        }
        juce::AudioIODeviceType* selectedType()
        {
            for (auto* deviceType : devices.getAvailableDeviceTypes())
                if (deviceType->getTypeName() == type.getText()) return deviceType;
            return nullptr;
        }
        void fillTypes (juce::String selected, const juce::String& out, const juce::String& in)
        {
            type.clear (juce::dontSendNotification);
            int id = 1;
            for (auto* deviceType : devices.getAvailableDeviceTypes())
                type.addItem (deviceType->getTypeName(), id++);
            if (selected.isEmpty() && type.getNumItems() > 0) selected = type.getItemText (0);
            type.setText (selected, juce::dontSendNotification);
            fillDevices (out, in);
        }
        void fillDevices (const juce::String& out, const juce::String& in)
        {
            output.clear (juce::dontSendNotification); input.clear (juce::dontSendNotification);
            output.addItem ("System default", 1); input.addItem ("None", 1);
            juce::StringArray outs, ins;
            if (auto* deviceType = selectedType())
            {
                deviceType->scanForDevices();
                outs = deviceType->getDeviceNames (false);
                ins = deviceType->getDeviceNames (true);
                output.addItemList (outs, 2);
                input.addItemList (ins, 2);
            }
            selectDevice (output, out, outs);
            selectDevice (input, in, ins);
            capabilities();
        }
        void capabilities()
        {
            auto previous = buffer.getText();
            buffer.clear (juce::dontSendNotification); buffer.addItem ("Device default", 1);
            int numInputs = 0, numOutputs = 0;
            if (auto* deviceType = selectedType())
            {
                auto out = deviceName (output);
                const auto names = deviceType->getDeviceNames (false);
                if (out.isEmpty() && ! names.isEmpty()) out = names[juce::jlimit (0, names.size() - 1, deviceType->getDefaultDeviceIndex (false))];
                auto in = deviceName (input);
                if (! deviceType->hasSeparateInputsAndOutputs())
                {
                    in = deviceType->getDeviceNames (true).contains (out) ? out : juce::String {};
                    if (in.isEmpty()) input.setSelectedId (1, juce::dontSendNotification);
                    else input.setText (in, juce::dontSendNotification);
                }
                input.setEnabled (deviceType->hasSeparateInputsAndOutputs());
                if (hasCapabilities && type.getText().toStdString() == activeSettings.deviceType
                    && out.toStdString() == activeDevice)
                {
                    numInputs = activeInputs;
                    numOutputs = activeOutputs;
                    auto sizes = juce::StringArray::fromTokens (juce::String (activeBufferSizes), " ", "");
                    if (activeBuffer > 0) sizes.addIfNotAlreadyThere (juce::String (activeBuffer));
                    int id = 2;
                    for (const auto& size : sizes)
                        if (size.getIntValue() > 0) buffer.addItem (size, id++);
                }
            }
            explanation.setText ("Sample rate follows the interface clock. Channel counts update after applying the interface.\nName the show's inputs on the Inputs tab; the input patch maps them to the interface's channels.", juce::dontSendNotification);
            inputs->setHardware (numInputs); outputs->setHardware (numOutputs);
            buffer.setEditableText (true);
            buffer.setText (previous.isEmpty() ? "Device default" : previous, juce::dontSendNotification);
        }
        /*  A PATCH AS THE ENGINE HAS IT, row by row, the way the window first
            filled its draft: an empty one follows the list - the diagonal, or
            nothing for inputs with no device to take them from - and every
            row past what is written is disconnected. Never fewer rows than the
            list needs, nor than `fewest`: two for the outputs, as the window
            always drew them, none for the inputs, which a show may have none
            of. */
        static std::vector<int> enginePatch (const std::string& text, int channels, bool followsWhenEmpty, int fewest)
        {
            std::vector<int> patch;

            if (! audio::readPatch (text, patch))
                patch.clear();

            const auto rows = std::max (fewest, channels);

            if (patch.empty())
                patch = followsWhenEmpty ? audio::identityPatch (rows) : std::vector<int> (static_cast<std::size_t> (rows), -1);

            if (patch.size() < static_cast<std::size_t> (rows))
                patch.resize (static_cast<std::size_t> (rows), -1);

            return patch;
        }

        void applySettings()
        {
            outputs->stopTest();
            submitted.enabled = enabled.getToggleState();
            submitted.deviceType = type.getText().toStdString();
            submitted.outputDevice = deviceName (output).toStdString();
            submitted.inputDevice = deviceName (input).toStdString();
            const auto bufferText = buffer.getText().trim();
            if (bufferText != "Device default" && (! bufferText.containsOnly ("0123456789") || bufferText.isEmpty()))
            { status.setText ("Enter a buffer size in samples, or choose Device default.", juce::dontSendNotification); return; }
            submitted.bufferSize = bufferText == "Device default" ? 0 : bufferText.getIntValue();
            submitted.inputPatch = inputs->value(); submitted.outputPatch = outputs->value();
            if (! audio::validAudioSettings (submitted))
            { status.setText ("Invalid buffer size or patch.", juce::dontSendNotification); return; }
            using V = osc::Value;
            errorCountAtApply = errorCount; sequenceAtApply = sequence; sawApplying = false; waiting = true;
            saveAfterApply = save.getToggleState(); defaultsAfterApply = defaults.getToggleState();
            send ({ "window", "audio.setup", { V::boolean (submitted.enabled), V::string (submitted.deviceType),
                V::string (submitted.outputDevice), V::string (submitted.inputDevice), V::int32 (submitted.bufferSize),
                V::string (submitted.inputPatch), V::string (submitted.outputPatch) } });
            apply.setEnabled (false); status.setText ("Applying audio settings...", juce::dontSendNotification);
        }
        std::function<void (Event)> send;
        audio::AudioSettings initial, submitted;
        audio::AudioSettings activeSettings;
        std::string activeDevice, activeBufferSizes;
        bool hasCapabilities = false;
        int activeInputs = 0, activeOutputs = 0, activeBuffer = 0;
        juce::AudioDeviceManager devices;
        juce::Component interfacePage;
        std::unique_ptr<PatchPage> inputs, outputs;
        std::unique_ptr<OutputPage> outputList;
        std::unique_ptr<InputPage> inputList;
        std::unique_ptr<VideoPage> video;

        //  The warp editor over the whole window, made the first time it is asked for (§47.12).
        std::unique_ptr<WarpEditorPanel> warps;
        std::string pendingWarps;
        model::Theme warpTheme;
        std::unique_ptr<TemplatesPage> templates;
        std::unique_ptr<NetworkPage> network;
        std::unique_ptr<RedundancyPage> redundancy;
        std::unique_ptr<AgentPage> agentPage;
        std::unique_ptr<MidiPage> midi;
        std::unique_ptr<SerialPage> serialPage;
        std::unique_ptr<BindingsPage> bindingsPage;
        std::unique_ptr<SurfacesPage> surfaces;
        std::unique_ptr<PluginsPage> plugins;
        std::unique_ptr<RackPage> rackPage;
        std::unique_ptr<TimecodePage> timecode;
        std::unique_ptr<PlaybackPage> playback;
        std::unique_ptr<GettingStartedPage> gettingStarted;
        std::unique_ptr<PageList> pageList;
        bool settled = false;

        /*  The input patch's own regime, the twin of `settled` (Phase 9b). */
        bool inputSettled = false;
        Pages tabs;
        juce::ComboBox type, buffer;
        DeviceBox output, input;
        juce::Label typeLabel, outputLabel, inputLabel, bufferLabel, rate, explanation, status;
        juce::ToggleButton enabled { "Enable audio interface" }, save { "Save show for next launch" }, defaults { "Use as defaults for new shows" };
        juce::TextButton rescan { "Rescan interfaces" }, apply { "Apply while stopped" }, cancel { "Close" };
        bool waiting = false, sawApplying = false, saveAfterApply = false, defaultsAfterApply = false;
        std::string errorCount, errorCountAtApply, sequence, sequenceAtApply;

        /** The form was filled from the device that is open, not from the show's settings. */
        bool runningNotSaved = false;
    };

    ShowSettingsWindow::ShowSettingsWindow (const model::Theme& theme, const tree::TreeSnapshot& snapshot,
                                             std::function<void (Event)> send, std::function<void()> onPanic,
                                             juce::Component* above)
        /*  NAMED AS THE MENU ITEM THAT OPENS IT (author, 2026-10-15: "The
            window is still called Audio Settings. We renamed the menu item to
            Show Settings. The window should say this too"). */
        : DocumentWindow ("Show settings", Look::colour (theme, "ground"), juce::DocumentWindow::closeButton, false),
          panic (std::move (onPanic))
    {
        panel = std::make_unique<Panel> (theme, snapshot, std::move (send), [this] { closeButtonPressed(); });
        setUsingNativeTitleBar (true); setResizable (true, false);
        setResizeLimits (740 + Panel::pageListWidth, 550, 1500 + Panel::pageListWidth, 1100);
        setContentNonOwned (panel.get(), true);

        /*  TALL ENOUGH FOR THE GETTING STARTED LIST WHOLE (author, 2026-09-30:
            "the playback button ... was slightly squashed. Can the settings
            pop up window be slightly taller"); the page scrolls on a screen
            that cannot give it this much. AND WIDER, by about a third (author,
            2026-10-07: "can be 25% to 50% wider by default, things are really
            cramped now") - and wider again by the list down the left
            (2026-10-15), so that a page keeps the width it had beside a strip
            of tabs - never past the screen it opens on. */
        auto width = 1200 + Panel::pageListWidth;
        auto height = 740;

        if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
        {
            width = juce::jmin (width, juce::roundToIntAccurate (display->userBounds.getWidth()) - 40);
            height = juce::jmin (height, juce::roundToIntAccurate (display->userBounds.getHeight()) - 40);
        }

        centreWithSize (juce::jmax (740 + Panel::pageListWidth, width), juce::jmax (550, height));
        nameAfter (snapshot);

        /*  NO LONGER ALWAYS ON TOP (the author, 2026-11-23: "can they be only on
            top of its show main window and not all windows of the OS?"). It was,
            four looks a second while Go.dot was in front - above every window
            on the screen, another show's among them, and above the question a
            close asks, which then came up between the show and its settings.
            The client associates it with its show's window instead, and the
            system keeps it above that one alone. */
        if (above != nullptr)
            setAssociatedComponent (above);

        addToDesktop();
        setVisible (true);
    }
    ShowSettingsWindow::~ShowSettingsWindow() { panel->stopTest(); clearContentComponent(); }

    /*  "Show settings - Hamlet": whose settings, with more than one show open. */
    void ShowSettingsWindow::nameAfter (const tree::TreeSnapshot& snapshot)
    {
        const auto show = model::text (snapshot, "/godot/document/name");

        if (titled && show == titledFor)
            return;

        titled = true;
        titledFor = show;

        //  The dash as UTF-8 bytes, as the main window's title has it.
        const juce::String dash { juce::CharPointer_UTF8 (" \xe2\x80\x94 ") };
        setName (show.empty() ? juce::String ("Show settings") : "Show settings" + dash + juce::String (show));
    }

    void ShowSettingsWindow::refresh (const tree::TreeSnapshot& snapshot)
    {
        nameAfter (snapshot);
        panel->refresh (snapshot, ! closed);
    }

    void ShowSettingsWindow::visibilityChanged()
    {
        DocumentWindow::visibilityChanged();

        if (isVisible())
            closed = false;
    }
    void ShowSettingsWindow::showPage (const std::string& name) { panel->turnTo (juce::String (name)); }
    void ShowSettingsWindow::showProblems (const std::vector<model::PageProblems>& pages) { panel->showProblems (pages); }
    void ShowSettingsWindow::closeButtonPressed() { panel->stopTest(); setVisible (false); closed = true; }
    bool ShowSettingsWindow::keyPressed (const juce::KeyPress& key)
    {
        //  Space, F8 and F9 are the show's here too (A57, ShowKeys.h).
        if (key != juce::KeyPress (juce::KeyPress::escapeKey)) return showKeys::pass (key);
        panel->stopTest();
        if (panic) panic();
        return true;
    }
}

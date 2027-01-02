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

#include <wfg/engine/audio/WholeFile.h>
#include <wfg/engine/plugin/ProcessUtil.h>     // <windows.h>, lean, before JUCE on Windows
#include <wfg/engine/plugin/PluginEditorChild.h>
#include <wfg/engine/app/OnScreen.h>
#include <wfg/engine/plugin/Catalogue.h>
#include <wfg/engine/plugin/EditorRegion.h>
#include <wfg/engine/plugin/LaneMapping.h>
#include <wfg/engine/plugin/PluginLoad.h>
#include <wfg/engine/plugin/TestGainState.h>

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_cryptography/juce_cryptography.h>
#include <juce_gui_basics/juce_gui_basics.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <deque>
#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#if JUCE_MAC
/*  Declared here as PluginHostChild.cpp declares it, and for its reason:
    runDispatchLoop is [NSApp run], and there is no NSApp unless it is made. */
namespace juce { void initialiseNSApplication(); }
#endif

namespace wfg::plugin
{
    namespace
    {
        std::string optionFrom (const std::vector<std::string>& args, const char* name)
        {
            const std::string prefix = std::string (name) + "=";

            for (const auto& arg : args)
                if (arg.rfind (prefix, 0) == 0)
                    return arg.substr (prefix.size());

            return {};
        }

        bool hasFlag (const std::vector<std::string>& args, const char* name)
        {
            return std::find (args.begin(), args.end(), std::string (name)) != args.end();
        }

        int numberFrom (const std::vector<std::string>& args, const char* name, int otherwise)
        {
            const auto text = optionFrom (args, name);
            const auto value = text.empty() ? 0 : std::atoi (text.c_str());
            return value > 0 ? value : otherwise;
        }

        template <std::size_t size>
        std::string textOf (const char (&chars)[size])
        {
            return std::string (chars, static_cast<std::size_t> (std::find (chars, chars + size, '\0') - chars));
        }

        void reportFailure (editor::Region& region, const std::string& sentence)
        {
            std::memset (region.problem, 0, sizeof (region.problem));
            std::snprintf (region.problem, sizeof (region.problem), "%s", sentence.c_str());
            region.failed.store (1, std::memory_order_release);
        }

        /*  How long a value this window just moved wins over the tree's copy
            of it: long enough for the write to go round the tick thread and
            come back (two ticks, M33), so an older echo arriving mid-turn
            cannot drag the knob back. */
        constexpr std::uint32_t ownValueMs = 300;

        //======================================================================
        /*  THE TEST GAIN, AS A REAL PROCESSOR. The voice child plays it with
            no JUCE at all; here it has to have a window, so it is a processor
            with the catalogue's two parameters - Gain, resting at a half, its
            text in decibels, and the kill switch - and JUCE's generic editor.
            The kill switch does nothing in this process, which never plays a
            block: it is only a value the cue can hold. */
        class TestGainProcessor final : public juce::AudioProcessor
        {
        public:
            TestGainProcessor()
                : AudioProcessor (BusesProperties().withInput ("Input", juce::AudioChannelSet::stereo(), true)
                                                   .withOutput ("Output", juce::AudioChannelSet::stereo(), true))
            {
                auto decibels = juce::AudioParameterFloatAttributes().withStringFromValueFunction (
                    [] (float value, int)
                    {
                        return value <= 0.0f ? juce::String ("-inf dB")
                                             : juce::String (20.0 * std::log10 (static_cast<double> (value)), 1) + " dB";
                    });

                addParameter (gain = new juce::AudioParameterFloat (juce::ParameterID { "gain", 1 }, "Gain",
                                                                    juce::NormalisableRange<float> (0.0f, 1.0f),
                                                                    0.5f, decibels));
                addParameter (die = new juce::AudioParameterBool (juce::ParameterID { "die", 1 },
                                                                  "Die (the test's kill switch)", false));
            }

            const juce::String getName() const override { return "Test gain"; }
            void prepareToPlay (double, int) override {}
            void releaseResources() override {}

            void processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override
            {
                buffer.applyGain (gain->get() * (padded.load() ? 0.25f : 1.0f));
            }

            double getTailLengthSeconds() const override { return 0.0; }
            bool acceptsMidi() const override { return false; }
            bool producesMidi() const override { return false; }
            juce::AudioProcessorEditor* createEditor() override;
            bool hasEditor() const override { return true; }
            int getNumPrograms() override { return 1; }
            int getCurrentProgram() override { return 0; }
            void setCurrentProgram (int) override {}
            const juce::String getProgramName (int) override { return {}; }
            void changeProgramName (int, const juce::String&) override {}

            /*  THE WHOLE STATE, in TestGainState's words - the voice child
                reads the same bytes when it loads a cue's state. */
            void getStateInformation (juce::MemoryBlock& into) override
            {
                TestGainState state;
                state.gain = gain->get();
                state.die = die->get();
                state.pad = padded.load();

                const auto text = state.toText();
                into.replaceAll (text.data(), text.size());
            }

            void setStateInformation (const void* data, int size) override
            {
                const auto state = TestGainState::fromText (std::string (static_cast<const char*> (data),
                                                                         static_cast<std::size_t> (std::max (0, size))));
                gain->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, state.gain));
                die->setValueNotifyingHost (state.die ? 1.0f : 0.0f);
                padded.store (state.pad);
            }

            bool isPadded() const noexcept { return padded.load(); }

            /*  PAD, WHICH IS NOT A PARAMETER: what a plugin does when its
                window changes something a host cannot see - it says only
                that its state changed. */
            void setPadded (bool shouldPad)
            {
                if (padded.exchange (shouldPad) != shouldPad)
                    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
            }

        private:
            juce::AudioParameterFloat* gain = nullptr;
            juce::AudioParameterBool* die = nullptr;
            std::atomic<bool> padded { false };
        };

        /*  ITS WINDOW: JUCE's generic editor for the two parameters, and a
            switch for the one thing that is not a parameter. */
        class TestGainEditor final : public juce::AudioProcessorEditor, private juce::Timer
        {
        public:
            explicit TestGainEditor (TestGainProcessor& processorToEdit)
                : AudioProcessorEditor (processorToEdit), owner (processorToEdit), generic (processorToEdit)
            {
                addAndMakeVisible (generic);

                pad.setButtonText ("Pad -12 dB (kept in the state, not a parameter)");
                pad.setToggleState (owner.isPadded(), juce::dontSendNotification);
                pad.onClick = [this] { owner.setPadded (pad.getToggleState()); };
                addAndMakeVisible (pad);

                setSize (std::max (generic.getWidth(), 420), generic.getHeight() + 40);
                startTimer (100);
            }

            void resized() override
            {
                auto area = getLocalBounds();
                pad.setBounds (area.removeFromBottom (40).reduced (12, 6));
                generic.setBounds (area);
            }

        private:
            //  A state loaded under it moves Pad; the switch follows.
            void timerCallback() override
            {
                pad.setToggleState (owner.isPadded(), juce::dontSendNotification);
            }

            TestGainProcessor& owner;
            juce::GenericAudioProcessorEditor generic;
            juce::ToggleButton pad;
        };

        juce::AudioProcessorEditor* TestGainProcessor::createEditor()
        {
            return new TestGainEditor (*this);
        }

        //======================================================================
        /*  WHAT THE PLUGIN'S WINDOW DID, caught as it happens. A plugin may
            report from whichever thread it likes, so a report is only stored
            - the latest value, a flag, the gesture's depth - and the message
            thread collects them a pass at a time: one value per parameter per
            pass, however many the plugin sent. `muted` is up while this
            process applies values itself, so what the cue says is never
            mistaken for what a hand did. */
        struct Watcher final : juce::AudioProcessorParameter::Listener,
                               juce::AudioProcessorListener
        {
            /*  WHAT A PLUGIN SAYS WHEN ITS WINDOW CHANGED SOMETHING THAT IS
                NOT A PARAMETER - an impulse response, a sample, a mode - is
                only that its state changed; the capture then compares the
                bytes, so a plugin that says it too often costs a hash and
                never a file. */
            void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}

            void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails& details) override
            {
                if (details.nonParameterStateChanged && ! muted.load (std::memory_order_acquire))
                    stateChanged.store (true, std::memory_order_release);
            }

            std::atomic<bool> stateChanged { false };

            explicit Watcher (int countToUse)
                : count (countToUse),
                  latest (std::make_unique<std::atomic<float>[]> (static_cast<std::size_t> (std::max (1, countToUse)))),
                  dirty (std::make_unique<std::atomic<std::uint32_t>[]> (static_cast<std::size_t> (std::max (1, countToUse)))),
                  gestures (std::make_unique<std::atomic<int>[]> (static_cast<std::size_t> (std::max (1, countToUse))))
            {
            }

            void parameterValueChanged (int index, float value) override
            {
                if (muted.load (std::memory_order_acquire) || index < 0 || index >= count)
                    return;

                latest[static_cast<std::size_t> (index)].store (value, std::memory_order_relaxed);
                dirty[static_cast<std::size_t> (index)].store (1, std::memory_order_release);
                anyDirty.store (true, std::memory_order_release);
            }

            void parameterGestureChanged (int index, bool starting) override
            {
                if (index < 0 || index >= count)
                    return;

                auto& depth = gestures[static_cast<std::size_t> (index)];

                if (starting)
                    depth.fetch_add (1, std::memory_order_acq_rel);
                else if (depth.load (std::memory_order_acquire) > 0)
                    depth.fetch_sub (1, std::memory_order_acq_rel);
            }

            bool inGesture (int index) const
            {
                return gestures[static_cast<std::size_t> (index)].load (std::memory_order_acquire) > 0;
            }

            const int count;
            std::unique_ptr<std::atomic<float>[]> latest;
            std::unique_ptr<std::atomic<std::uint32_t>[]> dirty;
            std::unique_ptr<std::atomic<int>[]> gestures;
            std::atomic<bool> anyDirty { false };
            std::atomic<bool> muted { false };
        };

        //======================================================================
        /*  WHAT THE WINDOW HOLDS: a line of Go.dot's own across the top -
            which cue this is, in words - and the plugin's editor under it.
            When the pick has no such insert the whole window is hidden
            (the author, 2026-11-23), so the editor itself stays shown. The
            colours are the default theme's panel and inks. */
        struct Holder final : juce::Component
        {
            static constexpr int bannerHeight = 28;

            /*  HOW LONG A SIZE IS HELD after the window comes back: a plugin
                asked again for its size as it is shown can answer with one
                it had before the scale of the screen reached it (Likyū at
                175 %, 2026-11-23), and the window shrank to it. */
            static constexpr std::uint32_t keepMs = 500;

            Holder (std::unique_ptr<juce::AudioProcessorEditor> viewToUse, std::function<void (editor::Key)> onKeyToUse)
                : view (std::move (viewToUse)), onKey (std::move (onKeyToUse))
            {
                addAndMakeVisible (*view);
                setWantsKeyboardFocus (true);
                fit();
            }

            ~Holder() override
            {
                view.reset();
            }

            juce::Point<int> fitSize() const
            {
                return { std::max (view->getWidth(), 420), view->getHeight() + bannerHeight };
            }

            void fit()
            {
                const auto size = fitSize();
                setSize (size.x, size.y);
            }

            /*  THE WINDOW AROUND THE PLUGIN AS IT REALLY IS, once a pass. A
                plugin can change its own size while this lays it out - its
                smallest size enforced against the window's, or its first
                size read before the screen's scale reached it - and a change
                made then is not followed as it happens (`laying`), which left
                Likyū cut off at 175 % (2026-11-23). Never while a mouse button
                is down: a hand dragging the window's edge is not fought. */
            void settle (std::uint32_t now)
            {
                if (laying || juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())
                    return;

                if (keepUntil != 0)
                {
                    if (static_cast<std::int32_t> (now - keepUntil) >= 0)
                        keepUntil = 0;
                    else if (view->getWidth() != kept.x || view->getHeight() != kept.y)
                        view->setSize (kept.x, kept.y);
                }

                if (const auto size = fitSize(); getWidth() != size.x || getHeight() != size.y)
                    fit();
            }

            /*  THE SIZE THE PLUGIN HAD BEFORE ITS WINDOW WAS HIDDEN, given back
                as it is shown again - only to one whose size the hand sets. */
            juce::Point<int> viewSize() const { return { view->getWidth(), view->getHeight() }; }

            void keep (juce::Point<int> size, std::uint32_t now)
            {
                if (! view->isResizable() || size.x <= 0 || size.y <= 0)
                    return;

                kept = size;
                keepUntil = (now + keepMs) | 1u;

                if (view->getWidth() != kept.x || view->getHeight() != kept.y)
                    view->setSize (kept.x, kept.y);
            }

            void childBoundsChanged (juce::Component* child) override
            {
                if (child == view.get() && ! laying)
                    fit();
            }

            void resized() override
            {
                const juce::ScopedValueSetter<bool> guard (laying, true);

                if (view->isResizable())
                    view->setBounds (0, bannerHeight, getWidth(), getHeight() - bannerHeight);
                else
                    view->setTopLeftPosition (0, bannerHeight);
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (juce::Colour (0xFF1D1D22));

                auto banner = getLocalBounds().removeFromTop (bannerHeight).reduced (10, 0);
                g.setColour (juce::Colour (0xFFE8E6E1));
                g.setFont (14.0f);
                g.drawText (heading, banner, juce::Justification::centredLeft, true);

                g.setColour (juce::Colour (0xFFA9A49C));
                g.setFont (12.0f);
                g.drawText (reason, banner, juce::Justification::centredRight, true);
            }

            void show (const juce::String& headingToUse, const juce::String& reasonToUse)
            {
                heading = headingToUse;
                reason = reasonToUse;
                repaint();
            }

            /*  THE SHOW'S KEYS, when the plugin did not take them: whatever
                the focused control inside the editor leaves unconsumed comes
                up through here. */
            bool keyPressed (const juce::KeyPress& key) override
            {
                if (key == juce::KeyPress (juce::KeyPress::spaceKey))
                {
                    /*  A SPACE HELD IS ONE GO (proofread 2026-12-28, 09-window W4).
                        The system repeats a held key and each repeat was handed on:
                        Go.dot's window asks its own keys whether one is only
                        repeating, and on macOS and Linux a key held here is not
                        down there, so each was a press. Told apart here, where the
                        key is. Esc goes each time it comes: held, it is Esc Esc. */
                    const auto down = juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::spaceKey);
                    const auto repeated = std::exchange (spaceHeld, down) && down;

                    if (! repeated && onKey) onKey (editor::Key::space);
                    return true;
                }

                if (key == juce::KeyPress (juce::KeyPress::escapeKey))
                {
                    if (onKey) onKey (editor::Key::escape);
                    return true;
                }

                if (key == juce::KeyPress ('s', juce::ModifierKeys::commandModifier, 0))
                {
                    if (onKey) onKey (editor::Key::save);
                    return true;
                }

                return false;
            }

            /*  The Space let go of: looked for as a key moves and once a pass, so
                that one let go of elsewhere never keeps the next press back. */
            void lookAtTheSpace()
            {
                if (spaceHeld && ! juce::KeyPress::isKeyCurrentlyDown (juce::KeyPress::spaceKey))
                    spaceHeld = false;
            }

            bool keyStateChanged (bool) override
            {
                lookAtTheSpace();
                return false;
            }

            std::unique_ptr<juce::AudioProcessorEditor> view;
            std::function<void (editor::Key)> onKey;
            bool spaceHeld = false;
            juce::String heading, reason;
            bool laying = false;
            juce::Point<int> kept;
            std::uint32_t keepUntil = 0;
        };

        struct EditorWindow final : juce::DocumentWindow
        {
            EditorWindow (const juce::String& title, std::unique_ptr<Holder> holder, std::function<void()> onCloseToUse)
                : DocumentWindow (title, juce::Colour (0xFF1D1D22),
                                  juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton, true),
                  onClose (std::move (onCloseToUse))
            {
                setUsingNativeTitleBar (true);
                const auto canResize = holder->view->isResizable();
                setContentOwned (holder.release(), true);
                setResizable (canResize, false);
                centreWithSize (getWidth(), getHeight());
            }

            void closeButtonPressed() override
            {
                if (onClose)
                    onClose();
            }

            std::function<void()> onClose;
        };

        //======================================================================
        /*  THE HELPER'S LIFE, a pass every ten milliseconds on the message
            thread: leave if asked or orphaned; hand what the window did to the
            parent under the subject it was done to - the test's hand first,
            as a real hand moves between passes; take a new subject; reconcile
            with values moved elsewhere; the window's visibility and place. */
        struct Session final : juce::Timer
        {
            Session (editor::Region& regionToUse, juce::AudioProcessor& processorToUse,
                     std::int64_t parentPidToUse, bool windowed, const juce::String& name,
                     std::string pluginIdToUse, std::string stateFolderToUse, int channels, int blockSize,
                     const InsertLayout& layoutToUse, double sampleRateToUse)
                : region (regionToUse), processor (processorToUse), parentPid (parentPidToUse),
                  params (processorToUse.getParameters()),
                  count (std::min (params.size(), editor::maxParams)),
                  watcher (count),
                  pluginId (std::move (pluginIdToUse)), stateFolder (std::move (stateFolderToUse)),
                  layout (layoutToUse), rate (sampleRateToUse), block (std::max (1, blockSize))
            {
                baseline.assign (static_cast<std::size_t> (count), 0.0f);
                sentAt.assign (static_cast<std::size_t> (count), 0u);

                for (int i = 0; i < count; ++i)
                {
                    if (auto* p = params[i])
                    {
                        baseline[static_cast<std::size_t> (i)] = std::clamp (p->getValue(), 0.0f, 1.0f);
                        p->addListener (&watcher);
                    }
                }

                processor.addListener (&watcher);

                /*  THE PRESET'S STATE, kept: what a cue with no state of its
                    own is put back to, as a voice is. And the silent block the
                    capture plays to flush the plugin, sized once. */
                silence.setSize (std::max ({ channels, processor.getTotalNumInputChannels(),
                                             processor.getTotalNumOutputChannels(), 1 }),
                                 std::max (1, blockSize));

                /*  THE TAP'S BUFFERS (namespace draft §146): a block of each of
                    the ring's slots, and the plugin's own buffer; a sidechain
                    the plugin will not let go of is laid out as it stands. */
                for (auto& slot : heard)
                    slot.assign (static_cast<std::size_t> (block), 0.0f);

                if (layout.keyForced)
                    layTapKey();

                fed.setSize (std::max ({ processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels(), 1 }), block);
                processor.getStateInformation (initialState);
                cleanHash = hashOfState();

                region.paramCount.store (static_cast<std::uint32_t> (count), std::memory_order_relaxed);
                mirror();

                if (windowed)
                {
                    auto* made = processor.hasEditor() ? processor.createEditorAndMakeActive() : nullptr;
                    std::unique_ptr<juce::AudioProcessorEditor> view (made != nullptr
                                                                          ? made
                                                                          : new juce::GenericAudioProcessorEditor (processor));

                    auto content = std::make_unique<Holder> (std::move (view), [this] (editor::Key key) { showKey (key); });

                    holder = content.get();
                    holder->show (name, {});
                    window = std::make_unique<EditorWindow> (name, std::move (content), [this] { closePressed(); });
                }
            }

            ~Session() override
            {
                stopTimer();

                for (int i = 0; i < count; ++i)
                    if (auto* p = params[i])
                        p->removeListener (&watcher);

                processor.removeListener (&watcher);

                /*  THE WINDOW BEFORE THE PROCESSOR: an editor outliving its
                    processor is the one ordering JUCE asserts on. */
                holder = nullptr;
                window.reset();
            }

            void timerCallback() override
            {
                ++ticks;

                const auto leaving = region.shouldExit.load (std::memory_order_acquire);
                const auto orphaned = parentPid > 0 && ticks % 100 == 0 && ! process::isAlive (parentPid);

                /*  WHAT THE HAND DID LAST IS SEEN BEFORE THE LEAVE IS (found by
                    CI on a busy macOS runner, 2026-09-25): a change and the
                    leave can arrive in the same pass, and a leave read first
                    left without the change it was asked to keep. */
                if (leaving == 1 && ! orphaned)
                {
                    poke();
                    collect();

                    if (watcher.stateChanged.exchange (false, std::memory_order_acq_rel))
                        changedByHand();
                }

                /*  LEAVING KEEPS WHAT THE HAND DID: a state changed since the
                    last capture is captured on the way out - waiting a moment
                    for the mailbox if the parent has not taken the last one. */
                if (leaving == 1 && ! orphaned && dirty && canCapture() && ! captureNow() && ++exitWaits < 50)
                    return;

                if (leaving == 1 && ! orphaned && ! owed.empty())
                {
                    if (! mailboxFree() && ++exitWaits < 50)
                        return;

                    //  Each of them, one at a time as the parent takes them, until one will not be written (proofread 2026-12-28, 04-sound 5).
                    const auto before = owed.size();
                    keepOwed (true);

                    if (! owed.empty() && owed.size() < before)
                    {
                        exitWaits = 0;
                        return;
                    }
                }

                if (leaving != 0 || orphaned)
                {
                    stopTimer();
                    juce::MessageManager::getInstance()->stopDispatchLoop();
                    return;
                }

                /*  THE TEST'S HAND FIRST, as on the way out above: a real hand
                    moves between passes, so the turn is collected before
                    `reconcile` could put the tree's older value back over it -
                    poked after `collect`, it went unprotected for its own pass,
                    and one that reconciled took it straight back (found by CI
                    on a busy macOS runner, 2026-10-15). */
                poke();
                collect();

                if (watcher.stateChanged.exchange (false, std::memory_order_acq_rel))
                    changedByHand();

                takeSubject();
                reconcile();
                place();

                if (holder != nullptr)
                {
                    holder->settle (juce::Time::getMillisecondCounter());
                    holder->lookAtTheSpace();
                }

                hear();

                /*  THE QUIET MOMENT: a second and a half after the hand last
                    moved and with no gesture open, the plugin's whole state
                    is kept with the cue. The engine joins it to the turn that
                    left it, so the turn and its state are one Undo. */
                if (dirty && canCapture() && ! anyGesture()
                      && static_cast<std::int32_t> (juce::Time::getMillisecondCounter() - lastChangeAt) >= static_cast<std::int32_t> (quietMs))
                    captureNow();

                keepOwed (false);

                if (ticks % 5 == 0)
                    mirror();
            }

            /*  WHAT THE HAND DID SINCE THE LAST PASS, one value a parameter,
                tagged with the subject in force when it was done - taken
                BEFORE a new subject is, so a turn made just as the pick moved
                goes to the cue it was made on. Greyed, it goes nowhere. */
            void collect()
            {
                if (! watcher.anyDirty.exchange (false, std::memory_order_acq_rel))
                    return;

                const auto now = juce::Time::getMillisecondCounter();

                for (int i = 0; i < count; ++i)
                {
                    const auto at = static_cast<std::size_t> (i);

                    if (watcher.dirty[at].exchange (0, std::memory_order_acq_rel) == 0)
                        continue;

                    if (greyed)
                        continue;

                    const auto value = watcher.latest[at].load (std::memory_order_relaxed);

                    if (editor::push (region, editor::EventKind::value, static_cast<std::uint32_t> (i), value, taken))
                        sentAt[at] = now | 1u;

                    changedByHand();
                }
            }

            //==================================================================
            /*  THE WHOLE STATE (the author's decision of 2026-09-25): kept
                with the cue a moment after a hand changed it - a parameter,
                or something the plugin only says is its state - when the cue
                has the insert and the show has a folder to keep it in. */
            void changedByHand()
            {
                if (greyed)
                    return;

                dirty = true;
                lastChangeAt = juce::Time::getMillisecondCounter();
            }

            bool canCapture() const
            {
                return ! greyed && ! fxId.empty() && ! stateFolder.empty();
            }

            bool anyGesture() const
            {
                for (int i = 0; i < count; ++i)
                    if (watcher.inGesture (i))
                        return true;

                return false;
            }

            /*  THE BYTES AND THEIR NAME. One silent block first, because a
                VST3 hears a turn of its window's knobs in its controller and
                only learns it in its processor at the next block - a capture
                without one would keep the processor's older values. Then the
                state, and the first sixteen hex digits of its SHA-256, which is
                the file's name: the same state is always the same file. */
            std::string stateOf (juce::MemoryBlock& state)
            {
                silence.clear();
                juce::MidiBuffer midi;
                processor.processBlock (silence, midi);

                state.reset();
                processor.getStateInformation (state);
                return juce::SHA256 (state.getData(), state.getSize()).toHexString().substring (0, 16).toStdString();
            }

            std::string hashOfState()
            {
                juce::MemoryBlock state;
                return stateOf (state);
            }

            /*  KEEP IT: the file under plugins/state/, written once and never
                changed - a name that exists is the same bytes - and the mailbox
                filled for the parent. False only when the parent has not taken
                the last capture yet; the caller tries again. */
            /*  A STATE THE DISK WOULD NOT TAKE, of a cue left since (audit
                2026-12-27, audio-7): its bytes and its values, tried again until
                they are kept, under its own insert. Picking the next cue dropped
                them, and the warning with them. */
            struct Owed
            {
                std::string fxId;
                juce::String title, name;
                juce::MemoryBlock state;
                std::vector<float> values;
                std::string from, kept;     ///< the files the cue could say when it was left: another since is a newer state
            };

            juce::String nameOf (const std::string& hash) const
            {
                return juce::String (pluginId) + "-" + juce::String (hash) + ".state";
            }

            bool writeState (const juce::String& name, const juce::MemoryBlock& state)
            {
                const juce::File folder { juce::String::fromUTF8 (stateFolder.c_str()) };
                folder.createDirectory();
                const auto file = folder.getChildFile (name);

                /*  WHOLE, BY THE DISK'S OWN WORD (audit 2027-01-02, C37): on a full one the
                    name was given to a file of nought bytes, said to be kept, and never
                    written again, since it was there. */
                return (file.existsAsFile() && file.getSize() == static_cast<std::int64_t> (state.getSize()))
                         || audio::writeWhole (file, state.getData(), state.getSize());
            }

            bool mailboxFree() const
            {
                return region.captureAck.load (std::memory_order_acquire) == region.captureSeq.load (std::memory_order_relaxed);
            }

            //  What was kept, said to the parent: whose, in which file, and every value.
            void tellKept (const std::string& whose, const juce::String& name, const std::vector<float>& values)
            {
                std::memset (region.captureFxId, 0, sizeof (region.captureFxId));
                std::snprintf (region.captureFxId, sizeof (region.captureFxId), "%s", whose.c_str());
                std::memset (region.captureFile, 0, sizeof (region.captureFile));
                std::snprintf (region.captureFile, sizeof (region.captureFile), "state/%s", name.toRawUTF8());

                for (int i = 0; i < count; ++i)
                    region.captureValues[i].store (values[static_cast<std::size_t> (i)], std::memory_order_relaxed);

                region.captureCount.store (static_cast<std::uint32_t> (count), std::memory_order_relaxed);
                region.captureSeq.fetch_add (1, std::memory_order_release);
            }

            std::vector<float> valuesNow() const
            {
                std::vector<float> values (static_cast<std::size_t> (count), 0.0f);

                for (int i = 0; i < count; ++i)
                    if (params[i] != nullptr)
                        values[static_cast<std::size_t> (i)] = params[i]->getValue();

                return values;
            }

            //  The oldest owed, tried again: at once where `now` says, else every few seconds.
            void keepOwed (bool now)
            {
                if (owed.empty() || ! mailboxFree()
                      || (! now && static_cast<std::int32_t> (juce::Time::getMillisecondCounter() - owedAt) < 0))
                    return;

                owedAt = juce::Time::getMillisecondCounter() + retryMs;
                const auto& oldest = owed.front();

                if (! writeState (oldest.name, oldest.state))
                    return;

                tellKept (oldest.fxId, oldest.name, oldest.values);
                owed.pop_front();
                showTitle();
            }

            bool captureNow()
            {
                if (! mailboxFree())
                    return false;

                juce::MemoryBlock state;
                const auto hash = stateOf (state);

                if (hash == cleanHash)
                {
                    //  Taken back by the hand: nothing is owed for it either (proofread 2026-12-28, 04-sound 5).
                    dirty = false;
                    unkept = false;
                    showTitle();
                    return true;
                }

                const auto name = nameOf (hash);

                if (! writeState (name, state))
                {
                    /*  STILL OWED (audit 2026-12-26, B117): tried again in a few
                        seconds, once more as the window closes or the helper
                        leaves, and said on the window's own title meanwhile. It
                        was dropped without a word, and the cue played on without
                        what the window showed. */
                    lastChangeAt = juce::Time::getMillisecondCounter() + retryMs;
                    unkept = true;
                    showTitle();
                    return true;
                }

                tellKept (fxId, name, valuesNow());

                cleanHash = hash;
                lastCapturedPath = juce::File { juce::String::fromUTF8 (stateFolder.c_str()) }.getChildFile (name).getFullPathName().toStdString();
                dirty = false;
                unkept = false;
                showTitle();
                return true;
            }

            /*  THE WINDOW'S NAME, made each time from the cue it is on and what is
                not kept (audit 2026-12-27, audio-7): put back from a copy, it named
                the cue before. */
            void showTitle()
            {
                if (window == nullptr || subjectTitle.isEmpty())
                    return;

                const auto wanted = (unkept ? juce::String ("Not kept: the show folder could not be written - ")
                                       : ! owed.empty() ? "Not kept for " + owed.front().title + ": the show folder could not be written - "
                                                        : juce::String()) + subjectTitle;

                if (window->getName() != wanted)
                    window->setName (wanted);
            }

            /*  A CUE'S STATE PUT ON THE PLUGIN, or the preset's for a cue that
                has none - muted, since this is the cue speaking and not a
                hand. A file that is not there is the preset, and says so. */
            void loadState (const std::string& path)
            {
                juce::MemoryBlock bytes;
                const juce::File file { juce::String::fromUTF8 (path.c_str()) };

                putState (path.empty() || ! file.loadFileAsData (bytes) ? initialState : bytes);
                loadedStatePath = path;
            }

            void putState (const juce::MemoryBlock& bytes)
            {
                watcher.muted.store (true, std::memory_order_release);
                processor.setStateInformation (bytes.getData(), static_cast<int> (bytes.getSize()));
                watcher.muted.store (false, std::memory_order_release);
            }

            void takeSubject()
            {
                const auto seq = region.subjectSeq.load (std::memory_order_acquire);

                if (seq == taken)
                    return;

                /*  THE LAST CUE'S STATE BEFORE THE NEXT ONE: what the hand did
                    to it is kept with IT, under its insert, before this
                    plugin is put where the next cue says. Tried again next
                    pass if the parent has not taken the last capture. */
                if (dirty && canCapture() && ! captureNow())
                    return;

                const auto& s = region.subject;

                //  And one the disk would not take is owed to it still (audio-7). The last few of them.
                if (unkept && textOf (s.fxId) != fxId)
                {
                    Owed left;
                    left.fxId = fxId;
                    left.title = subjectTitle;
                    left.name = nameOf (stateOf (left.state));
                    left.values = valuesNow();
                    left.from = loadedStatePath;
                    left.kept = lastCapturedPath;
                    std::erase_if (owed, [this] (const Owed& one) { return one.fxId == fxId; });
                    owed.push_back (std::move (left));
                    owedAt = juce::Time::getMillisecondCounter();

                    if (owed.size() > 16)
                        owed.pop_front();
                }

                const auto title = juce::String::fromUTF8 (textOf (s.title).c_str());
                const auto reason = juce::String::fromUTF8 (textOf (s.reason).c_str());
                const auto nextFx = textOf (s.fxId);
                const auto nextState = textOf (s.statePath);
                greyed = s.greyed.load (std::memory_order_relaxed) != 0;

                const auto loads = nextFx != fxId || (nextState != loadedStatePath && nextState != lastCapturedPath);

                /*  THE SAME INSERT SAID AGAIN - its cue renamed, its line changed -
                    still has what could not be kept (proofread 2026-12-28, 04-sound
                    3): taken there for the cue's own state, it was dropped, and the
                    warning with it. */
                unkept = unkept && ! greyed && ! loads;

                if (! greyed)
                {
                    /*  ITS WHOLE STATE FIRST, then its values over it - a voice
                        does the same. Loaded when the insert is another one, or
                        when the cue now names a file this helper did not just
                        write itself (an undo): the file it just kept is what
                        the plugin already has. */
                    if (loads)
                    {
                        loadState (nextState);

                        /*  AND WHAT IS OWED TO IT COMES BACK WITH IT (04-sound 5),
                            still to be kept: left on the list, it was written over
                            whatever was done to the cue here meanwhile. Not where
                            the cue has another state since - an undo. */
                        if (const auto left = std::find_if (owed.begin(), owed.end(), [&nextFx] (const Owed& one) { return one.fxId == nextFx; });
                            left != owed.end())
                        {
                            if (nextState == left->from || (! left->kept.empty() && nextState == left->kept))
                            {
                                putState (left->state);
                                unkept = true;
                                lastChangeAt = juce::Time::getMillisecondCounter();
                            }

                            owed.erase (left);
                        }
                    }
                    else
                        loadedStatePath = nextState;

                    const auto given = static_cast<int> (std::min<std::uint32_t> (s.valueCount.load (std::memory_order_relaxed),
                                                                                   static_cast<std::uint32_t> (count)));

                    apply ([&s, given] (int i)
                    {
                        return i < given ? s.values[i].load (std::memory_order_relaxed) : editor::restsAtPreset;
                    });

                    if (! unkept)
                        cleanHash = hashOfState();
                    else if (loads)
                        cleanHash.clear();      // the cue's own was not asked: whatever this holds is a change
                }

                fxId = greyed ? std::string() : nextFx;
                dirty = unkept;

                //  Its tap starts with what arrives from now (§146): nothing the last cue's voice gave.
                tapPrimed = false;
                heardAt = 0;

                /*  A NEW CUE STARTS WITH NOTHING OF ITS OWN IN FLIGHT: the
                    last cue's protection is the last cue's. */
                std::fill (sentAt.begin(), sentAt.end(), 0u);

                taken = seq;
                region.subjectTaken.store (seq, std::memory_order_release);

                if (holder != nullptr)
                    holder->show (title, reason);

                if (title.isNotEmpty())
                    subjectTitle = title;

                showTitle();
            }

            /*  A KEY OF THE SHOW'S, pressed here and handed on. A SAVE HAS WHAT THE
                HAND HAS JUST DONE (second reading 2026-12-28), its last turn and the
                whole state with it, as leaving does: kept now and not a second and a
                half later. */
            void showKey (editor::Key key)
            {
                if (key == editor::Key::save)
                {
                    collect();

                    if (watcher.stateChanged.exchange (false, std::memory_order_acq_rel))
                        changedByHand();

                    if (dirty && canCapture())
                        captureNow();
                }

                editor::push (region, editor::EventKind::key, static_cast<std::uint32_t> (key), 0.0f, taken);
            }

            /*  THE TEST'S HAND: what a click on the plugin's own window does,
                gesture and all, so the parent hears it the way it would hear
                a person. */
            void poke()
            {
                const auto seq = region.pokeSeq.load (std::memory_order_acquire);

                if (seq == pokeSeen)
                    return;

                pokeSeen = seq;
                const auto index = region.pokeIndex.load (std::memory_order_relaxed);
                const auto value = region.pokeValue.load (std::memory_order_relaxed);

                if (index == -2)
                {
                    closePressed();
                    return;
                }

                if (index == -3)
                {
                    showKey (editor::Key::save);
                    return;
                }

                /*  -1 IS THE TEST GAIN'S PAD, the one thing it keeps that is
                    not a parameter: what a real plugin's window does when an
                    impulse response is loaded into it. */
                if (index == -1)
                {
                    if (auto* test = dynamic_cast<TestGainProcessor*> (&processor))
                        test->setPadded (! test->isPadded());

                    return;
                }

                if (index >= 0 && index < count)
                    if (auto* p = params[index])
                    {
                        p->beginChangeGesture();
                        p->setValueNotifyingHost (std::clamp (value, 0.0f, 1.0f));
                        p->endChangeGesture();
                    }
            }

            /*  VALUES MOVED ELSEWHERE - an undo, the page, a surface - brought
                into the plugin, but never over a hand: a parameter in a
                gesture, or one this window moved a moment ago, keeps what
                the hand gave it until the tree has had time to agree. Only
                against values meant for the subject in force. */
            void reconcile()
            {
                if (greyed || region.liveSubject.load (std::memory_order_acquire) != taken)
                    return;

                const auto live = region.liveSeq.load (std::memory_order_acquire);

                if (live == liveSeen && ticks % 10 != 0)
                    return;

                liveSeen = live;
                const auto now = juce::Time::getMillisecondCounter();

                apply ([this] (int i) { return region.live[i].load (std::memory_order_relaxed); },
                       [this, now] (int i)
                       {
                           const auto at = static_cast<std::size_t> (i);
                           return watcher.inGesture (i) || (sentAt[at] != 0 && now - sentAt[at] < ownValueMs);
                       });
            }

            /*  THE PLUGIN PUT WHERE THE CUE SAYS, without a single report
                back: the watcher is muted while it happens. A value the cue
                does not mention rests where the preset left it. */
            template <typename ValueOf, typename Skip = bool (*) (int)>
            void apply (ValueOf valueOf, Skip skip = [] (int) { return false; })
            {
                watcher.muted.store (true, std::memory_order_release);

                for (int i = 0; i < count; ++i)
                {
                    auto* p = params[i];

                    if (p == nullptr || skip (i))
                        continue;

                    const auto given = valueOf (i);
                    const auto target = given < 0.0f ? baseline[static_cast<std::size_t> (i)] : std::clamp (given, 0.0f, 1.0f);

                    if (std::abs (p->getValue() - target) > 1.0e-6f)
                        p->setValueNotifyingHost (target);
                }

                watcher.muted.store (false, std::memory_order_release);
            }

            //==================================================================
            /*  THE TAP (namespace draft §146, the author 2026-11-23): what the
                voice playing the subject's insert was given, relayed into the
                region by the parent, processed by this copy of the plugin a
                block at a time - so its own analyser and meters show the cue,
                its key included. What this copy gives back goes nowhere: the
                voice is what is heard. When the sound stops, a second of
                silence, so the meters fall rather than freeze. */
            void hear()
            {
                const auto now = juce::Time::getMillisecondCounter();

                if (greyed)
                    return;

                if (! tapPrimed)
                {
                    tapRead = region.tapWritten.load (std::memory_order_acquire);
                    tapPrimed = true;
                }

                float* slots[editor::tapSlots];

                for (int slot = 0; slot < editor::tapSlots; ++slot)
                    slots[slot] = heard[static_cast<std::size_t> (slot)].data();

                auto any = false;

                for (int round = 0; round < 64; ++round)
                {
                    int channels = 0, keyChannels = 0;
                    const auto frames = editor::takeTap (region, tapRead, slots, block, channels, keyChannels);

                    if (frames <= 0)
                        break;

                    any = true;
                    lastChannels = channels;
                    feed (frames, channels, keyChannels);
                }

                if (any)
                {
                    heardAt = now | 1u;
                    return;
                }

                //  The fall: ten milliseconds of silence a pass, for a second.
                if (heardAt == 0 || now - heardAt < 50)
                    return;

                if (now - heardAt > 1050)
                {
                    heardAt = 0;
                    return;
                }

                for (auto& slot : heard)
                    std::fill (slot.begin(), slot.end(), 0.0f);

                feed (std::min (block, std::max (1, static_cast<int> (rate / 100.0))), std::max (1, lastChannels), 0);
            }

            void feed (int frames, int channels, int keyChannels)
            {
                const lanemap::Shape shape { channels, processor.getMainBusNumInputChannels(),
                                             processor.getMainBusNumOutputChannels(), std::max (1, channels) };

                if (! lanemap::takes (shape) || frames <= 0 || frames > block)
                    return;

                //  A key arriving lays the sidechain out, once, as the voice's child does.
                if (keyChannels > 0 && tapKeyWidth == 0 && layout.keyOffer > 0 && ! layout.keyForced)
                    layTapKey();

                fed.clear();
                const float* cue[region::tapChannelsMax] = { heard[0].data(), heard[1].data() };
                lanemap::feedInto (cue, shape, fed.getArrayOfWritePointers(), frames);

                if (tapKeyWidth > 0 && keyChannels > 0)
                {
                    const float* keys[region::keyChannelsMax] = { heard[region::tapChannelsMax].data(),
                                                                 heard[region::tapChannelsMax + 1].data() };
                    float* into[2] = { nullptr, nullptr };
                    auto usable = 0;

                    for (int channel = 0; channel < tapKeyWidth; ++channel)
                        if (tapKeyAt[channel] >= 0 && tapKeyAt[channel] < fed.getNumChannels())
                            into[usable++] = fed.getWritePointer (tapKeyAt[channel]);

                    lanemap::keyInto (keys, keyChannels, into, usable, frames);
                }

                juce::AudioBuffer<float> piece (fed.getArrayOfWritePointers(), fed.getNumChannels(), frames);
                juce::MidiBuffer midi;
                processor.processBlock (piece, midi);
                region.tapBlocks.fetch_add (1, std::memory_order_release);
            }

            /*  ITS SIDECHAIN ON, as the voice's child lays it for a keyed cue
                (§141): released, laid out and prepared again here on the
                message thread, which is this copy's only thread. */
            void layTapKey()
            {
                processor.releaseResources();
                tapKeyWidth = plugin::layKey (processor, layout, true);
                processor.prepareToPlay (rate, block);
                keyChannelIndices (processor, tapKeyWidth, tapKeyAt);
                fed.setSize (std::max ({ processor.getTotalNumInputChannels(), processor.getTotalNumOutputChannels(), 1 }), block);
            }

            void closePressed()
            {
                /*  WHAT THE HAND DID IS KEPT BEFORE THE WINDOW GOES, where it
                    can be; leaving tries again if the mailbox was busy. */
                if (dirty && canCapture())
                    captureNow();

                keepOwed (true);
                closedByHand = true;

                if (window != nullptr)
                    window->setVisible (false);

                editor::push (region, editor::EventKind::windowClosed, 0, 0.0f, taken);
            }

            /*  SHOWN WHEN THE PARENT SAYS, forward when it asks, and above
                Go.dot's window while Go.dot is the one in front - never
                above everything, and never owned by Go.dot's window across
                processes: on Windows that joins the two processes' input,
                and a plugin window that hung would freeze the GO button.

                HIDDEN WHILE THE PICK HAS NO SUCH INSERT, and shown again by
                the next pick that has one, whatever the pick before it hid
                (the author, 2026-11-23) - with the size it had, and without
                taking the keys from Go.dot's window: only a first showing or
                an Edit... brings it forward. */
            void place()
            {
                if (window == nullptr)
                    return;

                const auto raise = region.raiseSeq.load (std::memory_order_acquire);
                const auto raised = raise != raiseSeen;
                raiseSeen = raise;

                if (raised)
                    closedByHand = false;

                const auto wanted = region.visible.load (std::memory_order_acquire) != 0 && ! closedByHand && ! greyed;

                if (wanted != window->isVisible())
                {
                    const auto size = holder != nullptr ? holder->viewSize() : juce::Point<int>();
                    window->setVisible (wanted);

                    if (wanted && shownOnce && holder != nullptr)
                        holder->keep (size, juce::Time::getMillisecondCounter());

                    //  Shown again where its display may have gone (the author, 2026-12-19).
                    if (wanted)
                        wfg::app::bringIntoView (*window);
                }

                /*  AND ONCE A SECOND WHILE IT IS UP, for a display that goes
                    while it is open - never under a hand dragging it. */
                if (window->isVisible() && ticks % 100 == 0
                      && ! juce::ModifierKeys::getCurrentModifiersRealtime().isAnyMouseButtonDown())
                    wfg::app::bringIntoView (*window);

                if (wanted && (raised || ! shownOnce))
                {
                    wfg::app::bringIntoView (*window);
                    shownOnce = true;
                   #if JUCE_MAC
                    juce::Process::makeForegroundProcess();
                   #endif
                    window->toFront (true);

                    if (holder != nullptr)
                        holder->grabKeyboardFocus();
                }

               #if JUCE_WINDOWS
                if (ticks % 20 == 0 && window->isVisible())
                {
                    DWORD front = 0;

                    if (auto* foreground = ::GetForegroundWindow())
                        ::GetWindowThreadProcessId (foreground, &front);

                    const auto ours = static_cast<std::int64_t> (front) == parentPid
                                        || static_cast<std::int64_t> (front) == process::currentId();

                    if (ours != onTop)
                    {
                        onTop = ours;
                        window->setAlwaysOnTop (ours);
                    }
                }
               #endif
            }

            /** What the plugin has now, for the parent's tests and nothing else. */
            void mirror()
            {
                for (int i = 0; i < count; ++i)
                    if (auto* p = params[i])
                        region.current[i].store (p->getValue(), std::memory_order_relaxed);
            }

            editor::Region& region;
            juce::AudioProcessor& processor;
            const std::int64_t parentPid;
            const juce::Array<juce::AudioProcessorParameter*>& params;
            const int count;

            Watcher watcher;
            const std::string pluginId;
            const std::string stateFolder;

            std::vector<float> baseline;
            std::vector<std::uint32_t> sentAt;

            /*  THE WHOLE STATE: the preset's bytes, the silent block that
                flushes a capture, the hash of what the plugin held when it
                was last loaded or kept, and which file that was. */
            juce::AudioBuffer<float> silence;
            juce::MemoryBlock initialState;
            std::string cleanHash, loadedStatePath, lastCapturedPath, fxId;
            bool dirty = false;
            bool unkept = false;            ///< this cue's last change could not be written
            juce::String subjectTitle;
            std::deque<Owed> owed;
            std::uint32_t owedAt = 0;
            static constexpr juce::uint32 retryMs = 4000;
            std::uint32_t lastChangeAt = 0;
            int exitWaits = 0;

            /** The quiet moment after the last change before a state is kept. */
            static constexpr std::uint32_t quietMs = 1500;

            std::unique_ptr<EditorWindow> window;
            Holder* holder = nullptr;

            /*  THE TAP (§146): the plugin's layout, where this helper is in the
                region's ring, a block of each slot, the plugin's buffer, its
                sidechain as laid out for the tap, and when sound last came. */
            const InsertLayout layout;
            const double rate;
            const int block;
            std::uint64_t tapRead = 0;
            bool tapPrimed = false;
            std::array<std::vector<float>, editor::tapSlots> heard;
            juce::AudioBuffer<float> fed;
            int tapKeyWidth = 0;
            int tapKeyAt[2] = { -1, -1 };
            int lastChannels = 0;
            std::uint32_t heardAt = 0;

            std::uint32_t taken = 0, pokeSeen = 0, liveSeen = 0, raiseSeen = 0;
            std::uint64_t ticks = 0;
            bool greyed = false, closedByHand = false, shownOnce = false, onTop = false;
        };
    }

    //==============================================================================
    int runPluginEditor (const std::vector<std::string>& args)
    {
        const auto regionPath = optionFrom (args, "--region");
        const auto identifier = optionFrom (args, "--plugin");
        const auto parentPid = static_cast<std::int64_t> (std::atoll (optionFrom (args, "--parent-pid").c_str()));
        const auto windowed = ! hasFlag (args, "--no-window");

        if (regionPath.empty() || identifier.empty())
        {
            std::fprintf (stderr, "wfg plugin-editor: --region=<path> and --plugin=<identifier> are required\n");
            return 2;
        }

        const juce::File regionFile { juce::String (regionPath) };
        juce::MemoryMappedFile mapping (regionFile, juce::MemoryMappedFile::readWrite, false);

        if (mapping.getData() == nullptr || mapping.getSize() < editor::regionBytes())
        {
            std::fprintf (stderr, "wfg plugin-editor: could not map %s\n", regionPath.c_str());
            return 3;
        }

        auto& region = *static_cast<editor::Region*> (mapping.getData());

        if (! editor::looksValid (region))
        {
            std::fprintf (stderr, "wfg plugin-editor: the region at %s is not laid out as this build expects\n",
                          regionPath.c_str());
            return 3;
        }

        /*  JUCE up for the whole of the helper's life, on this thread, which
            is therefore the message thread: where the plugin is made, where
            its window lives, and where every pass below runs. */
        juce::ScopedJuceInitialiser_GUI juceForTheHelper;

       #if JUCE_MAC
        juce::initialiseNSApplication();

        /*  NO DOCK ICON, but a process that may own the key window: the
            plugin's window is part of Go.dot, not a second application. And
            without a window too (§138): a hidden editor was a "Go.dot" in
            the Dock and Cmd+Tab with nothing in it. */
        juce::Process::setDockIconVisible (false);
       #endif

        const auto began = std::chrono::steady_clock::now();
        const auto sampleRate = static_cast<double> (numberFrom (args, "--sample-rate", 48000));
        const auto blockSize = numberFrom (args, "--block-size", 512);
        const auto channels = numberFrom (args, "--channels", 2);
        auto name = juce::String::fromUTF8 (optionFrom (args, "--name").c_str());

        juce::AudioPluginFormatManager manager;
        std::unique_ptr<juce::AudioProcessor> processor;
        InsertLayout chosenLayout;
        std::string problem;

        if (Catalogue::isTestIdentifier (identifier))
        {
            processor = std::make_unique<TestGainProcessor>();
        }
        else
        {
            juce::PluginDescription description;
            juce::String bundle;

            if (! readDescription (optionFrom (args, "--description"), description, bundle, problem))
            {
                reportFailure (region, problem);
                return 4;
            }

            addFormatFor (manager, description, bundle);

            if (description.createIdentifierString().toStdString() != identifier)
            {
                reportFailure (region, "the description does not name " + identifier);
                return 4;
            }

            const auto preset = optionFrom (args, "--preset");
            InsertLayout& layout = chosenLayout;
            auto instance = makeInsertInstance (manager, description, channels, sampleRate, blockSize,
                                                preset.empty() ? juce::File() : juce::File (juce::String (preset)),
                                                layout, problem);

            if (instance == nullptr)
            {
                reportFailure (region, problem);
                return 4;
            }

            processor = std::move (instance);
        }

        if (name.isEmpty())
            name = processor->getName();

        const auto micros = std::chrono::duration_cast<std::chrono::microseconds> (std::chrono::steady_clock::now() - began);
        region.loadMicros.store (static_cast<std::uint32_t> (std::min<long long> (micros.count(), 0xffffffffLL)),
                                 std::memory_order_relaxed);

        {
            Session session (region, *processor, parentPid, windowed, name,
                             optionFrom (args, "--plugin-id"), optionFrom (args, "--state-folder"),
                             channels, blockSize, chosenLayout, sampleRate);
            region.ready.store (1, std::memory_order_release);

            session.startTimer (10);
            juce::MessageManager::getInstance()->runDispatchLoop();
        }

        processor->releaseResources();
        processor.reset();
        return 0;
    }

    bool runPluginEditorIfAsked (int argc, char** argv, int& exitCode)
    {
        if (argc < 2 || std::strcmp (argv[1], pluginEditorVerb) != 0)
            return false;

        std::vector<std::string> args;

        for (int i = 2; i < argc; ++i)
            args.emplace_back (argv[i]);

        exitCode = runPluginEditor (args);
        return true;
    }
}

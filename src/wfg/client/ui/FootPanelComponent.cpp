/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <wfg/client/ui/FootPanelComponent.h>
#include <wfg/client/ui/Icons.h>

#include <wfg/client/ui/Look.h>

#include <algorithm>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::ui
{
    FootPanelComponent::FootPanelComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : theme (themeToUse), actions (std::move (actionsToUse))
    {
        addAndMakeVisible (shut);
        shut.setTooltip ("Close the panel");
        shut.onClick = [this] { if (actions.close) actions.close(); };

        addChildComponent (copyButton);
        addChildComponent (pasteButton);
        copyButton.setTooltip ("Copy this part of the cue");
        pasteButton.setTooltip ("Nothing copied to paste here");
        pasteButton.setEnabled (false);

        copyButton.onClick = [this]
        {
            if (const auto part = model::partForPanel (showing.kind); ! part.empty() && actions.copyPart)
                actions.copyPart (part);
        };

        pasteButton.onClick = [this]
        {
            if (const auto part = model::partForPanel (showing.kind); ! part.empty() && actions.pastePart)
                actions.pastePart (part);
        };

        setInterceptsMouseClicks (true, true);
    }

    void FootPanelComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;

        if (waveform != nullptr)
            waveform->applyTheme (theme);

        if (sends != nullptr)
            sends->applyTheme (theme);

        if (timeline != nullptr)
            timeline->applyTheme (theme);

        if (curve != nullptr)
            curve->applyTheme (theme);

        if (eq != nullptr)
            eq->applyTheme (theme);

        if (dyn != nullptr)
            dyn->applyTheme (theme);

        if (channels != nullptr)
            channels->applyTheme (theme);

        if (radios != nullptr)
            radios->applyTheme (theme);

        if (fadeMixer != nullptr)
            fadeMixer->applyTheme (theme);

        if (picture != nullptr)
            picture->applyTheme (theme);

        if (patchCanvas != nullptr)
            patchCanvas->applyTheme (theme);
        if (scriptEditor != nullptr)
            scriptEditor->applyTheme (theme);

        if (messages != nullptr)
            messages->applyTheme (theme);

        if (curves != nullptr)
            curves->applyTheme (theme);

        if (fx != nullptr)
            fx->applyTheme (theme);

        if (takePanel != nullptr)
            takePanel->applyTheme (theme);

        for (auto* button : { &copyButton, &pasteButton })
        {
            button->setColours (Look::colour (theme, "ink"), Look::colour (theme, "panel-high"),
                                Look::colour (theme, "ink-faint"));
            button->setTextHeight (Look::font (theme, 12.0f).getHeight());
        }

        for (auto& button : panelButtons)
        {
            button->setColours (Look::colour (theme, "ink"), Look::colour (theme, "panel-high"),
                                Look::colour (theme, cueAccent.c_str()));
            button->setTextHeight (Look::font (theme, 12.0f).getHeight());
        }

        resized();
        repaint();
    }

    void FootPanelComponent::setRightColumn (int width, int gap)
    {
        if (columnWidth == width && columnGap == gap)
            return;

        columnWidth = width;
        columnGap = gap;
        resized();
    }

    void FootPanelComponent::setMiddleColumn (int x, int width)
    {
        if (middleX == x && middleWidth == width)
            return;

        middleX = x;
        middleWidth = width;
        resized();
        repaint();
    }

    void FootPanelComponent::open (const model::Subject& wanted)
    {
        if (showing == wanted)
            return;

        showing = wanted;
        build();

        const auto partShown = ! model::partForPanel (showing.kind).empty();
        copyButton.setVisible (partShown);
        pasteButton.setVisible (partShown);
        lightPanels();

        resized();
        repaint();
    }

    void FootPanelComponent::setPanels (std::vector<PanelDoor> doors)
    {
        if (doors == panelDoors)
            return;

        panelDoors = std::move (doors);

        for (auto& button : panelButtons)
            removeChildComponent (button.get());

        panelButtons.clear();

        for (const auto& door : panelDoors)
        {
            //  The label's first word on the button, the whole of it on the tooltip - the inspector's.
            const auto label = juce::String (door.label);
            auto button = std::make_unique<IconButton> (model::iconForPanel (door.word),
                                                        label.upToFirstOccurrenceOf (",", false, false).trim());

            button->setTooltip ("Shows here: " + label + (door.section ? juce::String (".")
                                                                       : juce::String (". Pressed again, shuts the panel.")));
            button->setWantsKeyboardFocus (false);

            /*  INSIDE THE CLICK, as the inspector's: opening another subject
                builds the editor below again, never these buttons, which only
                a new list replaces. */
            button->onClick = [this, door]
            {
                if (actions.openPanel)
                    actions.openPanel (door.cueId, door.word);
            };

            addAndMakeVisible (*button);
            panelButtons.push_back (std::move (button));
        }

        lightPanels();
        applyTheme (theme);
    }

    void FootPanelComponent::lightPanels()
    {
        const auto word = model::wordFor (showing.kind);

        for (std::size_t at = 0; at < panelButtons.size() && at < panelDoors.size(); ++at)
            panelButtons[at]->setToggleState (! word.empty() && panelDoors[at].word == word
                                                && panelDoors[at].cueId == showing.objectId,
                                              juce::dontSendNotification);
    }

    void FootPanelComponent::build()
    {
        /*  ONE EDITOR AT A TIME, built when the subject changes and destroyed
            with it. A kind that is not showing holds no component, so a panel
            on a waveform is not also carrying a fader bank nobody asked for. */
        waveform.reset();
        sends.reset();
        timeline.reset();
        curve.reset();
        eq.reset();
        dyn.reset();
        channels.reset();
        radios.reset();
        fadeMixer.reset();
        messages.reset();
        curves.reset();
        fx.reset();
        takePanel.reset();
        picture.reset();
        patchCanvas.reset();
        scriptEditor.reset();

        switch (showing.kind)
        {
            case model::Subject::Kind::code:
            {
                /*  A SCRIPT CUE'S CODE (namespace draft §66, AMT): written in
                    its language, one write per finished edit. */
                ScriptEditorComponent::Actions writing;
                writing.set = actions.set;
                writing.openInEditor = actions.editScript;
                writing.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                scriptEditor = std::make_unique<ScriptEditorComponent> (theme, std::move (writing));
                addAndMakeVisible (*scriptEditor);
                break;
            }

            case model::Subject::Kind::patch:
            {
                /*  A PROCESS CUE'S PATCH (namespace draft §51, PC.5): drawn
                    where Pd draws it, its boxes moved and deleted by hand. */
                PatchCanvasComponent::Actions drawing;
                drawing.set = actions.set;
                drawing.openInEditor = actions.editPatch;
                drawing.getEditor = actions.getPd;
                drawing.openHelp = actions.patchHelp;
                drawing.send = actions.playPatch;
                drawing.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                patchCanvas = std::make_unique<PatchCanvasComponent> (theme, std::move (drawing));
                addAndMakeVisible (*patchCanvas);
                break;
            }

            case model::Subject::Kind::picture:
            case model::Subject::Kind::grade:
            {
                /*  A VIDEO CUE'S PICTURE (namespace draft §47, AAG): its place
                    on its canvas, its colour, its mask - dragged and typed. A
                    fade's grade is the same panel on its Grading section
                    (§155). */
                PicturePanelComponent::Actions placing;
                placing.set = actions.set;
                placing.setMany = actions.setMany;
                placing.carryFont = actions.carryFont;
                placing.addFontFile = actions.addFontFile;
                placing.removeFont = actions.removeFont;
                placing.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                picture = std::make_unique<PicturePanelComponent> (theme, std::move (placing));
                addAndMakeVisible (*picture);
                break;
            }

            case model::Subject::Kind::messages:
            {
                /*  AN OSC CUE'S MESSAGES (namespace draft 45, O.5): a table of
                    them, the cue's own first, every value with its type and a
                    switch putting a curve on a number. */
                OscMessagesComponent::Actions editing;
                editing.set = actions.set;
                editing.setMany = actions.setMany;
                editing.createMessage = actions.createMessage;
                editing.promoteMessage = actions.promoteMessage;
                editing.createCurve = actions.createCurve;
                editing.removeObject = actions.removeObject;
                editing.chooseAddress = actions.chooseAddress;
                editing.widthOf = actions.widthOf;
                editing.keepWidth = actions.keepWidth;
                editing.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                messages = std::make_unique<OscMessagesComponent> (theme, std::move (editing));
                addAndMakeVisible (*messages);

                /*  AND ITS CURVES BESIDE IT (O.7), one at a time with the
                    cue's others faint behind (YT), with the cue's transport. */
                CurveLaneComponent::Actions drawing;
                drawing.set = actions.set;
                drawing.play = actions.play;
                drawing.stop = actions.stop;
                drawing.seek = actions.seek;
                drawing.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };
                drawing.arm = actions.curveArm;
                drawing.free = actions.curveFree;
                drawing.rec = actions.curveRec;
                drawing.record = actions.curveRecord;
                drawing.stopPass = actions.curveStop;

                curves = std::make_unique<CurveLaneComponent> (theme, std::move (drawing));
                addAndMakeVisible (*curves);
                break;
            }

            case model::Subject::Kind::fade:
            {
                /*  WHAT A FADE MOVES (namespace draft §26, PG): its doors open
                    the EQ and the curve in this same foot, on the fade, and a
                    plugin's own window on the fade. */
                FadeMixerComponent::Actions fading;
                fading.set = actions.set;
                fading.touch = actions.touch;
                fading.release = actions.release;
                fading.openEq = [this] (const std::string& fadeId)
                {
                    if (actions.openSubject)
                        actions.openSubject ({ model::Subject::Kind::eq, fadeId });
                };
                fading.openCurve = [this] (const std::string& fadeId)
                {
                    if (actions.openSubject)
                        actions.openSubject ({ model::Subject::Kind::curve, fadeId });
                };
                fading.openFx = [this] (const std::string& fadeId)
                {
                    if (actions.openSubject)
                        actions.openSubject ({ model::Subject::Kind::fx, fadeId });
                };
                fading.openPicture = [this] (const std::string& fadeId)
                {
                    if (actions.openSubject)
                        actions.openSubject ({ model::Subject::Kind::picture, fadeId });
                };
                fading.editPlugin = actions.editPlugin;
                fading.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                fadeMixer = std::make_unique<FadeMixerComponent> (theme, std::move (fading));
                addAndMakeVisible (*fadeMixer);
                break;
            }

            case model::Subject::Kind::take:
            {
                /*  THE TAKE (Phase 9c): its presses are the take verbs, a
                    dragged edge is the take's door, and a press on an edge
                    puts it on the master dial. */
                TakePanelComponent::Actions taking;
                taking.set = actions.set;
                taking.press = actions.pressTake;
                taking.keep = actions.keepTake;
                taking.pad = actions.padTake;
                taking.dial = actions.dial;
                taking.setMany = actions.setMany;
                taking.slice = actions.createSlice;
                taking.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                takePanel = std::make_unique<TakePanelComponent> (theme, std::move (taking));
                addAndMakeVisible (*takePanel);
                break;
            }

            case model::Subject::Kind::fx:
            {
                /*  THE CHAIN (author, 2026-09-25). Its EQ box opens the EQ in
                    this same foot, on the same cue - one editor at a time,
                    so asking for the EQ is asking the host for another
                    subject, never a second panel. */
                FxPanelComponent::Actions chaining;
                chaining.set = actions.set;
                chaining.createFx = actions.createFx;
                chaining.removeFx = actions.removeFx;
                chaining.moveFx = actions.moveFx;
                chaining.addPlugin = actions.addPlugin;
                chaining.load = actions.loadPlugins;
                chaining.edit = actions.editPlugin;
                chaining.openEq = [this] (const std::string& cueId)
                {
                    /*  ON THE NEXT MESSAGE, not inside the click: opening
                        another subject destroys this chain, and the button
                        that asked is one of its children. */
                    juce::MessageManager::callAsync ([self = juce::Component::SafePointer<FootPanelComponent> (this),
                                                      cueId]
                    {
                        if (self != nullptr && self->actions.openEqOn)
                            self->actions.openEqOn (cueId);
                    });
                };
                chaining.openTake = [this] (const std::string& cueId)
                {
                    //  On the next message, for the EQ box's reason.
                    juce::MessageManager::callAsync ([self = juce::Component::SafePointer<FootPanelComponent> (this),
                                                      cueId]
                    {
                        if (self != nullptr && self->actions.openTakeOn)
                            self->actions.openTakeOn (cueId);
                    });
                };
                chaining.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                fx = std::make_unique<FxPanelComponent> (theme, std::move (chaining));
                fx->setEditorWords (editorWords);
                addAndMakeVisible (*fx);
                break;
            }

            case model::Subject::Kind::channels:
            {
                /*  A MULTICHANNEL CUE'S TWO WAYS OF PLAYING (namespace draft
                    156): the grid it is mixed down by and its graph, or where
                    it lands on the matrix. */
                ChannelsPanelComponent::Actions routing;
                routing.set = actions.set;
                routing.preset = actions.presetMixdown;
                routing.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                channels = std::make_unique<ChannelsPanelComponent> (theme, std::move (routing));
                addAndMakeVisible (*channels);
                break;
            }

            case model::Subject::Kind::radios:
            {
                /*  EVERY WATCHED RADIO MIC (namespace draft §161, BOU), pinned
                    until shut: no cue's, so no cue's name in the head. */
                RadiosPanelComponent::Actions watching;
                watching.pick = actions.pickCue;
                watching.stopWatching = actions.stopWatching;
                watching.unmuteReceiver = actions.unmuteReceiver;
                radios = std::make_unique<RadiosPanelComponent> (theme, std::move (watching), false);
                addAndMakeVisible (*radios);
                break;
            }

            case model::Subject::Kind::dyn:
            {
                /*  A SOUND'S OWN DYNAMICS (namespace draft §141): a compressor,
                    a gate, the filter on what they hear and the key. */
                DynPanelComponent::Actions dynamics;
                dynamics.set = actions.set;
                dynamics.reset = actions.resetDyn;
                dynamics.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                dyn = std::make_unique<DynPanelComponent> (theme, std::move (dynamics));
                addAndMakeVisible (*dyn);
                break;
            }

            case model::Subject::Kind::eq:
            {
                EqPanelComponent::Actions shaping;
                shaping.set = actions.set;
                shaping.setMany = actions.setMany;
                shaping.reset = actions.resetEq;
                shaping.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                shaping.dial = actions.dial;

                eq = std::make_unique<EqPanelComponent> (theme, std::move (shaping));
                eq->showDial (dialed);
                addAndMakeVisible (*eq);
                break;
            }

            case model::Subject::Kind::curve:
            {
                CurveEditorComponent::Actions drawing;
                drawing.set = actions.set;
                drawing.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                curve = std::make_unique<CurveEditorComponent> (theme, std::move (drawing));
                addAndMakeVisible (*curve);
                break;
            }

            case model::Subject::Kind::timeline:
            {
                TimelineComponent::Actions arranging;
                arranging.set = actions.set;
                arranging.openOn = actions.openTimelineOn;
                arranging.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                timeline = std::make_unique<TimelineComponent> (theme, std::move (arranging));
                addAndMakeVisible (*timeline);
                break;
            }

            case model::Subject::Kind::sends:
            {
                SendMixerComponent::Actions mixing;
                mixing.set = actions.set;
                mixing.setMany = actions.setMany;
                mixing.touch = actions.touch;
                mixing.release = actions.release;
                mixing.createSend = actions.createSend;
                mixing.removeSend = actions.removeObject;

                mixing.dial = actions.dial;
                mixing.openAux = [this] (const std::string& auxId)
                {
                    if (actions.openSubject)
                        actions.openSubject ({ model::Subject::Kind::sends, auxId });
                };

                sends = std::make_unique<SendMixerComponent> (theme, std::move (mixing));
                sends->showDial (dialed);
                addAndMakeVisible (*sends);
                break;
            }

            case model::Subject::Kind::waveform:
            {
                WaveformEditorComponent::Actions editing;
                editing.set = actions.set;
                editing.setMany = actions.setMany;

                //  Curves copied and pasted (namespace draft §174): one kept here, past this editor; all as a part.
                editing.keepCurve = [this] (const model::CurveClip& clip) { keptCurve = clip; };
                editing.keptCurve = [this] { return keptCurve; };
                editing.copyPart = actions.copyPart;
                editing.pastePart = actions.pastePart;
                editing.createRange = actions.createRange;
                editing.removeRange = actions.removeObject;
                editing.splitRange = actions.splitRange;
                editing.splitWhole = actions.splitWhole;
                editing.spanRanges = actions.spanRanges;
                editing.sliceSpan = actions.sliceSpan;
                editing.createMarker = actions.createMarker;
                editing.removeMarker = actions.removeObject;
                editing.splitSection = actions.splitSection;
                editing.joinSection = actions.joinSection;
                editing.moveSection = actions.moveSection;
                editing.removeSection = actions.removeSection;
                editing.edgeSection = actions.edgeSection;
                editing.slideSection = actions.slideSection;
                editing.fadeSection = actions.fadeSection;
                editing.curveSection = actions.curveSection;
                editing.splitSpan = actions.splitSpan;
                editing.deleteSpan = actions.deleteSpan;
                editing.freezeEdit = actions.freezeEdit;
                editing.unfreezeEdit = actions.unfreezeEdit;
                editing.play = actions.play;
                editing.stop = actions.stop;
                editing.seek = actions.seek;
                editing.laneArm = actions.laneArm;
                editing.laneFree = actions.laneFree;
                editing.laneRecord = actions.laneRecord;
                editing.laneStop = actions.laneStop;
                editing.laneRec = actions.laneRec;
                editing.laneShow = actions.laneShow;
                editing.writeLane = actions.writeLane;
                editing.say = [this] (const juce::String& sentence)
                {
                    note = sentence;
                    repaint();
                };

                waveform = std::make_unique<WaveformEditorComponent> (theme, std::move (editing));
                addAndMakeVisible (*waveform);
                break;
            }

            case model::Subject::Kind::none:
                break;
        }
    }

    void FootPanelComponent::showEditedEqHandle (int handle)
    {
        if (eq != nullptr)
            eq->setEditedHandle (handle);
    }

    void FootPanelComponent::showDial (const std::string& address)
    {
        dialed = address;

        if (eq != nullptr)
            eq->showDial (address);

        if (sends != nullptr)
            sends->showDial (address);
    }

    void FootPanelComponent::commitTyping()
    {
        if (picture != nullptr)
            picture->commitTyping();

        if (patchCanvas != nullptr)
            patchCanvas->writeTyping();

        if (scriptEditor != nullptr)
            scriptEditor->commit();

        if (channels != nullptr)
            channels->commitTyping();
    }

    bool FootPanelComponent::stillWriting() const noexcept
    {
        return (waveform != nullptr && waveform->stillWriting()) || (sends != nullptr && sends->stillWriting());
    }

    void FootPanelComponent::show (const model::FootReading& reading,
                                   std::shared_ptr<const audio::MediaRecords> media,
                                   std::shared_ptr<const audio::TakePictureSet> takes)
    {
        /*  WHAT IT IS SHOWING AND WHAT THAT THING IS CALLED. Said in the title
            rather than left to the drawing, because a panel that opens on one
            of several subjects has to answer "which" before it answers
            anything else. */
        auto wanted = juce::String();

        switch (showing.kind)
        {
            //  A movie's is its strip (§47), the word its inspector's button wears.
            case model::Subject::Kind::waveform:
                wanted = reading.movie ? "Strip" : "Waveform";
                break;

            case model::Subject::Kind::sends:
                wanted = "Send levels";
                break;

            case model::Subject::Kind::timeline:
                wanted = "Timeline";
                break;

            case model::Subject::Kind::curve:
                wanted = "Fade curve";
                break;

            case model::Subject::Kind::eq:
                wanted = "EQ";
                break;

            case model::Subject::Kind::dyn:
                wanted = "Dynamics";
                break;

            case model::Subject::Kind::fx:
                wanted = "FX";      // a fade's too, as an audio cue's (2026-12-01)
                break;

            case model::Subject::Kind::take:
                wanted = "Take";
                break;

            /*  A FADE'S SECTIONS BY THEIR NAMES (namespace draft §155): its
                mixer is its Sends on a sound, its trim on a DCA or a group. */
            case model::Subject::Kind::fade:
                wanted = reading.fadeMix.hasEq ? "Sends" : "Fade";
                break;

            case model::Subject::Kind::messages:
                wanted = "Messages";
                break;

            case model::Subject::Kind::picture:
                wanted = reading.cueKind == "fade" ? "Geometry" : "Picture";
                break;

            case model::Subject::Kind::grade:
                wanted = "Grading";
                break;

            case model::Subject::Kind::patch:
                wanted = "Patch";
                break;

            case model::Subject::Kind::code:
                wanted = "Code";
                break;

            case model::Subject::Kind::channels:
                wanted = "Channels";
                break;

            case model::Subject::Kind::radios:
                wanted = "Radio mics";
                break;

            case model::Subject::Kind::none:
                break;
        }

        /*  THE CUE BY NAME, AFTER A PICTURE OF ITS KIND (2026-09-30), rather
            than joined to the panel's word by a dash: two pictures and two
            words, each saying one thing. */
        const auto wantedCue = juce::String (reading.cueName);
        const auto wantedIcon = model::iconForPanel (model::wordFor (showing.kind));
        const auto wantedCueIcon = reading.cueName.empty() ? model::Icon::none : model::iconFor (reading.cueKind);
        const auto wantedAccent = model::accentFor (reading.cueKind);

        if (wanted != title || wantedCue != titleCue || wantedIcon != titleIcon
              || wantedCueIcon != cueIcon || wantedAccent != cueAccent)
        {
            title = wanted;
            titleCue = wantedCue;
            titleIcon = wantedIcon;
            cueIcon = wantedCueIcon;
            cueAccent = wantedAccent;
            applyTheme (theme);     // the panel buttons lit in the cue's accent
            repaint();
        }

        if (waveform != nullptr)
            waveform->show (reading, std::move (media));

        /*  NOT HIDDEN WHEN THERE IS NOTHING TO DRAW: the mixer says why
            itself, as the waveform editor does. A panel that went blank would
            leave somebody wondering whether the show has no mixes, whether
            this cue plays nothing, or whether the window has stopped. */
        if (sends != nullptr)
            sends->show (reading);

        if (timeline != nullptr)
            timeline->show (reading);

        if (curve != nullptr)
            curve->show (reading);

        if (eq != nullptr)
            eq->show (reading);

        if (dyn != nullptr)
            dyn->show (reading);

        if (channels != nullptr)
            channels->show (reading);

        if (radios != nullptr)
            radios->show (reading.radios);

        if (fadeMixer != nullptr)
            fadeMixer->show (reading);

        if (messages != nullptr)
            messages->show (reading.oscMessages);

        if (curves != nullptr)
            curves->show (reading.oscCurves, reading.running, reading.position, reading.runId);

        if (fx != nullptr)
            fx->show (reading);

        if (takePanel != nullptr)
            takePanel->show (reading, std::move (takes));

        if (picture != nullptr)
            picture->show (reading, media);

        if (patchCanvas != nullptr)
            patchCanvas->show (reading.patch);

        if (scriptEditor != nullptr)
            scriptEditor->show (reading.code);
    }

    std::optional<double> FootPanelComponent::heldEdge() const
    {
        return waveform != nullptr ? waveform->heldEdge() : std::nullopt;
    }

    std::string FootPanelComponent::heldEdgeWord() const
    {
        return waveform != nullptr ? waveform->heldEdgeWord() : std::string {};
    }

    std::optional<double> FootPanelComponent::stripPlayhead() const
    {
        return waveform != nullptr ? std::optional<double> (waveform->playhead()) : std::nullopt;
    }

    void FootPanelComponent::setCuePicture (const juce::Image& cuePicture)
    {
        if (picture != nullptr)
            picture->setPicture (cuePicture);
    }

    void FootPanelComponent::setPasteable (bool pasteable, const juce::String& why)
    {
        if (pasteButton.isEnabled() != pasteable)
            pasteButton.setEnabled (pasteable);

        if (pasteButton.getTooltip() != why)
            pasteButton.setTooltip (why);
    }

    void FootPanelComponent::showMeasures (const std::string& cueId, const std::vector<model::Measure>& spans)
    {
        if (waveform != nullptr && showing.kind == model::Subject::Kind::waveform && showing.objectId == cueId)
            waveform->showMeasures (spans);
    }

    void FootPanelComponent::setEditorWords (std::map<std::string, std::string> words)
    {
        /*  KEPT HERE AS WELL, so a chain built after the words arrived - the
            panel reopened, or pointed at another cue - starts with them
            rather than blank for a pass. */
        editorWords = std::move (words);

        if (fx != nullptr)
            fx->setEditorWords (editorWords);
    }

    bool FootPanelComponent::overGrip (juce::Point<int> where) const
    {
        return where.y <= gripHeight();
    }

    void FootPanelComponent::paint (juce::Graphics& g)
    {
        g.fillAll (Look::colour (theme, "panel"));

        /*  THE LINE ALONG THE TOP IS THE EDGE AND THE GRIP, one thing, because
            the edge is where a hand goes to change a height and a separate
            handle would be a second thing to find. */
        g.setColour (Look::colour (theme, dragging ? "picked" : "rule"));
        g.fillRect (0, 0, getWidth(), dragging ? 2 : 1);

        const auto row = juce::roundToInt (theme.row * theme.type);
        auto head = juce::Rectangle<int> (0, gripHeight(), getWidth(), row).reduced (10, 0);

        head.removeFromRight (row);   // the close button's place
        head.removeFromRight (headButtons);

        /*  WITH THE PANEL BUTTONS UNDER THE INSPECTOR, the title keeps to the
            left of them and the note goes after them (§96). */
        auto noteArea = head;

        if (headLeft > 0)
        {
            noteArea = head.withLeft (juce::jmin (head.getRight(), headRunEnd + row / 3));
            head = head.withRight (juce::jmax (head.getX(), headLeft - row / 3));
        }

        /*  WHAT IT IS, THEN WHOSE: the panel's picture and word, and the cue's
            kind as a picture in its accent before the cue's name. */
        const auto iconSide = static_cast<float> (row) * 0.58f;
        const auto font = Look::font (theme, 13.0f);
        const auto ink = Look::colour (theme, "ink-dim");

        icons::draw (g, titleIcon, head.removeFromLeft (row).toFloat().withSizeKeepingCentre (iconSide, iconSide),
                     ink);
        head.removeFromLeft (row / 8);

        g.setColour (ink);
        g.setFont (font);
        g.drawText (title, head, juce::Justification::centredLeft, true);

        if (titleCue.isNotEmpty())
        {
            auto after = head.withTrimmedLeft (juce::GlyphArrangement::getStringWidthInt (font, title) + row / 2);

            icons::draw (g, cueIcon, after.removeFromLeft (row).toFloat().withSizeKeepingCentre (iconSide, iconSide),
                         Look::colour (theme, cueAccent.c_str()));
            after.removeFromLeft (row / 8);

            g.setColour (Look::colour (theme, "ink"));
            g.drawText (titleCue, after, juce::Justification::centredLeft, true);
        }

        if (note.isNotEmpty())
        {
            g.setColour (Look::colour (theme, "ink-off"));
            g.setFont (Look::font (theme, 12.0f));
            g.drawText (note, noteArea, juce::Justification::centredRight, true);
        }
    }

    void FootPanelComponent::resized()
    {
        auto area = getLocalBounds();
        area.removeFromTop (gripHeight());

        const auto row = juce::roundToInt (theme.row * theme.type);
        auto head = area.removeFromTop (row);

        shut.setBounds (head.removeFromRight (row + 10).reduced (6, 3));

        /*  PASTE NEAREST THE CLOSE BUTTON AND COPY BEFORE IT, as they read: a
            word each while the head has room for both beside the title, the
            pictures alone when it has not. */
        headButtons = 0;

        if (copyButton.isVisible())
        {
            const auto height = row - 6;
            const auto roomy = head.getWidth() > 520;

            for (auto* button : { &pasteButton, &copyButton })
            {
                button->setWordShown (roomy);
                const auto width = roomy ? button->idealWidth (height) : height + 6;
                button->setBounds (head.removeFromRight (width + 4).withTrimmedLeft (4).withSizeKeepingCentre (width, height));
                headButtons += width + 4;
            }
        }

        /*  THE PANEL BUTTONS UNDER THE INSPECTOR'S OWN (namespace draft §96;
            the author, 2026-10-19: "a fixed position for them ... on the same
            line as the ones in the inspector"): laid across its column by the
            function that lays the inspector's, so each sits under its twin
            and Copy and Paste, which some panels have and some have not,
            never move them. Kept short of Copy where a narrow running pane
            would bring the two together. */
        headLeft = headRunEnd = 0;

        if (! panelButtons.empty() && middleWidth > 0)
        {
            const auto inset = row / 3;
            const auto barHeight = row + row / 3 - 2 * (row / 6);   // the inspector's bar, measured alike
            auto bar = juce::Rectangle<int> (middleX + inset, head.getCentreY() - barHeight / 2,
                                             middleWidth - 2 * inset, barHeight);
            bar = bar.withRight (juce::jmin (bar.getRight(), head.getRight() - 4));

            if (bar.getWidth() > 0)
            {
                layPanelRun (panelButtons, bar, row, row - 6);
                headLeft = bar.getX();
                headRunEnd = panelButtons.back()->getRight();
            }
        }

        /*  WITH NO COLUMN TOLD, before them from the right as the inspector's
            run: words while the head keeps room for the title beside them,
            the pictures alone when it does not - never one dropped (§94). */
        else if (! panelButtons.empty())
        {
            const auto height = row - 6;
            const auto room = head.getWidth() - 220;
            auto withWords = 0;

            for (auto& button : panelButtons)
                withWords += button->idealWidth (height) + 4;

            const auto roomy = withWords <= room;
            auto widths = std::vector<int> {};
            auto total = 0;

            for (auto& button : panelButtons)
            {
                button->setWordShown (roomy);
                widths.push_back (roomy ? button->idealWidth (height) : height + 6);
                total += widths.back() + 4;
            }

            auto bar = head.removeFromRight (std::min (total, std::max (0, head.getWidth())));
            headButtons += bar.getWidth();

            for (std::size_t at = 0; at < panelButtons.size(); ++at)
                panelButtons[at]->setBounds (bar.removeFromLeft (widths[at] + 4).withTrimmedLeft (4)
                                                .withSizeKeepingCentre (widths[at], height));
        }

        if (waveform != nullptr)
        {
            /*  NO INSET OF ITS OWN ACROSS. The picture's left edge is the cue
                list's left edge and the table's left edge is the running
                pane's, which is what makes the foot read as being under the
                window rather than beside it. */
            waveform->setRightColumn (columnWidth, columnGap);
            waveform->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));
        }

        if (sends != nullptr)
            sends->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (timeline != nullptr)
            timeline->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (curve != nullptr)
            curve->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (eq != nullptr)
            eq->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (dyn != nullptr)
            dyn->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (channels != nullptr)
            channels->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (radios != nullptr)
            radios->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (fadeMixer != nullptr)
            fadeMixer->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (picture != nullptr)
            picture->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (patchCanvas != nullptr)
            patchCanvas->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (scriptEditor != nullptr)
            scriptEditor->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        /*  THE TABLE ON THE LEFT AND THE CURVES ON THE RIGHT, the table as
            wide as the inspector and the cue list's own column would allow it
            and never more than half. */
        if (messages != nullptr)
        {
            auto inner = area.withTrimmedTop (2).withTrimmedBottom (2);

            if (curves != nullptr)
            {
                const auto tableWidth = juce::jmin (inner.getWidth() / 2, juce::jmax (420, inner.getWidth() * 2 / 5));
                messages->setBounds (inner.removeFromLeft (tableWidth));
                inner.removeFromLeft (6);
                curves->setBounds (inner);
            }
            else
            {
                messages->setBounds (inner);
            }
        }

        if (fx != nullptr)
            fx->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));

        if (takePanel != nullptr)
            takePanel->setBounds (area.withTrimmedTop (2).withTrimmedBottom (2));
    }

    void FootPanelComponent::mouseMove (const juce::MouseEvent& event)
    {
        setMouseCursor (overGrip (event.getPosition()) ? juce::MouseCursor::UpDownResizeCursor
                                                       : juce::MouseCursor::NormalCursor);
    }

    void FootPanelComponent::mouseDown (const juce::MouseEvent& event)
    {
        dragging = overGrip (event.getPosition());
        dragFrom = event.getScreenY();

        if (dragging)
            repaint();
    }

    void FootPanelComponent::mouseDrag (const juce::MouseEvent& event)
    {
        if (! dragging || actions.resizeBy == nullptr)
            return;

        /*  UPWARDS MAKES IT TALLER, which is the direction the edge moves. The
            Shell clamps: how much of the window this may take is the window's
            question and not the panel's. */
        const auto moved = dragFrom - event.getScreenY();

        if (moved != 0)
        {
            actions.resizeBy (moved);
            dragFrom = event.getScreenY();
        }
    }
}

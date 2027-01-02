# This file is part of Go.dot — https://github.com/pob31/go.dot
#
# Copyright (C) 2026 Pierre-Olivier Boulant
#
# Go.dot is free software: you can redistribute it and/or modify it under the
# terms of the GNU General Public License as published by the Free Software
# Foundation, either version 3 of the License, or (at your option) any later
# version. Go.dot is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
# or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
# (LICENSE, at the repository root) for more details.
#
# SPDX-License-Identifier: GPL-3.0-or-later

# =============================================================================
# src/ — the product library and the product binary. Two targets, nothing else:
#
#   wfg_engine  (alias wfg::engine)  STATIC      our code
#   wfg                              EXECUTABLE  the product binary
#
# Everything this directory needs from the build system arrives through the
# three targets cmake/WfgThirdParty.cmake defines — wfg::deps (headers, the
# JUCE/Tracktion macro environment, cxx_std_20, the platform options),
# wfg::thirdparty (the ONE place the 31 JUCE/TE vendor TUs compile) and
# wfg::warnings (our warning policy, and -Werror under the `strict` preset).
#
# This file therefore sets no CMAKE_* variable of its own, calls no project()
# or enable_testing(), and names no juce:: or tracktion:: module target. If you
# find yourself reaching for one of those, the wiring belongs in
# cmake/WfgThirdParty.cmake and not here: a module linked directly from this
# directory would put that module's .cpp files into a SECOND target's compile
# and give us two copies of JUCE with two different macro environments.
# =============================================================================

# -----------------------------------------------------------------------------
# wfg_engine — the engine library.
#
# Phase 1 subsystems, in the order they depend on each other:
#
#   osc/      the value type of the whole control plane (OSC 1.1), the one
#             number formatter every text surface writes through, the codec that
#             puts both on a wire, and the UDP socket that says who sent what
#   document/ the show document: the schema generated from the parameter table,
#             stable identifiers, canonical XML, and the commands that are the
#             only way any of it changes; then the bundle it lives in - what
#             someone decided, what the engine was doing, and the RELAX NG
#             grammar that lets somebody else's validator have an opinion
#   json/     JSON, read. Ours rather than JUCE's, and measured: JUCE's parser
#             overflows an int64 on a long integer literal and returns a
#             different number (see JsonValue.h). Mounts read other people's
#             range bounds through this
#   command/  named commands, their signatures, and the single ordered queue
#             every mutation arrives on
#   log/      the tick-indexed flight recorder (PRD §3.15) and deterministic
#             replay — built before there is anything to record, deliberately
#   cue/      the cue list's pointer: where GO will act, which list it acts on,
#             and the commands that move it. It owns no data - the standby is an
#             attribute of the show; this is the arithmetic of moving it
#   clock/    the sample counter every other clock derives from (PRD §3.4), the
#             50 Hz tick derived from it, and the thread that turns one into the
#             other - plus a paced stand-in for the audio device Phase 2 brings
#   tree/     the /godot namespace: a projection of the document and the
#             engine's own counters, published once per tick as an immutable
#             snapshot the server threads read without ever waiting on the model
#   Engine    the facade that ties them together; Console the command line
#
# Header-only files are listed as sources on purpose: without them an IDE's
# project tree shows a library with three files in it, and the headers are
# where most of the reasoning lives.
# -----------------------------------------------------------------------------
add_library(wfg_engine STATIC
    wfg/engine/app/Associate.cpp
    wfg/engine/app/Associate.h
    wfg/engine/app/FolderIcon.cpp
    wfg/engine/app/FolderIcon.h
    wfg/engine/app/MachinePower.cpp
    wfg/engine/app/MachinePower.h
    wfg/engine/app/RealtimeRights.cpp
    wfg/engine/app/RealtimeRights.h
    wfg/engine/app/OpenShows.cpp
    wfg/engine/app/OpenShows.h
    wfg/engine/app/OnScreen.cpp
    wfg/engine/app/OnScreen.h
    wfg/engine/app/PressTime.cpp
    wfg/engine/app/PressTime.h
    wfg/engine/app/Raise.cpp
    wfg/engine/app/Raise.h
    wfg/engine/app/RecentShows.cpp
    wfg/engine/app/RecentShows.h
    wfg/engine/app/Spaces.cpp
    wfg/engine/app/Spaces.h
    wfg/engine/app/StartupReport.cpp
    wfg/engine/app/StartupReport.h
    wfg/engine/app/Utf8Arguments.cpp
    wfg/engine/app/Utf8Arguments.h
    wfg/engine/app/WindowApplication.cpp
    wfg/engine/app/WindowApplication.h
    wfg/engine/audio/AudioSettings.cpp
    wfg/engine/audio/AudioSettings.h
    wfg/engine/audio/CardSound.cpp
    wfg/engine/audio/CardSound.h
    wfg/engine/audio/OutputTestSignal.h
    wfg/engine/Engine.cpp
    wfg/engine/Engine.h
    wfg/engine/Console.cpp
    wfg/engine/Console.h
    wfg/engine/cue/CueCommands.cpp
    wfg/engine/cue/CueCommands.h
    wfg/engine/cue/CueList.cpp
    wfg/engine/cue/CurveJob.h
    wfg/engine/cue/FadeJob.h
    wfg/engine/cue/SeatedPicture.h
    wfg/engine/cue/GroupJob.h
    wfg/engine/cue/FadeJob.cpp
    wfg/engine/cue/OscJob.h
    wfg/engine/cue/OscJob.cpp
    wfg/engine/cue/Run.h
    wfg/engine/cue/Run.cpp
    wfg/engine/cue/ListState.h
    wfg/engine/cue/ListState.cpp
    wfg/engine/cue/DohSetting.h
    wfg/engine/cue/DohSetting.cpp
    wfg/engine/cue/AutoName.h
    wfg/engine/cue/AutoName.cpp
    wfg/engine/cue/ShowWalk.h
    wfg/engine/cue/Override.h
    wfg/engine/cue/GroupJoin.h
    wfg/engine/cue/GroupJoin.cpp
    wfg/engine/cue/GroupMode.h
    wfg/engine/cue/Solver.h
    wfg/engine/cue/Solver.cpp
    wfg/engine/cue/SlotAnalysis.h
    wfg/engine/cue/SlotAnalysis.cpp
    wfg/engine/cue/SamplerLayout.h
    wfg/engine/cue/SamplerLayout.cpp
    wfg/engine/cue/PlayedMedia.cpp
    wfg/engine/cue/PlayedMedia.h
    wfg/engine/cue/Preparedness.h
    wfg/engine/cue/Preparedness.cpp
    wfg/engine/cue/RunCommands.h
    wfg/engine/cue/RunCommands.cpp
    wfg/engine/cue/RunNames.h
    wfg/engine/cue/RunNames.cpp
    wfg/engine/cue/Runner.h
    wfg/engine/cue/Runner.cpp
    wfg/engine/cue/RunnerSeat.cpp
    wfg/engine/cue/RunnerTime.cpp
    wfg/engine/cue/PictureSpec.h
    wfg/engine/cue/PictureSpec.cpp
    wfg/engine/cue/InsertChain.h
    wfg/engine/cue/InsertChain.cpp
    wfg/engine/cue/SendPlacement.h
    wfg/engine/cue/SendPlacement.cpp
    wfg/engine/cue/Mixdown.h
    wfg/engine/cue/Mixdown.cpp
    wfg/engine/cue/CueList.h
    wfg/engine/cue/TriggerIndex.h
    wfg/engine/cue/TriggerIndex.cpp
    wfg/engine/cue/KeyChord.h
    wfg/engine/cue/KeyChord.cpp
    wfg/engine/binding/BindingBridge.h
    wfg/engine/binding/BindingBridge.cpp
    wfg/engine/binding/BindingIndex.h
    wfg/engine/binding/BindingIndex.cpp
    wfg/engine/binding/Scaling.h
    wfg/engine/binding/Scaling.cpp
    wfg/engine/cue/DcaTable.h
    wfg/engine/cue/LiveRows.h
    wfg/engine/cue/LiveRows.cpp
    wfg/engine/cue/TakeTable.h
    wfg/engine/cue/TakeTable.cpp
    wfg/engine/cue/TextFields.cpp
    wfg/engine/cue/TextFields.h
    wfg/engine/cue/TakeCommands.h
    wfg/engine/cue/TakeCommands.cpp
    wfg/engine/cue/LaneTable.h
    wfg/engine/cue/ParamLanes.h
    wfg/engine/cue/AuxLoops.h
    wfg/engine/cue/LaneRecording.h
    wfg/engine/cue/LaneRecording.cpp
    wfg/engine/cue/LaneCommands.h
    wfg/engine/cue/LaneCommands.cpp
    wfg/engine/cue/CurveTable.h
    wfg/engine/cue/CurveCommands.h
    wfg/engine/cue/CurveCommands.cpp
    wfg/engine/cue/RateStep.h
    wfg/engine/cue/LiveEdits.h
    wfg/engine/cue/LiveEdits.cpp
    wfg/engine/cue/UndoStep.h
    wfg/engine/cue/UndoStep.cpp
    wfg/engine/cue/FxValues.h
    wfg/engine/cue/FxValues.cpp
    wfg/engine/cue/FxRows.h
    wfg/engine/cue/FxRows.cpp
    wfg/engine/cue/FadeMoves.h
    wfg/engine/cue/FadeMoves.cpp
    wfg/engine/cue/FadeShape.cpp
    wfg/engine/cue/FadeShape.h
    wfg/engine/cue/FadeMoveRows.h
    wfg/engine/cue/FadeMoveRows.cpp
    wfg/engine/mcp/AgentCommands.cpp
    wfg/engine/mcp/AgentCommands.h
    wfg/engine/mcp/AgentGuide.cpp
    wfg/engine/mcp/AgentGuide.h
    wfg/engine/mcp/AgentHub.cpp
    wfg/engine/mcp/AgentHub.h
    wfg/engine/mcp/AgentKnowledge.h
    wfg/engine/mcp/AgentServer.cpp
    wfg/engine/mcp/AgentServer.h
    wfg/engine/midi/MidiInputs.h
    wfg/engine/midi/MidiInputs.cpp
    wfg/engine/midi/MidiService.cpp
    wfg/engine/midi/MidiService.h
    wfg/engine/midi/MidiSink.h
    wfg/engine/midi/MidiMessages.h
    wfg/engine/midi/MidiMessages.cpp
    wfg/engine/midi/MidiSender.h
    wfg/engine/midi/PortTable.h
    wfg/engine/midi/MidiSender.cpp
    wfg/engine/midi/SendQueue.h
    wfg/engine/midi/SendQueue.cpp
    wfg/engine/midi/PortBinder.h
    wfg/engine/midi/PortBinder.cpp
    wfg/engine/midi/MtcLane.h
    wfg/engine/midi/MtcLane.cpp
    wfg/engine/midi/MtcInbox.h
    wfg/engine/midi/MtcInbox.cpp
    wfg/engine/midi/MidiPlay.h
    wfg/engine/midi/MidiPlay.cpp
    wfg/engine/surface/McuCodec.h
    wfg/engine/surface/McuCodec.cpp
    wfg/engine/surface/FaderCurve.h
    wfg/engine/surface/SurfaceProfile.h
    wfg/engine/surface/PuckReport.h
    wfg/engine/surface/SpaceMouse.h
    wfg/engine/surface/SpaceMouse.cpp
    wfg/engine/surface/StreamDeckReport.h
    wfg/engine/surface/StreamDeckReport.cpp
    wfg/engine/surface/HidLibrary.h
    wfg/engine/surface/HidLibrary.cpp
    wfg/engine/surface/DeckPicture.h
    wfg/engine/surface/DeckPainter.h
    wfg/engine/surface/DeckPainter.cpp
    wfg/engine/surface/StreamDeck.h
    wfg/engine/surface/StreamDeck.cpp
    wfg/engine/surface/DeckLayout.h
    wfg/engine/surface/DeckLayout.cpp
    wfg/engine/surface/DeckBridge.h
    wfg/engine/surface/DeckBridge.cpp
    wfg/engine/process/PatchText.h
    wfg/engine/process/PatchText.cpp
    wfg/engine/process/ProcessInstance.h
    wfg/engine/process/PdInstance.h
    wfg/engine/process/PdInstance.cpp
    wfg/engine/process/PatchThread.h
    wfg/engine/process/PatchThread.cpp
    wfg/engine/process/ProcessHost.h
    wfg/engine/process/ProcessHost.cpp
    wfg/engine/process/ScriptInstance.h
    wfg/engine/process/ScriptInstance.cpp
    wfg/engine/process/JsLanguage.h
    wfg/engine/process/JsLanguage.cpp
    wfg/engine/process/LuaLanguage.h
    wfg/engine/process/LuaLanguage.cpp
    wfg/engine/process/ScriptText.h
    wfg/engine/process/ScriptText.cpp
    wfg/engine/process/SavedAt.h
    wfg/engine/process/ScriptEditing.h
    wfg/engine/process/ScriptEditing.cpp
    wfg/engine/process/PatchEditor.h
    wfg/engine/process/PatchEditor.cpp
    wfg/engine/process/EditorDesk.h
    wfg/engine/process/EditorDesk.cpp
    wfg/engine/pair/Hold.h
    wfg/engine/pair/MachineLocal.h
    wfg/engine/pair/MachineLocal.cpp
    wfg/engine/pair/PairSettings.h
    wfg/engine/pair/PairSettings.cpp
    wfg/engine/pair/LinkReading.h
    wfg/engine/pair/PeerLink.h
    wfg/engine/pair/PeerLink.cpp
    wfg/engine/pair/Follow.h
    wfg/engine/pair/Follow.cpp
    wfg/engine/pair/Leadership.h
    wfg/engine/pair/Leadership.cpp
    wfg/engine/pair/Presence.h
    wfg/engine/pair/Presence.cpp
    wfg/engine/pair/SavePump.h
    wfg/engine/pair/Position.h
    wfg/engine/pair/Position.cpp
    wfg/engine/pair/Summary.h
    wfg/engine/pair/Summary.cpp
    wfg/engine/pair/ShowCheck.h
    wfg/engine/pair/ShowCheck.cpp
    wfg/engine/pair/ClockMap.h
    wfg/engine/pair/ClockMap.cpp
    wfg/engine/serial/SerialLink.cpp
    wfg/engine/serial/SerialTable.cpp
    wfg/engine/serial/Slip.cpp
    wfg/engine/serial/Angles.cpp
    wfg/engine/mqtt/Packet.cpp
    wfg/engine/mqtt/Session.cpp
    wfg/engine/mqtt/Broker.cpp
    wfg/engine/mqtt/Words.cpp
    wfg/engine/net/Http.cpp
    wfg/engine/net/SscV2.cpp
    wfg/engine/net/TlsStream.cpp
    wfg/engine/serial/TcpLink.cpp
    wfg/engine/serial/UdpLink.cpp
    wfg/engine/surface/SurfaceProfile.cpp
    wfg/engine/surface/SurfacePages.h
    wfg/engine/surface/SurfacePages.cpp
    wfg/engine/surface/SurfaceBridge.h
    wfg/engine/surface/DcaColour.cpp
    wfg/engine/surface/DcaColour.h
    wfg/engine/surface/DcaKnob.cpp
    wfg/engine/surface/DcaKnob.h
    wfg/engine/surface/SurfaceBridge.cpp
    wfg/engine/surface/SurfaceTable.h
    wfg/engine/surface/SurfaceCommands.h
    wfg/engine/surface/SurfaceCommands.cpp
    wfg/engine/plugin/PluginTable.h
    wfg/engine/plugin/Catalogue.h
    wfg/engine/plugin/Catalogue.cpp
    wfg/engine/plugin/PluginMeasure.h
    wfg/engine/plugin/PluginScan.h
    wfg/engine/plugin/PluginScan.cpp
    wfg/engine/plugin/KnownList.h
    wfg/engine/plugin/ScanTable.h
    wfg/engine/plugin/ScanJob.h
    wfg/engine/plugin/ScanJob.cpp
    wfg/engine/plugin/ProcessUtil.h
    wfg/engine/plugin/ChildLaunch.h
    wfg/engine/plugin/ChildLaunch.cpp
    wfg/engine/plugin/SharedRegion.h
    wfg/engine/plugin/LaneMapping.h
    wfg/engine/plugin/ScratchBlock.h
    wfg/engine/plugin/BlockFence.h
    wfg/engine/plugin/ProxyLane.h
    wfg/engine/plugin/ProxyLane.cpp
    wfg/engine/plugin/ProxyHost.h
    wfg/engine/plugin/ProxyHost.cpp
    wfg/engine/plugin/TestGainState.h
    wfg/engine/plugin/PluginLoad.h
    wfg/engine/plugin/PluginLoad.cpp
    wfg/engine/plugin/PluginHostChild.h
    wfg/engine/plugin/PluginHostChild.cpp
    wfg/engine/plugin/WorkgroupShare.h
    wfg/engine/plugin/WorkgroupShare.cpp
    wfg/engine/plugin/EditorRegion.h
    wfg/engine/plugin/EditorHost.h
    wfg/engine/plugin/EditorHost.cpp
    wfg/engine/plugin/PluginEditorChild.h
    wfg/engine/plugin/PluginEditorChild.cpp
    wfg/engine/plugin/PluginCommands.h
    wfg/engine/plugin/PluginCommands.cpp
    wfg/engine/audio/AudioCommands.h
    wfg/engine/audio/AudioCommands.cpp
    wfg/engine/audio/AudioHost.h
    wfg/engine/audio/AudioHost.cpp
    wfg/engine/audio/AuxBus.h
    wfg/engine/audio/AuxBus.cpp
    wfg/engine/audio/AuxPlugins.h
    wfg/engine/audio/AuxPlugins.cpp
    wfg/engine/audio/CueMatrix.h
    wfg/engine/audio/CueMatrix.cpp
    wfg/engine/audio/EqSettings.h
    wfg/engine/audio/EqColours.h
    wfg/engine/audio/EqMath.h
    wfg/engine/audio/CueEq.h
    wfg/engine/audio/CueEq.cpp
    wfg/engine/audio/DynSettings.h
    wfg/engine/audio/CueDyn.h
    wfg/engine/audio/CueDyn.cpp
    wfg/engine/audio/DynPlugin.h
    wfg/engine/audio/DynPlugin.cpp
    wfg/engine/audio/EqPlugin.h
    wfg/engine/audio/EqPlugin.cpp
    wfg/engine/audio/MixdownSettings.h
    wfg/engine/audio/CueMixdown.h
    wfg/engine/audio/CueMixdown.cpp
    wfg/engine/audio/MixdownPlugin.h
    wfg/engine/audio/MixdownPlugin.cpp
    wfg/engine/audio/LiveInputPlugin.h
    wfg/engine/audio/LiveInputPlugin.cpp
    wfg/engine/audio/Looper.h
    wfg/engine/audio/Looper.cpp
    wfg/engine/audio/LooperPlugin.h
    wfg/engine/audio/LooperPlugin.cpp
    wfg/engine/audio/TakeReaderPlugin.h
    wfg/engine/audio/TakeReaderPlugin.cpp
    wfg/engine/audio/TakeVoice.h
    wfg/engine/audio/TakePictures.h
    wfg/engine/audio/TakePictures.cpp
    wfg/engine/audio/TakeWriter.h
    wfg/engine/audio/TakeWriter.cpp
    wfg/engine/audio/ProxyPlugin.h
    wfg/engine/audio/ProxyPlugin.cpp
    wfg/engine/audio/KeySource.h
    wfg/engine/audio/KeyReader.h
    wfg/engine/audio/LoopVoice.h
    wfg/engine/audio/RateVoice.h
    wfg/engine/audio/DeviceLayer.h
    wfg/engine/audio/DeviceLayer.cpp
    wfg/engine/audio/EditRenderTable.h
    wfg/engine/audio/EditRenderer.cpp
    wfg/engine/audio/EditRenderer.h
    wfg/engine/audio/MediaInfo.h
    wfg/engine/audio/MediaInfo.cpp
    wfg/engine/audio/MediaLocator.h
    wfg/engine/audio/MediaLocator.cpp
    wfg/engine/audio/CompressedSound.h
    wfg/engine/audio/CompressedSound.cpp
    wfg/engine/audio/MpegLength.h
    wfg/engine/audio/MpegLength.cpp
    wfg/engine/audio/Timbre.h
    wfg/engine/audio/Timbre.cpp
    wfg/engine/audio/Peaks.h
    wfg/engine/audio/Peaks.cpp
    wfg/engine/audio/MediaAnalyser.h
    wfg/engine/audio/MediaAnalyser.cpp
    wfg/engine/audio/CueOutputPlugin.h
    wfg/engine/audio/CueOutputPlugin.cpp
    wfg/engine/audio/HostPlayer.h
    wfg/engine/audio/HostPlayer.cpp
    wfg/engine/audio/HostedAudioDriver.h
    wfg/engine/audio/HostedAudioDriver.cpp
    wfg/engine/audio/InputCapture.h
    wfg/engine/audio/InputCapture.cpp
    wfg/engine/rt/RtCheck.h
    wfg/engine/rt/RtCheck.cpp
    wfg/engine/rt/RtCounters.h
    wfg/engine/rt/RtAllocatorHook.cpp
    wfg/engine/clock/AudioClockSource.h
    wfg/engine/clock/BlockStamp.h
    wfg/engine/clock/ClockEstimate.h
    wfg/engine/clock/DummyAudioClock.cpp
    wfg/engine/clock/DummyAudioClock.h
    wfg/engine/clock/FineWait.cpp
    wfg/engine/clock/FineWait.h
    wfg/engine/clock/RateClock.h
    wfg/engine/clock/SampleClock.h
    wfg/engine/clock/SampleTime.cpp
    wfg/engine/clock/SampleTime.h
    wfg/engine/clock/TickClock.cpp
    wfg/engine/clock/TickClock.h
    wfg/engine/clock/TickThread.cpp
    wfg/engine/clock/TickThread.h
    wfg/engine/timecode/Timecode.h
    wfg/engine/timecode/Timecode.cpp
    wfg/engine/timecode/FrameClock.h
    wfg/engine/timecode/LtcEncoder.h
    wfg/engine/timecode/LtcEncoder.cpp
    wfg/engine/timecode/LtcDecoder.h
    wfg/engine/timecode/LtcGenerator.h
    wfg/engine/timecode/MtcSchedule.h
    wfg/engine/timecode/MtcSchedule.cpp
    wfg/engine/timecode/MtcReader.h
    wfg/engine/timecode/MtcReader.cpp
    wfg/engine/timecode/CodeMap.h
    wfg/engine/timecode/CodeWatch.h
    wfg/engine/timecode/CodeWatch.cpp
    wfg/engine/timecode/ClockWatch.h
    wfg/engine/timecode/ClockWatch.cpp
    wfg/engine/timecode/CountLine.h
    wfg/engine/timecode/CountLine.cpp
    wfg/engine/timecode/LineFit.h
    wfg/engine/timecode/Chase.h
    wfg/engine/TemplateChanges.h
    wfg/engine/document/Template.cpp
    wfg/engine/document/Template.h
    wfg/engine/document/Bundle.cpp
    wfg/engine/document/Bundle.h
    wfg/engine/document/CanonicalXml.cpp
    wfg/engine/document/CanonicalXml.h
    wfg/engine/document/ShowFingerprint.cpp
    wfg/engine/document/ShowFingerprint.h
    wfg/engine/document/CueParts.cpp
    wfg/engine/document/CueParts.h
    wfg/engine/document/DocumentCommands.cpp
    wfg/engine/document/DocumentCommands.h
    wfg/engine/document/DocumentSession.h
    wfg/engine/document/DocumentWriter.cpp
    wfg/engine/document/DocumentWriter.h
    wfg/engine/document/EphemeralState.cpp
    wfg/engine/document/EphemeralState.h
    wfg/engine/document/FadePoints.cpp
    wfg/engine/document/FadePoints.h
    wfg/engine/document/LevelLane.cpp
    wfg/engine/document/LevelLane.h
    wfg/engine/document/MediaEdit.cpp
    wfg/engine/document/MediaEdit.h
    wfg/engine/document/SectionCommands.cpp
    wfg/engine/document/SectionCommands.h
    wfg/engine/document/Ids.cpp
    wfg/engine/document/Ids.h
    wfg/engine/document/ObjectUndo.cpp
    wfg/engine/document/ObjectUndo.h
    wfg/engine/document/OutputLayout.cpp
    wfg/engine/document/OutputLayout.h
    wfg/engine/document/RelaxNg.cpp
    wfg/engine/document/RelaxNg.h
    wfg/engine/document/Schema.cpp
    wfg/engine/document/Schema.h
    wfg/engine/document/SchemaTable.generated.h
    wfg/engine/document/SchemaTypes.h
    wfg/engine/document/Sequence.cpp
    wfg/engine/document/Sequence.h
    wfg/engine/document/ShowDocument.cpp
    wfg/engine/document/ShowDocument.h
    wfg/engine/command/Command.h
    wfg/engine/command/CommandRegistry.cpp
    wfg/engine/command/CommandRegistry.h
    wfg/engine/command/AgentRules.cpp
    wfg/engine/command/AgentRules.h
    wfg/engine/command/Answer.h
    wfg/engine/command/CommandClass.cpp
    wfg/engine/command/CommandClass.h
    wfg/engine/command/Event.h
    wfg/engine/command/EventQueue.cpp
    wfg/engine/command/EventQueue.h
    wfg/engine/command/Recovery.h
    wfg/engine/command/RescanCommands.h
    wfg/engine/command/RescanCommands.cpp
    wfg/engine/json/JsonValue.cpp
    wfg/engine/json/JsonValue.h
    wfg/engine/json/JsonWrite.cpp
    wfg/engine/json/JsonWrite.h
    wfg/engine/import/AlsImport.cpp
    wfg/engine/import/AlsImport.h
    wfg/engine/import/AlsReader.cpp
    wfg/engine/import/AlsReader.h
    wfg/engine/import/AlsWalk.cpp
    wfg/engine/import/AlsWalk.h
    wfg/engine/import/Bplist.cpp
    wfg/engine/import/Bplist.h
    wfg/engine/import/ImportCommon.cpp
    wfg/engine/import/FileSearch.cpp
    wfg/engine/import/FileSearch.h
    wfg/engine/import/ImportCommon.h
    wfg/engine/import/OutputNames.cpp
    wfg/engine/import/OutputNames.h
    wfg/engine/import/QlabImport.cpp
    wfg/engine/import/QlabImport.h
    wfg/engine/import/QlabReader.cpp
    wfg/engine/import/QlabReader.h
    wfg/engine/import/QlabWalk.cpp
    wfg/engine/import/QlabWalk.h
    wfg/engine/log/EventLog.cpp
    wfg/engine/log/EventLog.h
    wfg/engine/log/Replay.cpp
    wfg/engine/log/Replay.h
    wfg/engine/osc/OscAddress.cpp
    wfg/engine/osc/OscAddress.h
    wfg/engine/osc/OscCodec.cpp
    wfg/engine/osc/OscCodec.h
    wfg/engine/osc/OscValue.cpp
    wfg/engine/osc/OscValue.h
    wfg/engine/osc/SenderGate.h
    wfg/engine/osc/SocketBuffers.cpp
    wfg/engine/osc/SocketBuffers.h
    wfg/engine/osc/UdpEndpoint.cpp
    wfg/engine/monitor/TrafficTap.h
    wfg/engine/monitor/TrafficTap.cpp
    wfg/engine/osc/UdpEndpoint.h
    wfg/engine/oscquery/EngineNamespace.cpp
    wfg/engine/oscquery/EngineNamespace.h
    wfg/engine/oscquery/AnswerPacer.h
    wfg/engine/oscquery/Discovery.cpp
    wfg/engine/oscquery/Discovery.h
    wfg/engine/oscquery/Mdns.cpp
    wfg/engine/oscquery/Mdns.h
    wfg/engine/oscquery/MulticastJoin.cpp
    wfg/engine/oscquery/MulticastJoin.h
    wfg/engine/oscquery/OscQueryClient.h
    wfg/engine/oscquery/OscQueryClient.cpp
    wfg/engine/oscquery/OscQueryServer.cpp
    wfg/engine/oscquery/OscQueryServer.h
    wfg/engine/oscquery/RemoteCommands.cpp
    wfg/engine/oscquery/RemoteCommands.h
    wfg/engine/oscquery/RequestGuard.cpp
    wfg/engine/oscquery/RequestGuard.h
    wfg/engine/oscquery/Subscriptions.cpp
    wfg/engine/oscquery/Subscriptions.h
    wfg/engine/oscquery/TimbreRoute.cpp
    wfg/engine/oscquery/TimbreRoute.h
    wfg/engine/tree/Mount.cpp
    wfg/engine/tree/Watch.h
    wfg/engine/tree/Watch.cpp
    wfg/engine/tree/PresetTable.cpp
    wfg/engine/tree/PresetCommands.cpp
    wfg/engine/tree/PresetScanner.h
    wfg/engine/tree/PresetScanner.cpp
    wfg/engine/tree/DiscoveryCommands.h
    wfg/engine/tree/DiscoveryCommands.cpp
    wfg/engine/tree/Wires.cpp
    wfg/engine/tree/MidiEchoes.cpp
    wfg/engine/tree/MountProbe.h
    wfg/engine/tree/MountProbe.cpp
    wfg/engine/tree/MountSender.h
    wfg/engine/tree/MountSender.cpp
    wfg/engine/tree/RawSender.h
    wfg/engine/tree/RawSender.cpp
    wfg/engine/tree/MountFetcher.h
    wfg/engine/tree/MountFetcher.cpp
    wfg/engine/tree/AuthoringCommands.h
    wfg/engine/tree/AuthoringCommands.cpp
    wfg/engine/tree/HeardBox.h
    wfg/engine/tree/MountListener.h
    wfg/engine/tree/MountListener.cpp
    wfg/engine/tree/Mount.h
    wfg/engine/tree/Node.h
    wfg/engine/tree/OscQueryJson.cpp
    wfg/engine/tree/OscQueryJson.h
    wfg/engine/tree/ParameterTree.cpp
    wfg/engine/tree/ParameterTree.h
    wfg/engine/tree/Touches.cpp
    wfg/engine/tree/Touches.h
    wfg/engine/tree/TreeCommands.cpp
    wfg/engine/tree/TreeCommands.h
    wfg/engine/tree/TreeSnapshot.cpp
    wfg/engine/tree/TreeSnapshot.h
    wfg/engine/tree/DualCue.cpp
    wfg/engine/tree/DualCue.h
    wfg/engine/video/BelowTheShow.cpp
    wfg/engine/video/BelowTheShow.h
    wfg/engine/video/Compositor.h
    wfg/engine/video/Conversion.cpp
    wfg/engine/video/Conversion.h
    wfg/engine/video/DcaOpacity.h
    wfg/engine/video/Displays.cpp
    wfg/engine/video/Displays.h
    wfg/engine/video/Ffmpeg.cpp
    wfg/engine/video/FontFile.cpp
    wfg/engine/video/FontFile.h
    wfg/engine/video/InstalledFonts.cpp
    wfg/engine/video/InstalledFonts.h
    wfg/engine/video/ShowFonts.cpp
    wfg/engine/video/ShowFonts.h
    wfg/engine/video/Ffmpeg.h
    wfg/engine/video/FfmpegInstall.cpp
    wfg/engine/video/FfmpegSound.cpp
    wfg/engine/video/FfmpegSound.h
    wfg/engine/video/FfmpegInstall.h
    wfg/engine/video/Geometry.h
    wfg/engine/video/Grade.h
    wfg/engine/video/Blanks.h
    wfg/engine/video/Blur.h
    wfg/engine/video/Hap.h
    wfg/engine/video/HapEncoder.h
    wfg/engine/video/Mapping.h
    wfg/engine/video/Key.h
    wfg/engine/video/Mask.h
    wfg/engine/video/Movie.cpp
    wfg/engine/video/Strip.h
    wfg/engine/video/TextLook.h
    wfg/engine/video/TextRaster.cpp
    wfg/engine/video/TextRaster.h
    wfg/engine/video/Strip.cpp
    wfg/engine/video/StripAnalysis.h
    wfg/engine/video/StripAnalysis.cpp
    wfg/engine/video/SendNames.h
    wfg/engine/video/Movie.h
    wfg/engine/video/MovieEditRender.cpp
    wfg/engine/video/MovieEditRender.h
    wfg/engine/video/MovieWriter.cpp
    wfg/engine/video/MovieWriter.h
    wfg/engine/video/PipedChild.cpp
    wfg/engine/video/PipedChild.h
    wfg/engine/video/RegionSink.h
    wfg/engine/video/Snappy.h
    wfg/engine/video/VideoClock.h
    wfg/engine/video/VideoCommands.cpp
    wfg/engine/video/VideoCommands.h
    wfg/engine/video/VideoHost.cpp
    wfg/engine/video/VideoHost.h
    wfg/engine/video/DeviceNames.h
    wfg/engine/video/VideoModes.cpp
    wfg/engine/video/VideoModes.h
    wfg/engine/video/VideoProbe.cpp
    wfg/engine/video/VideoProbe.h
    wfg/engine/video/VideoRamp.h
    wfg/engine/video/VideoRegion.h
    wfg/engine/video/VideoRenderChild.cpp
    wfg/engine/video/VideoRenderChild.h
    wfg/engine/video/VideoSink.h
    wfg/engine/video/render/Camera.cpp
    wfg/engine/video/render/Camera.h
    wfg/engine/video/render/Camera_fake.cpp
    wfg/engine/video/render/Card.cpp
    wfg/engine/video/render/Card.h
    wfg/engine/video/render/Card_aja.cpp
    wfg/engine/video/render/Card_decklink.cpp
    wfg/engine/video/render/Card_fake.cpp
    wfg/engine/video/render/DeckLinkApi.h
    wfg/engine/video/render/FrameUpload.h
    wfg/engine/video/render/Gpu.cpp
    wfg/engine/video/render/Gpu.h
    wfg/engine/video/render/GpuNative.h
    wfg/engine/video/render/Painter.cpp
    wfg/engine/video/render/Painter.h
    wfg/engine/video/render/Projector.h
    wfg/engine/video/render/Receiver.cpp
    wfg/engine/video/render/Receiver.h
    wfg/engine/video/render/Receiver_device.cpp
    wfg/engine/video/render/Receiver_ndi.cpp
    wfg/engine/video/render/Ndi.cpp
    wfg/engine/video/render/Ndi.h
    wfg/engine/video/render/Sender.cpp
    wfg/engine/video/render/Sender.h
    wfg/engine/video/render/Sender_ndi.cpp
    wfg/engine/video/render/SoundPlacer.cpp
    wfg/engine/video/render/SoundPlacer.h
    wfg/engine/video/render/shaders/video.glsl.h)
add_library(wfg::engine ALIAS wfg_engine)

# PUBLIC, and pointed at src/ rather than at src/wfg/ — consumers therefore
# write  #include <wfg/engine/Engine.h>  , a rooted path that cannot be
# ambiguous. Do NOT add src/wfg/ or src/wfg/engine/ as an include directory as a
# convenience: a bare #include <Engine.h> would then resolve against a search
# path that also carries two whole vendor module trees, and the first vendor
# header that ever takes the same name wins silently.
target_include_directories(wfg_engine PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")

# THE SHOW FOLDER'S ICON, compiled in (app/FolderIcon.h): the .ico on Windows,
# the .icns on the Mac, and none on Linux, whose file managers keep a folder's
# icon outside it. Bytes in the binary rather than a file beside it, because a
# development build has nothing beside it. file(CONFIGURE) writes only when the
# bytes change, so a configure does not rebuild it, and CMAKE_CONFIGURE_DEPENDS
# makes a new render of the icon a configure.
if(WIN32)
    set(_wfg_folder_icon "${PROJECT_SOURCE_DIR}/packaging/icons/Go.dot-folder.ico")
elseif(APPLE)
    set(_wfg_folder_icon "${PROJECT_SOURCE_DIR}/packaging/icons/Go.dot-folder.icns")
endif()

if(DEFINED _wfg_folder_icon)
    file(READ "${_wfg_folder_icon}" _wfg_folder_hex HEX)
    string(REGEX REPLACE "([0-9a-f][0-9a-f])" "0x\\1," _wfg_folder_bytes "${_wfg_folder_hex}")
    string(REGEX REPLACE "((0x[0-9a-f][0-9a-f],){24})" "\\1\n        " _wfg_folder_bytes "${_wfg_folder_bytes}")
    file(CONFIGURE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/FolderIconData.cpp" CONTENT
"// Generated by src/CMakeLists.txt from ${_wfg_folder_icon}. Do not edit.
#include <cstddef>

namespace wfg::app
{
    extern const unsigned char folderIconBytes[] = {
        ${_wfg_folder_bytes}
    };

    extern const std::size_t folderIconSize = sizeof (folderIconBytes);
}
" @ONLY)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${_wfg_folder_icon}")
    target_sources(wfg_engine PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/FolderIconData.cpp")
    unset(_wfg_folder_hex)
    unset(_wfg_folder_bytes)
    unset(_wfg_folder_icon)
endif()

# The Mac's halves of app/FolderIcon.h, app/MachinePower.h, app/PressTime.h, app/Raise.h,
# app/Spaces.h and app/WindowApplication.h, which need AppKit or Foundation; the .cpp halves
# compile to nothing there. And of plugin/WorkgroupShare.h, Objective-C++
# because JUCE's workgroup is.
if(APPLE)
    target_sources(wfg_engine PRIVATE
        wfg/engine/app/FolderIcon_mac.mm
        wfg/engine/app/MachinePower_mac.mm
        wfg/engine/app/PressTime_mac.mm
        wfg/engine/app/Raise_mac.mm
        wfg/engine/app/Spaces_mac.mm
        wfg/engine/app/WindowApplication_mac.mm
        wfg/engine/plugin/WorkgroupShare_mac.mm
        wfg/engine/video/Displays_mac.mm)
    # What the system calls each display (namespace draft §202).
    target_link_libraries(wfg_engine PRIVATE "-framework ColorSync")
endif()

# The files behind the installed fonts, each system's own way of saying
# (namespace draft §62): DirectWrite, which JUCE links already; CoreText's C
# interface; fontconfig, which JUCE reads its fonts through.
if(WIN32)
    target_sources(wfg_engine PRIVATE wfg/engine/video/InstalledFonts_windows.cpp)
elseif(APPLE)
    target_sources(wfg_engine PRIVATE wfg/engine/video/InstalledFonts_mac.cpp)
    target_link_libraries(wfg_engine PRIVATE "-framework CoreText" "-framework CoreFoundation")
else()
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(WFG_FONTCONFIG REQUIRED IMPORTED_TARGET fontconfig)
    target_sources(wfg_engine PRIVATE wfg/engine/video/InstalledFonts_linux.cpp)
    target_link_libraries(wfg_engine PRIVATE PkgConfig::WFG_FONTCONFIG)
endif()

# The video renderer's device, each system's own (namespace draft §44.4).
if(WIN32)
    target_sources(wfg_engine PRIVATE wfg/engine/video/render/Gpu_d3d11.cpp wfg/engine/video/render/Projector_d3d11.cpp
                                      wfg/engine/video/render/Sender_spout.cpp wfg/engine/video/render/Receiver_spout.cpp
                                      wfg/engine/video/render/Camera_mf.cpp)
elseif(APPLE)
    target_sources(wfg_engine PRIVATE wfg/engine/video/render/Gpu_metal.mm wfg/engine/video/render/Projector_metal.mm
                                      wfg/engine/video/render/Sender_syphon.mm wfg/engine/video/render/Receiver_syphon.mm
                                      wfg/engine/video/render/Camera_avf.mm)
    # A camera through AVFoundation (namespace draft §72, APS).
    target_link_libraries(wfg_engine PRIVATE "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo")
else()
    # Xlib for the projectors' child windows (Projector_gl.cpp): JUCE loads
    # libX11 itself at run time, so nothing else links it.
    find_package(X11 REQUIRED)
    target_sources(wfg_engine PRIVATE wfg/engine/video/render/Gpu_gl.cpp wfg/engine/video/render/Projector_gl.cpp
                                      wfg/engine/video/render/Camera_v4l2.cpp)
    target_link_libraries(wfg_engine PRIVATE X11::X11)
endif()

# wfg::thirdparty is PUBLIC on purpose. The engine's own public headers name no
# JUCE type — Engine.h and Console.h are vendor-free, and that is a rule, not an
# accident (see the comment at the top of Engine.h) — but wfg_tests links
# wfg::engine now and the Phase 5 UI and the Phase 9 plugin host will too, and
# every one of them must compile against the SAME JUCE macro environment. A
# PRIVATE link here would leave those consumers to assemble their own — and a
# JUCE/Tracktion header seen under two different sets of JUCE_* defines is an
# ODR violation that links cleanly and misbehaves at run time.
#
# wfg::warnings is PRIVATE, always. It carries -Werror under the `strict`
# preset; propagating that would let a JUCE or Tracktion bump redden a
# downstream target whose author never opted in to our warning policy.
target_link_libraries(wfg_engine
    PUBLIC  wfg::thirdparty
    PRIVATE wfg::warnings)

# Windows' half of app/MachinePower.h (namespace draft §108): the active power
# plan and the processors' limits are powrprof's.
if(WIN32)
    target_link_libraries(wfg_engine PRIVATE powrprof setupapi cfgmgr32)
endif()

# Linux's half of app/MachinePower.h and app/RealtimeRights.h (namespace draft
# §108, the Linux half): RealtimeKit, power-profiles-daemon and logind are asked
# over the system bus, through libdbus-1 (app/SystemBus_linux.h).
if(UNIX AND NOT APPLE)
    find_package(PkgConfig REQUIRED)
    pkg_check_modules(WFG_DBUS REQUIRED IMPORTED_TARGET dbus-1)
    target_link_libraries(wfg_engine PRIVATE PkgConfig::WFG_DBUS)
endif()

# AJA's library (namespace draft §72, AQC; cmake/WfgThirdParty.cmake), for
# render/Card_aja.cpp: PRIVATE, so its headers and definitions reach the
# engine's own files and nothing that links the engine.
target_link_libraries(wfg_engine PRIVATE ajantv2)

# -----------------------------------------------------------------------------
# The compiled client, in two halves (namespace draft §14.16).
#
# wfg_client_model names no JUCE type at all: what a label shows, the theme's
# tokens and the Event each gesture submits, all std-only so that wfg_tests can
# assert them with no window. wfg_client_ui is the JUCE half - the window, the
# look, the components - built by every CI job so the strict preset reads it,
# executed by none of them, because the only test of a window is a person.
#
# Neither is linked by wfg_engine. The engine is handed the window as a factory
# from main() (Console.h), so the dependency arrow points one way: ui -> model
# -> engine. The boundary gate (scripts/check-client-boundary.py, ctest
# client.boundary) reads the client's source and holds the split.
# -----------------------------------------------------------------------------
add_library(wfg_client_model STATIC
    wfg/client/model/Gestures.h
    wfg/client/model/Gestures.cpp
    wfg/client/model/Media.h
    wfg/client/model/Media.cpp
    wfg/client/model/NewCue.h
    wfg/client/model/NewCue.cpp
    wfg/client/model/NewCueMenus.h
    wfg/client/model/NewCueMenus.cpp
    wfg/client/model/RowMenu.h
    wfg/client/model/RowMenu.cpp
    wfg/client/model/Foot.h
    wfg/client/model/Foot.cpp
    wfg/client/model/Agent.h
    wfg/client/model/Agent.cpp
    wfg/client/model/AgentKnowledge.h
    wfg/client/model/AgentKnowledge.cpp
    wfg/client/model/Pair.h
    wfg/client/model/Pair.cpp
    wfg/client/model/OutputList.h
    wfg/client/model/OutputList.cpp
    wfg/client/model/InputList.h
    wfg/client/model/InputList.cpp
    wfg/client/model/Ranges.h
    wfg/client/model/Ranges.cpp
    wfg/client/model/Markers.h
    wfg/client/model/Markers.cpp
    wfg/client/model/Curve.h
    wfg/client/model/Curve.cpp
    wfg/client/model/DirectOuts.h
    wfg/client/model/MidiPorts.cpp
    wfg/client/model/SerialPorts.cpp
    wfg/client/model/MidiPorts.h
    wfg/client/model/Surfaces.cpp
    wfg/client/model/Surfaces.h
    wfg/client/model/Devices.cpp
    wfg/client/model/Radios.h
    wfg/client/model/Radios.cpp
    wfg/client/model/Devices.h
    wfg/client/model/DeviceTree.cpp
    wfg/client/model/DeviceTree.h
    wfg/client/model/DirectOuts.cpp
    wfg/client/model/Fader.h
    wfg/client/model/Fader.cpp
    wfg/client/model/Lane.h
    wfg/client/model/Lane.cpp
    wfg/client/model/Sections.h
    wfg/client/model/Sections.cpp
    wfg/client/model/ColumnWidths.h
    wfg/client/model/ColumnWidths.cpp
    wfg/client/model/Shows.h
    wfg/client/model/Shows.cpp
    wfg/client/model/OscGrid.h
    wfg/client/model/OscGrid.cpp
    wfg/client/model/OscMessages.h
    wfg/client/model/OscMessages.cpp
    wfg/client/model/Patch.h
    wfg/client/model/Patch.cpp
    wfg/client/model/Code.h
    wfg/client/model/Code.cpp
    wfg/client/model/OscCurves.h
    wfg/client/model/OscCurves.cpp
    wfg/client/model/Sends.h
    wfg/client/model/Sends.cpp
    wfg/client/model/FadeMix.h
    wfg/client/model/FadeMix.cpp
    wfg/client/model/Eq.h
    wfg/client/model/Eq.cpp
    wfg/client/model/Dyn.h
    wfg/client/model/Dyn.cpp
    wfg/client/model/Fx.h
    wfg/client/model/Fx.cpp
    wfg/client/model/Rack.h
    wfg/client/model/Rack.cpp
    wfg/client/model/Take.h
    wfg/client/model/Take.cpp
    wfg/client/model/FxEditor.h
    wfg/client/model/FxEditor.cpp
    wfg/client/model/Traffic.h
    wfg/client/model/TemplateReview.cpp
    wfg/client/model/TemplateReview.h
    wfg/client/model/Traffic.cpp
    wfg/client/model/Timeline.h
    wfg/client/model/Timeline.cpp
    wfg/client/model/View.h
    wfg/client/model/Panic.h
    wfg/client/model/Reorder.h
    wfg/client/model/Reorder.cpp
    wfg/client/model/Selection.h
    wfg/client/model/Selection.cpp
    wfg/client/model/Dual.h
    wfg/client/model/Dual.cpp
    wfg/client/model/Channels.h
    wfg/client/model/Channels.cpp
    wfg/client/model/Picture.h
    wfg/client/model/Picture.cpp
    wfg/client/model/Icons.h
    wfg/client/model/Icons.cpp
    wfg/client/model/SettingsPages.h
    wfg/client/model/Problems.h
    wfg/client/model/Problems.cpp
    wfg/client/model/Readiness.h
    wfg/client/model/Readiness.cpp
    wfg/client/model/Flags.h
    wfg/client/model/Flags.cpp
    wfg/client/model/Inspector.h
    wfg/client/model/Inspector.cpp
    wfg/client/model/Bindings.h
    wfg/client/model/Bindings.cpp
    wfg/client/model/KeyTriggers.h
    wfg/client/model/KeyTriggers.cpp
    wfg/client/model/ListTabs.h
    wfg/client/model/ListTabs.cpp
    wfg/client/model/LoadToTime.h
    wfg/client/model/LoadToTime.cpp
    wfg/client/model/UndoHistory.h
    wfg/client/model/UndoHistory.cpp
    wfg/client/model/Updates.h
    wfg/client/model/Updates.cpp
    wfg/client/model/RunModel.h
    wfg/client/model/RunModel.cpp
    wfg/client/model/Scrub.h
    wfg/client/model/Scrub.cpp
    wfg/client/model/TimeText.h
    wfg/client/model/TimeText.cpp
    wfg/client/model/Pointers.h
    wfg/client/model/Pointers.cpp
    wfg/client/model/FingerDrag.h
    wfg/client/model/FingerDrag.cpp
    wfg/client/model/DeckPresses.h
    wfg/client/model/DeckPresses.cpp
    wfg/client/model/Cart.h
    wfg/client/model/Cart.cpp
    wfg/client/model/ShowModel.h
    wfg/client/model/ShowModel.cpp
    wfg/client/model/Text.h
    wfg/client/model/Text.cpp
    wfg/client/model/Theme.h
    wfg/client/model/Theme.cpp
    wfg/client/model/Timecode.h
    wfg/client/model/Timecode.cpp
    wfg/client/model/Transport.h
    wfg/client/model/Transport.cpp
    wfg/client/model/Video.h
    wfg/client/model/Video.cpp
    wfg/client/model/Waveform.h
    wfg/client/model/Waveform.cpp)
add_library(wfg::client_model ALIAS wfg_client_model)

# The tester's guides, built in for an agent to teach from (namespace draft
# §159.6): godot://guide/try-it-out, in English and in French.
include(WfgEmbedText)
wfg_embed_text(wfg_client_model tryItOutEnglish "${PROJECT_SOURCE_DIR}/docs/Go.dot_TryItOut_English.md")
wfg_embed_text(wfg_client_model tryItOutFrench "${PROJECT_SOURCE_DIR}/docs/Go.dot_TryItOut_Français.md")

target_link_libraries(wfg_client_model
    PUBLIC  wfg::engine
    PRIVATE wfg::warnings)

add_library(wfg_client_ui STATIC
    wfg/client/ui/ShowSettingsWindow.h
    wfg/client/ui/ShowSettingsWindow.cpp
    wfg/client/ui/KeyOnce.h
    wfg/client/ui/PointerKeys.h
    wfg/client/ui/CartPadsComponent.h
    wfg/client/ui/CartPadsComponent.cpp
    wfg/client/ui/TouchPanels.h
    wfg/client/ui/TouchPanels.cpp
    wfg/client/ui/SurfacePanelComponent.h
    wfg/client/ui/SurfacePanelComponent.cpp
    wfg/client/Client.h
    wfg/client/ui/Client.cpp
    wfg/client/ui/FootPanelComponent.cpp
    wfg/client/ui/FootPanelComponent.h
    wfg/client/ui/WaveformEditorComponent.cpp
    wfg/client/ui/WaveformEditorComponent.h
    wfg/client/ui/Look.h
    wfg/client/ui/Look.cpp
    wfg/client/ui/Icons.h
    wfg/client/ui/Icons.cpp
    wfg/client/ui/CueListComponent.h
    wfg/client/ui/CueListComponent.cpp
    wfg/client/ui/MainWindow.h
    wfg/client/ui/MainWindow.cpp
    wfg/client/ui/InspectorComponent.h
    wfg/client/ui/InspectorComponent.cpp
    wfg/client/ui/NetworkMonitorWindow.h
    wfg/client/ui/NetworkMonitorWindow.cpp
    wfg/client/ui/OscGridWindow.h
    wfg/client/ui/OscGridWindow.cpp
    wfg/client/ui/AboutWindow.h
    wfg/client/ui/AboutWindow.cpp
    wfg/client/ui/UpdateCheck.h
    wfg/client/ui/UpdateCheck.cpp
    wfg/client/ui/VideoMonitorWindow.h
    wfg/client/ui/VideoMonitorWindow.cpp
    wfg/client/ui/WarpEditorPanel.h
    wfg/client/ui/WarpEditorPanel.cpp
    wfg/client/ui/FadeShapeDrawing.cpp
    wfg/client/ui/FadeShapeDrawing.h
    wfg/client/ui/ImportWindow.cpp
    wfg/client/ui/ImportWindow.h
    wfg/client/ui/MediaCopier.cpp
    wfg/client/ui/MediaCopier.h
    wfg/client/ui/TemplateReviewWindow.cpp
    wfg/client/ui/TemplateReviewWindow.h
    wfg/client/ui/StartWindow.cpp
    wfg/client/ui/StartWindow.h
    wfg/client/ui/HistoryPanelComponent.h
    wfg/client/ui/HistoryPanelComponent.cpp
    wfg/client/ui/UndoPanelComponent.h
    wfg/client/ui/UndoPanelComponent.cpp
    wfg/client/ui/NewCueBarComponent.h
    wfg/client/ui/NewCueBarComponent.cpp
    wfg/client/ui/ListTabsComponent.h
    wfg/client/ui/ListTabsComponent.cpp
    wfg/client/ui/NewCueMenu.h
    wfg/client/ui/NewCueMenu.cpp
    wfg/client/ui/LiveBarComponent.h
    wfg/client/ui/LiveBarComponent.cpp
    wfg/client/ui/RangeTableComponent.h
    wfg/client/ui/RangeTableComponent.cpp
    wfg/client/ui/OscMessagesComponent.h
    wfg/client/ui/OscMessagesComponent.cpp
    wfg/client/ui/PatchCanvasComponent.h
    wfg/client/ui/PatchCanvasComponent.cpp
    wfg/client/ui/ScriptEditorComponent.h
    wfg/client/ui/ScriptEditorComponent.cpp
    wfg/client/ui/CurveLaneComponent.h
    wfg/client/ui/CurveLaneComponent.cpp
    wfg/client/ui/RunPaneComponent.h
    wfg/client/ui/RunPaneComponent.cpp
    wfg/client/ui/CurveEditorComponent.h
    wfg/client/ui/CurveEditorComponent.cpp
    wfg/client/ui/PlaceBar.h
    wfg/client/ui/PlaceBar.cpp
    wfg/client/ui/SendMixerComponent.h
    wfg/client/ui/SendMixerComponent.cpp
    wfg/client/ui/FadeMixerComponent.h
    wfg/client/ui/FadeMixerComponent.cpp
    wfg/client/ui/PicturePanelComponent.h
    wfg/client/ui/PicturePanelComponent.cpp
    wfg/client/ui/EqPanelComponent.h
    wfg/client/ui/EqPanelComponent.cpp
    wfg/client/ui/DynPanelComponent.h
    wfg/client/ui/DynPanelComponent.cpp
    wfg/client/ui/ChannelsPanelComponent.h
    wfg/client/ui/ChannelsPanelComponent.cpp
    wfg/client/ui/RadiosPanelComponent.h
    wfg/client/ui/RadiosPanelComponent.cpp
    wfg/client/ui/FxPanelComponent.h
    wfg/client/ui/FxPanelComponent.cpp
    wfg/client/ui/TakePanelComponent.h
    wfg/client/ui/TakePanelComponent.cpp
    wfg/client/ui/PluginEditors.h
    wfg/client/ui/PluginEditors.cpp
    wfg/client/ui/TimelineComponent.h
    wfg/client/ui/TimelineComponent.cpp
    wfg/client/ui/Shell.h
    wfg/client/ui/ShowKeys.h
    wfg/client/ui/PressButton.h
    wfg/client/ui/TypedBox.h
    wfg/client/ui/Shell.cpp
    wfg/client/ui/TransportComponent.h
    wfg/client/ui/TransportComponent.cpp)
add_library(wfg::client_ui ALIAS wfg_client_ui)

target_link_libraries(wfg_client_ui
    PUBLIC  wfg::client_model
    PRIVATE wfg::warnings)

# -----------------------------------------------------------------------------
# wfg — the product binary.
#
# Plain add_executable, deliberately NOT juce_add_console_app. That helper needs
# JUCE_MODULES_ONLY=OFF, which puts the juceaide nested configure-and-build back
# into every one of our configures (measured: ~20 s instead of 4.0 s); it moves
# the output to wfg_artefacts/$<CONFIG>/, which is not where PRD §7 says the
# binary lives; and it warns on every target because COMPANY_NAME
# "Pierre-Olivier Boulant" yields a BUNDLE_ID containing spaces. The one define
# it adds that we would otherwise lack, JUCE_STANDALONE_APPLICATION, appears
# zero times across every module we link — verified with grep over modules/,
# excluding juce_audio_plugin_client, which we do not use.
#
# The CMake target name IS the binary name (wfg / wfg.exe), which is what PRD §7
# requires. Do not set OUTPUT_NAME: it would decouple the two and the ctest
# COMMAND entries in tests/CMakeLists.txt resolve through the TARGET name.
# -----------------------------------------------------------------------------
add_executable(wfg wfg/app/Main.cpp)

# THE WINDOWS ICON AND VERSION, compiled into wfg.exe (wfg/app/wfg.rc.in says
# what each is for). Configured rather than written with a relative path,
# because rc.exe looks for the .ico from the build directory, not from the .rc's.
# OBJECT_DEPENDS, so a new render of the icon rebuilds the resource.
if(WIN32)
    set(WFG_ICON_ICO "${PROJECT_SOURCE_DIR}/packaging/icons/Go.dot.ico")
    configure_file(wfg/app/wfg.rc.in "${CMAKE_CURRENT_BINARY_DIR}/wfg.rc" @ONLY)
    target_sources(wfg PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/wfg.rc")
    set_source_files_properties("${CMAKE_CURRENT_BINARY_DIR}/wfg.rc"
                                PROPERTIES OBJECT_DEPENDS "${WFG_ICON_ICO}")
    unset(WFG_ICON_ICO)
endif()

# wfg::engine carries wfg::thirdparty PUBLIC; wfg::client_ui is the window
# main() hands the console. wfg::warnings is named again because it is PRIVATE
# on every library and so does not propagate; that is deliberate, not an
# oversight.
target_link_libraries(wfg PRIVATE wfg::engine wfg::client_ui wfg::warnings)

# GO.DOT'S READY-MADE PD PATCHES (namespace draft §51, ACU) beside the binary in
# the build tree as the installer puts them beside it (cmake/WfgInstall.cmake):
# serve looks for them in a `pd` folder next to itself, so a process cue run
# from a build finds [go.avg] and the rest as a tester's copy does.
add_custom_command(TARGET wfg POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/pd" "$<TARGET_FILE_DIR:wfg>/pd"
    VERBATIM)

# AND THE READY-MADE SCRIPTS (namespace draft §66, AMW): the help card and the
# examples for a script cue's JavaScript and its Lua, found beside the binary as
# `pd` is.
add_custom_command(TARGET wfg POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/js" "$<TARGET_FILE_DIR:wfg>/js"
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/lua" "$<TARGET_FILE_DIR:wfg>/lua"
    VERBATIM)

# AND THE DEVICE PRESETS (namespace draft §57, AFN), the same way: serve reads
# `presets/devices` beside itself, and `wfg presets` lists what it found.
add_custom_command(TARGET wfg POST_BUILD
    COMMAND "${CMAKE_COMMAND}" -E copy_directory "${PROJECT_SOURCE_DIR}/presets" "$<TARGET_FILE_DIR:wfg>/presets"
    VERBATIM)

# NOTE: there is no add_test() in this file. Every add_test() in the project
# lives in tests/CMakeLists.txt, including the ones that run THIS binary, so
# that the full list of what CI actually executes can be read in one place.

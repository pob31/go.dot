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

#include <wfg/engine/command/CommandClass.h>

#include <algorithm>
#include <iterator>
#include <utility>

namespace wfg
{
    namespace
    {
        using C = CommandClass;

        /*  EVERY COMMAND, BY NAME (namespace draft §159, BNX). Kept in the
            order `wfg commands` lists them by subject, not sorted, so a
            reviewer reads a subject's commands together; looked up by a
            walk, which a tool call can afford. `wfg commands` refuses to
            finish while a registered command is missing here. */
        constexpr std::pair<std::string_view, CommandClass> table[] {
            //  Nothing changed.
            { "noop", C::read },
            { "document.copy", C::read },
            { "cue.copyPart", C::read },

            //  The show: what someone decided.
            { "list.create", C::edit },
            { "cue.create", C::edit },
            { "cue.createFrom", C::edit },
            { "group.wrap", C::edit },
            { "cue.pool", C::edit },
            { "cue.unpool", C::edit },
            { "group.role", C::edit },
            { "list.persistent", C::edit },
            { "object.delete", C::edit },
            { "object.move", C::edit },
            { "object.moveMany", C::edit },
            { "node.set", C::edit },
            { "node.setMany", C::edit },
            { "document.paste", C::edit },
            { "cue.pastePart", C::edit },
            { "cueTemplate.create", C::edit },
            { "cueTemplate.save", C::edit },
            { "cueTemplate.apply", C::edit },
            { "route.create", C::edit },
            { "route.default", C::edit },
            { "send.create", C::edit },
            { "feed.create", C::edit },
            { "insert.create", C::edit },
            { "fx.create", C::edit },
            { "fx.remove", C::edit },
            { "fx.move", C::edit },
            { "fx.capture", C::edit },
            { "plugin.create", C::edit },
            { "channel.plugin", C::edit },
            { "cue.plugin", C::edit },
            { "dyn.reset", C::edit },
            { "eq.reset", C::edit },
            { "media.mixdown", C::edit },
            { "media.aim", C::edit },
            { "media.freeze", C::edit },
            { "media.unfreeze", C::edit },
            { "range.create", C::edit },
            { "range.split", C::edit },
            { "range.span", C::edit },
            { "range.slices", C::edit },
            { "marker.create", C::edit },
            { "section.split", C::edit },
            { "section.join", C::edit },
            { "section.trim", C::edit },
            { "section.move", C::edit },
            { "section.remove", C::edit },
            { "section.clear", C::edit },
            { "section.edge", C::edit },
            { "section.place", C::edit },
            { "section.slide", C::edit },
            { "section.fade", C::edit },
            { "section.curve", C::edit },
            { "section.splitSpan", C::edit },
            { "section.deleteSpan", C::edit },
            { "bus.create", C::edit },
            { "bus.delete", C::edit },
            { "bus.move", C::edit },
            { "bus.width", C::edit },
            { "input.create", C::edit },
            { "input.delete", C::edit },
            { "input.move", C::edit },
            { "input.width", C::edit },
            { "channel.create", C::edit },
            { "aux.create", C::edit },
            { "dca.create", C::edit },
            { "trigger.create", C::edit },
            { "binding.create", C::edit },
            { "port.create", C::edit },
            { "serial.create", C::edit },
            { "surface.create", C::edit },
            { "surface.extend", C::edit },
            { "strip.create", C::edit },
            { "slot.create", C::edit },
            { "mount.create", C::edit },
            { "mount.createFromPreset", C::edit },
            { "mount.refreshPreset", C::edit },
            { "canvas.create", C::edit },
            { "videoOutput.create", C::edit },
            { "videoInput.create", C::edit },
            { "videoInsert.create", C::edit },
            { "zone.create", C::edit },
            { "message.create", C::edit },
            { "message.promote", C::edit },
            { "curve.create", C::edit },
            { "agent.undo", C::edit },

            //  What runs, and the standby: behind the operator's switch.
            { "go", C::run },
            { "go.from", C::run },
            { "go.doh", C::run },
            { "go.flag", C::run },
            { "standby.set", C::run },
            { "standby.setNumber", C::run },
            { "standby.clear", C::run },
            { "standby.next", C::run },
            { "standby.previous", C::run },
            { "list.focus", C::run },
            { "list.aim", C::run },
            { "list.loadToTime", C::run },
            { "cue.fire", C::run },
            { "cue.fireNumber", C::run },
            { "cue.press", C::run },
            { "cue.release", C::run },
            { "strip.press", C::run },
            { "strip.release", C::run },
            { "run.stop", C::run },
            { "run.kill", C::run },
            { "run.stopAll", C::run },
            { "run.killAll", C::run },
            { "run.pauseAll", C::run },
            { "run.playAll", C::run },
            { "run.solo", C::run },
            { "run.prune", C::run },
            { "run.unprune", C::run },
            { "run.advance", C::run },
            { "run.seek", C::run },
            { "persistent.assert", C::run },
            { "watch.stop", C::run },
            { "record.start", C::run },
            { "record.stop", C::run },
            { "process.send", C::run },
            { "take.record", C::run },
            { "take.loop", C::run },
            { "take.overdub", C::run },
            { "take.undo", C::run },
            { "take.clear", C::run },
            { "take.keep", C::run },
            { "take.pad", C::run },
            { "lane.arm", C::run },
            { "lane.free", C::run },
            { "lane.rec", C::run },
            { "lane.record", C::run },
            { "lane.join", C::run },
            { "lane.show", C::run },
            { "lane.page", C::run },
            { "lane.write", C::run },
            { "lane.stop", C::run },
            { "curve.arm", C::run },
            { "curve.free", C::run },
            { "curve.rec", C::run },
            { "curve.record", C::run },
            { "curve.stop", C::run },
            { "curve.ride", C::run },

            //  A person's own hand on their session.
            { "undo", C::operator_ },
            { "redo", C::operator_ },
            { "document.save", C::operator_ },
            { "document.revert", C::operator_ },
            { "document.recover", C::operator_ },
            { "document.discardRecovery", C::operator_ },
            { "live.keep", C::operator_ },
            { "live.drop", C::operator_ },
            { "node.touch", C::operator_ },
            { "node.release", C::operator_ },
            { "binding.learn", C::operator_ },
            { "surface.learnKey", C::operator_ },
            { "surface.aim", C::operator_ },
            { "surface.dial", C::operator_ },
            { "surface.page", C::operator_ },

            //  This computer: its interface, plugins, files, programs, screens, network, pairing.
            { "audio.configure", C::machine },
            { "audio.setup", C::machine },
            { "audio.apply", C::machine },
            { "audio.defaults", C::machine },
            { "audio.reconnect", C::machine },
            { "audio.testSignal", C::machine },
            { "audio.testStop", C::machine },
            { "plugin.load", C::machine },
            { "plugin.restart", C::machine },
            { "plugin.scan", C::machine },
            { "plugin.scanRetry", C::machine },
            { "midi.rescan", C::machine },
            { "midi.restartService", C::machine },
            { "serial.rescan", C::machine },
            { "preset.rescan", C::machine },
            { "preset.save", C::machine },
            { "network.browse", C::machine },
            { "mount.describeAt", C::machine },
            { "mount.load", C::machine },
            { "document.saveAs", C::machine },
            { "media.convert", C::machine },
            { "media.convert.cancel", C::machine },
            { "media.cleanCache", C::machine },
            { "media.lookAgain", C::machine },
            { "fonts.add", C::machine },
            { "fonts.carry", C::machine },
            { "fonts.remove", C::machine },
            { "ffmpeg.install", C::machine },
            { "pd.install", C::machine },
            { "process.edit", C::machine },
            { "process.help", C::machine },
            { "script.edit", C::machine },       // opens a file in this machine's editor, as process.edit
            { "streamdeck.closeApp", C::machine },
            { "spacemouse.closeDriver", C::machine },
            { "remote.find", C::machine },
            { "videoOutput.identify", C::machine },
            { "videoOutput.grid", C::machine },
            { "video.hideProjectors", C::machine },
            { "pair.setRole", C::machine },
            { "pair.setPeers", C::machine },
            { "pair.setTimeout", C::machine },
            { "pair.takeOver", C::machine },
            { "pair.handOver", C::machine },
            { "pair.keep", C::machine },
            { "pair.realign", C::machine },
            { "pair.adoptShow", C::machine },
            { "agent.allow", C::machine },
            { "agent.allowRun", C::machine },

            //  What the engine, a device or a connection sends itself.
            { "node.releaseAll", C::engine },
            { "audio.arm", C::engine },
            { "audio.armed", C::engine },
            { "audio.editBuilt", C::engine },
            { "audio.defaultsReady", C::engine },
            { "audio.settingsReady", C::engine },
            { "audio.clockMoved", C::engine },
            { "audio.connection", C::engine },
            { "run.prepare", C::engine },
            { "run.spawn", C::engine },
            { "run.launch", C::engine },
            { "run.fire", C::engine },
            { "run.arm", C::engine },
            { "run.started", C::engine },
            { "run.ended", C::engine },
            { "run.round", C::engine },
            { "run.range", C::engine },
            { "run.done", C::engine },
            { "run.failed", C::engine },
            { "run.late", C::engine },
            { "run.revoke", C::engine },
            { "run.assert", C::engine },
            { "standby.jump", C::engine },
            { "trigger.fire", C::engine },
            { "trigger.release", C::engine },
            { "trigger.heard", C::engine },
            { "go.dohRelaunch", C::engine },
            { "go.dohPlayhead", C::engine },
            { "list.dohReport", C::engine },
            { "take.kept", C::engine },
            { "take.closed", C::engine },
            { "code.heard", C::engine },
            { "code.seat", C::engine },
            { "serial.heard", C::engine },
            { "media.converted", C::engine },
            { "editor.notOpened", C::engine },
            { "media.frozen", C::engine },
            { "plugin.loading", C::engine },
            { "plugin.failed", C::engine },
            { "plugin.late", C::engine },
            { "plugin.scanned", C::engine },
            { "mount.declare", C::engine },
            { "mount.pair", C::engine },
            { "mount.described", C::engine },
            { "mount.discovered", C::engine },
            { "mount.heard", C::engine },
            { "mount.readback", C::engine },
            { "mount.replied", C::engine },
            { "cue.capture", C::engine },
            { "document.autosave", C::engine },
            { "pair.seat", C::engine },
            { "pair.lead", C::engine },
            { "pair.hold", C::engine },
            { "pair.saved", C::engine },
        };
    }

    std::optional<CommandClass> commandClassOf (std::string_view command) noexcept
    {
        const auto found = std::find_if (std::begin (table), std::end (table),
                                         [command] (const auto& row) { return row.first == command; });

        if (found == std::end (table))
            return std::nullopt;

        return found->second;
    }

    std::string_view commandClassWord (CommandClass c) noexcept
    {
        switch (c)
        {
            case CommandClass::read:      return "read";
            case CommandClass::edit:      return "edit";
            case CommandClass::run:       return "run";
            case CommandClass::operator_: return "operator";
            case CommandClass::machine:   return "machine";
            case CommandClass::engine:    return "engine";
        }

        return "engine";
    }
}

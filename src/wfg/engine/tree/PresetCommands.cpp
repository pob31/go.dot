// This file is part of Go.dot — https://github.com/pob31/go.dot
//
// Copyright (C) 2026 Pierre-Olivier Boulant
//
// Go.dot is free software: you can redistribute it and/or modify it under the
// terms of the GNU General Public License as published by the Free Software
// Foundation, either version 3 of the License, or (at your option) any later
// version. Go.dot is distributed in the hope that it will be useful, but
// WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
// or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
// (LICENSE, at the repository root) for more details.
//
// SPDX-License-Identifier: GPL-3.0-or-later

#include <wfg/engine/tree/PresetCommands.h>

#include <wfg/engine/command/Command.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/tree/TreeCommands.h>

#include <algorithm>
#include <cstdlib>
#include <utility>
#include <vector>

namespace wfg::tree
{
    namespace
    {
        /*  THE FILE INTO THE BUNDLE, ATOMICALLY, as MountFetcher writes a
            fetched description: a temporary beside the target, moved over it,
            so a reader never sees half a file. Nothing is written when the
            file is already there - a second device from the same preset, or a
            replay whose bundle kept it. */
        /*  WHETHER `file` IS IN THE BUNDLE'S namespaces/ (audit 2026-12-24),
            which is where every preset's file is kept and the only place one
            is written. The command makes the name itself; a replay, and
            anybody who sends the record's long form, gives it - and
            `getChildFile` takes `../` and a whole path as readily as a name,
            so the preset's text was written wherever the sender said. */
        bool isInNamespaces (const juce::File& bundleFolder, const std::string& file)
        {
            return bundleFolder.getChildFile (juce::String (file)).isAChildOf (bundleFolder.getChildFile ("namespaces"));
        }

        /*  THE DESCRIPTION IN HAND, AND ITS FILE LEFT TO ANOTHER THREAD (audit
            2026-12-24, A45; namespace draft §190, BWZ). Making a device from a
            preset looked for the preset's file in the bundle, wrote it when it
            was not there and read it back - three things asked of the disk on
            the tick, for a text the preset table already holds. Where the file
            named is the installed preset's own and there is a thread to hand
            it to, the text is what the device is loaded from and the file is
            that thread's to write, if the show does not have it. False
            everywhere else - a record's file that is not the installed
            version's, a replay, a rig with no thread - and the caller does
            what it did.

            What changes with it: a file that cannot be written no longer
            refuses the device; the device is made, and the failure is said
            where a preset's save says its own (`network/presetsProblem`). */
        bool descriptionInHand (MountTable& mounts, const juce::File& bundleFolder, const std::string& file,
                                const std::string& slug, int version, const Preset* preset,
                                const std::function<void (PresetKeep)>& keep)
        {
            if (! keep || preset == nullptr || ! preset->usable() || version != preset->version
                  || file != presetFileFor (slug, version))
                return false;

            //  Held by the table, which every load of a device naming this file reads before the disk.
            mounts.holdDescription (file, preset->text);
            keep ({ bundleFolder.getChildFile (juce::String (file)).getFullPathName().toStdString(), file, preset->text });
            return true;
        }

        bool keepInBundle (const juce::File& bundleFolder, const std::string& file, const std::string& text)
        {
            if (! isInNamespaces (bundleFolder, file))
                return false;

            const auto target = bundleFolder.getChildFile (juce::String (file));

            if (target.existsAsFile())
                return true;

            juce::TemporaryFile temporary (target);

            return bundleFolder.getChildFile ("namespaces").createDirectory()
                && temporary.getFile().replaceWithText (juce::String::fromUTF8 (text.data(), static_cast<int> (text.size())))
                && temporary.overwriteTargetFileWithTemporary();
        }

        std::string attributeOf (const doc::ShowDocument& document, const std::string& address)
        {
            return document.getAttribute (address).value_or (std::string {});
        }

        /*  `<slug>@<version>`, as `mount/preset` spells where a device came from. */
        struct FromPreset
        {
            std::string slug;
            int version = 0;
        };

        FromPreset fromPresetOf (const std::string& text)
        {
            const auto at = text.find ('@');

            if (at == std::string::npos)
                return {};

            return { text.substr (0, at), std::atoi (text.c_str() + at + 1) };
        }

        Outcome writeRows (doc::ShowDocument& document, const std::string& mountId,
                           const std::vector<std::pair<std::string, std::string>>& writes)
        {
            const auto base = "/godot/mount/" + mountId + "/";

            for (const auto& [row, text] : writes)
                if (const auto edit = document.setAttribute (base + row, text); ! edit.ok)
                    return Outcome::rejected (edit.reason);

            return Outcome::ok ({});
        }

        /*  EVERY ROW CHECKED BEFORE ANYTHING IS MADE (audit 2026-12-02): a
            port of 70000 or a transport of "foo" from the caller was refused
            after the device existed, leaving a half-made device holding its
            root that the client was told was never made. */
        bool rowsWouldBeTaken (const std::vector<std::pair<std::string, std::string>>& writes)
        {
            for (const auto& [row, text] : writes)
            {
                const auto* attribute = doc::Schema::instance().attribute ("Mount", row);
                doc::Value value;

                if (attribute == nullptr || ! doc::Schema::parseValue (*attribute, text, value).ok)
                    return false;
            }

            return true;
        }
    }

    std::string presetFileFor (const std::string& slug, int version)
    {
        return "namespaces/" + slug + "-v" + std::to_string (version) + ".json";
    }

    void registerPresetCommands (CommandRegistry& registry, doc::ShowDocument& document, MountTable& mounts,
                                 const juce::File& bundleFolder, const PresetTable* presets, PresetHooks hooks)
    {
        /*  YOUR FOLDER READ AGAIN (namespace draft §76, ARZ): asked by the
            Network tab as it is shown and as PRESET opens, and after a save.
            The reading is the scanner thread's; the table takes it on a later
            tick. */
        registry.add (machineLocal ({ "preset.rescan",
                        "Reads your device presets again (namespace draft 76): the folder of your own, beside"
                        " the shipped presets, so a file put there or changed since is offered. Taken and"
                        " ignored where nothing reads it.",
                        {},
                        false,
                        [look = std::move (hooks.rescan)] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            if (look)
                                look();

                            return Outcome::ok (args);
                        } }));

        /*  A DEVICE SAVED AS A PRESET (namespace draft §76, ARY): its
            description, kept in the bundle, written to your folder with a
            header saying what it is and where it came from. Decided here -
            the name, from the device's when none is given, and what the rows
            say - and written by the scanner's thread. The device needs a
            description: an opaque one has nothing to save. */
        registry.add (machineLocal ({ "preset.save",
                        "Saves a device's description to your device presets (namespace draft 76): a device"
                        " that declared itself, one found on the network or one made from a preset. The name is"
                        " the device's own unless one is given; the file is written beside your other presets"
                        " and the menu offers it. Edits no show.",
                        { { "mount", 's', false }, { "slug", 's', true }, { "vendor", 's', true }, { "model", 's', true } },
                        false,
                        [&document, &bundleFolder, presets, write = std::move (hooks.save)]
                        (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto mountId = args[0].getString();
                            const auto declaration = mountDeclarationFor (document, mountId);

                            if (! declaration)
                                return Outcome::rejected (reason::unknownId);

                            if (declaration->namespaceFile.empty())
                                return Outcome::rejected (reason::badValue);

                            const auto source = bundleFolder.getChildFile (juce::String (declaration->namespaceFile));

                            if (! source.isAChildOf (bundleFolder) || ! source.existsAsFile())
                                return Outcome::rejected (reason::badNamespace);

                            //  A preset names a datagram, a connection or a MIDI port, and nothing else.
                            if (declaration->transport != "udp" && declaration->transport != "tcp"
                                && declaration->transport != "midi")
                                return Outcome::rejected (reason::badValue);

                            const auto fromPreset = attributeOf (document, "/godot/mount/" + mountId + "/preset");
                            const auto given = args.size() > 1 ? args[1].getString() : std::string {};
                            const auto slug = ! given.empty() ? given
                                            : ! fromPreset.empty() ? fromPresetOf (fromPreset).slug
                                            : presetSlugFrom (declaration->name.empty() ? declaration->prefix
                                                                                        : declaration->name);

                            if (! isPresetSlug (slug))
                                return Outcome::rejected (reason::badValue);

                            PresetSave job;
                            job.source = source.getFullPathName().toStdString();
                            job.slug = slug;
                            job.vendor = args.size() > 2 ? args[2].getString() : std::string {};
                            job.model = args.size() > 3 ? args[3].getString() : std::string {};
                            job.deviceName = declaration->name.empty() ? declaration->prefix : declaration->name;
                            job.host = declaration->host;
                            job.transport = declaration->transport;
                            job.wire = declaration->wire;
                            job.framing = declaration->framing;
                            job.readback = declaration->readback;
                            job.port = declaration->port;
                            job.queryPort = declaration->queryPort;
                            job.fromPreset = fromPreset;
                            job.date = juce::Time::getCurrentTime().formatted ("%Y-%m-%d").toStdString();

                            if (const auto* known = presets != nullptr ? presets->find (slug) : nullptr)
                                job.knownVersion = std::max (known->version, known->shadows);

                            if (write)
                                write (std::move (job));

                            return Outcome::ok ({ osc::Value::string (mountId), osc::Value::string (slug),
                                                  osc::Value::string (args.size() > 2 ? args[2].getString() : std::string {}),
                                                  osc::Value::string (args.size() > 3 ? args[3].getString() : std::string {}) });
                        } }));

        registry.add ({ "mount.createFromPreset",
                        "Makes a device from an installed preset: the preset copied into the bundle, the device"
                        " made at the preset's roots with its port and transport, and loaded. The trailing"
                        " arguments are what it drew and decided, on the record for a replay.",
                        { { "slug", 's', false }, { "id", 's', true }, { "prefix", 's', true },
                          { "namespace", 's', true }, { "port", 'i', true }, { "transport", 's', true },
                          { "version", 'i', true }, { "framing", 's', true }, { "wire", 's', true },
                          { "readback", 's', true }, { "queryPort", 'i', true } },
                        true,
                        [&document, &mounts, &bundleFolder, presets, keep = hooks.keep]
                        (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto slug = args[0].getString();
                            const auto wantedId = args.size() > 1 ? args[1].getString() : std::string {};

                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            const auto* preset = presets != nullptr ? presets->find (slug) : nullptr;

                            /*  FROM THE RECORD WHEN IT HAS ONE, else from the
                                installed preset: a replay has no table and its
                                record says everything the live command decided. */
                            std::string prefixRow, file, transport, framing = "length", wire = "osc", readback;
                            int port = 0;
                            int version = 0;
                            int queryPort = 0;

                            if (args.size() >= 7)
                            {
                                prefixRow = args[2].getString();
                                file = args[3].getString();
                                port = args[4].getInt32();
                                transport = args[5].getString();
                                version = args[6].getInt32();

                                if (args.size() >= 8)
                                    framing = args[7].getString();

                                if (args.size() >= 9)
                                    wire = args[8].getString();

                                if (args.size() >= 10)
                                    readback = args[9].getString();

                                if (args.size() >= 11)
                                    queryPort = args[10].getInt32();
                            }
                            else if (preset != nullptr && preset->usable())
                            {
                                prefixRow = preset->rootRow();
                                version = preset->version;
                                file = presetFileFor (slug, version);
                                port = preset->port;
                                transport = preset->transport;
                                framing = preset->framing;
                                wire = preset->wire;
                                readback = preset->readback;
                                queryPort = preset->queryPort;
                            }
                            else
                            {
                                return Outcome::rejected (preset == nullptr ? reason::unknownPreset
                                                                            : reason::badNamespace);
                            }

                            std::vector<std::pair<std::string, std::string>> writes {
                                { "preset", slug + "@" + std::to_string (version) } };

                            if (port > 0)
                                writes.push_back ({ "port", std::to_string (port) });

                            if (transport != "udp")
                                writes.push_back ({ "transport", transport });

                            /*  AND HOW ITS STREAM IS CUT, for a device over a
                                connection (DP.6): what the preset's file says,
                                which an Eos preset says is length. */
                            if (transport == "tcp")
                                writes.push_back ({ "framing", framing });

                            //  And what the bytes are, where they are not OSC (DP.7).
                            if (wire != "osc")
                                writes.push_back ({ "wire", wire });

                            //  And how the device is heard back, where the file says (DP.10).
                            if (! readback.empty())
                                writes.push_back ({ "readback", readback });

                            //  And where it answers OSCQuery, for a preset saved from such a device (§76, ARY).
                            if (queryPort > 0)
                                writes.push_back ({ "queryPort", std::to_string (queryPort) });

                            if (! rowsWouldBeTaken (writes))
                                return Outcome::rejected (reason::typeMismatch);

                            if (! isInNamespaces (bundleFolder, file))
                                return Outcome::rejected (reason::badNamespace);

                            const auto inHand = descriptionInHand (mounts, bundleFolder, file, slug, version, preset, keep);

                            if (! inHand && ! bundleFolder.getChildFile (juce::String (file)).existsAsFile())
                            {
                                if (preset == nullptr)
                                    return Outcome::rejected (reason::unknownPreset);

                                if (! keepInBundle (bundleFolder, file, preset->text))
                                    return Outcome::rejected (reason::writeFailed);
                            }

                            const auto made = document.createMount (prefixRow, file, wantedId);

                            if (! made.ok)
                                return Outcome::rejected (made.reason);

                            if (const auto written = writeRows (document, made.id, writes); ! written.applied)
                                return written;

                            /*  LOADED ON THIS TICK, as a fetched description is
                                (mount.described): what fails to load is on the
                                device's problem cell, not a refusal of the make.
                                From the preset's text where the table holds it
                                (A45), from the bundle's file otherwise. */
                            loadMountFromBundle (document, mounts, bundleFolder, made.id);

                            return Outcome::ok ({ osc::Value::string (slug), osc::Value::string (made.id),
                                                  osc::Value::string (prefixRow), osc::Value::string (file),
                                                  osc::Value::int32 (port), osc::Value::string (transport),
                                                  osc::Value::int32 (version), osc::Value::string (framing),
                                                  osc::Value::string (wire), osc::Value::string (readback),
                                                  osc::Value::int32 (queryPort) });
                        } });

        registry.add ({ "mount.refreshPreset",
                        "Points a device made from a preset at the newer version installed: the file written"
                        " beside the old, the namespace, prefix and preset rows moved, the device reloaded."
                        " Refused when nothing newer is installed.",
                        { { "id", 's', false }, { "namespace", 's', true }, { "prefix", 's', true },
                          { "version", 'i', true } },
                        true,
                        [&document, &mounts, &bundleFolder, presets, keep = hooks.keep]
                        (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto mountId = args[0].getString();

                            if (! mountDeclarationFor (document, mountId))
                                return Outcome::rejected (reason::unknownId);

                            if (document.isLocked())
                                return Outcome::rejected (reason::locked);

                            const auto from = fromPresetOf (attributeOf (document, "/godot/mount/" + mountId + "/preset"));

                            if (from.slug.empty())
                                return Outcome::rejected (reason::badValue);

                            const auto* preset = presets != nullptr ? presets->find (from.slug) : nullptr;

                            std::string file, prefixRow;
                            int version = 0;

                            if (args.size() >= 4)
                            {
                                file = args[1].getString();
                                prefixRow = args[2].getString();
                                version = args[3].getInt32();
                            }
                            else if (preset != nullptr && preset->usable())
                            {
                                if (preset->version <= from.version)
                                    return Outcome::rejected (reason::badValue);

                                version = preset->version;
                                file = presetFileFor (from.slug, version);
                                prefixRow = preset->rootRow();
                            }
                            else
                            {
                                return Outcome::rejected (preset == nullptr ? reason::unknownPreset
                                                                            : reason::badNamespace);
                            }

                            if (! isInNamespaces (bundleFolder, file))
                                return Outcome::rejected (reason::badNamespace);

                            const auto inHand = descriptionInHand (mounts, bundleFolder, file, from.slug, version, preset, keep);

                            if (! inHand && ! bundleFolder.getChildFile (juce::String (file)).existsAsFile())
                            {
                                if (preset == nullptr)
                                    return Outcome::rejected (reason::unknownPreset);

                                if (! keepInBundle (bundleFolder, file, preset->text))
                                    return Outcome::rejected (reason::writeFailed);
                            }

                            std::vector<std::pair<std::string, std::string>> writes {
                                { "namespace", file }, { "preset", from.slug + "@" + std::to_string (version) } };

                            if (attributeOf (document, "/godot/mount/" + mountId + "/prefix") != prefixRow)
                                writes.push_back ({ "prefix", prefixRow });

                            if (! rowsWouldBeTaken (writes))
                                return Outcome::rejected (reason::typeMismatch);

                            if (const auto written = writeRows (document, mountId, writes); ! written.applied)
                                return written;

                            loadMountFromBundle (document, mounts, bundleFolder, mountId);

                            return Outcome::ok ({ osc::Value::string (mountId), osc::Value::string (file),
                                                  osc::Value::string (prefixRow), osc::Value::int32 (version) });
                        } });
    }
}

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

#include <wfg/engine/surface/SurfaceCommands.h>

#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/surface/StreamDeck.h>
#include <wfg/engine/surface/SurfacePages.h>

#include <string>

namespace wfg::surface
{
    void registerSurfaceCommands (CommandRegistry& registry, doc::ShowDocument& document,
                                  SurfaceTable& table, DeckHost* decks)
    {
        /*  ELGATO'S APP CLOSED, ASKED BY THE OPERATOR (namespace draft §95): the
            host kills it on a thread of its own and looks for the decks again.
            What the machine does, so a replay - which has no deck - does
            nothing; and the machine's alone, never sent to a backup (§58). */
        registry.add (machineLocal ({ "streamdeck.closeApp",
                        "Closes Elgato's Stream Deck app, which holds every deck while it runs, so Go.dot"
                        " can drive them.",
                        {},
                        true,
                        [decks] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            if (decks != nullptr)
                                decks->closeApp();

                            return Outcome::ok (args);
                        } }));

        /*  A STREAM DECK KEY LEARNT FOR A CUE (namespace draft §104): the
            inspector's Key line, listening, says which cue; the deck bridge
            takes the next key pressed on a deck of keys for it, and writes the
            trigger itself. Empty lets go. A command, so the log says who asked;
            what the press wrote is its own record. */
        registry.add ({ "surface.learnKey",
                        "Takes the next Stream Deck key pressed as the named cue's key, or stops listening"
                        " with an empty argument.",
                        { { "cue", 's', false } },
                        true,
                        [&document, &table] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args[0].getString();

                            if (! id.empty() && ! document.findById (id).isValid())
                                return Outcome::rejected (reason::unknownId);

                            table.setLearningKey (id);
                            return Outcome::ok (args);
                        } });

        registry.add ({ "surface.aim",
                        "Chooses the media cue a surface's rotaries edit on its EQ and Send pages,"
                        " or none with an empty argument. One cue for every surface.",
                        { { "cue", 's', false } },
                        true,
                        [&document, &table] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto id = args[0].getString();

                            /*  EMPTY IS NONE, and applied: letting go of the
                                aim is a thing a hand does - a second press of
                                a lit SELECT - not a mistake. */
                            if (id.empty())
                            {
                                table.setAim ({});
                                return Outcome::ok (args);
                            }

                            const auto cue = document.findById (id);

                            if (! cue.isValid())
                                return Outcome::rejected (reason::unknownId);

                            /*  A MEDIA CUE, OR A MIC CUE (Phase 9b): both carry
                                the EQ, the sends and the inserts the pages
                                put under the rotaries. */
                            if (! cue.hasType ("Media") && ! cue.hasType ("Mic"))
                                return Outcome::rejected (reason::badValue);

                            table.setAim (id);
                            return Outcome::ok (args);
                        } });

        /*  A PAGE ON THE SURFACES' ROTARIES, FROM THE WINDOW (namespace draft
            170, BSW; the author, 2026-12-19: "selecting the EQ panel for
            instance would immediately show the rotaries in this mode with the
            corresponding LED lit. Pressing the * button reverts the rotaries
            and displays to their basic mode"). The window sends it when its
            own foot panel opens on the EQ, the dynamics, the sends, the chain
            or a take; every surface with rotaries puts that page up on the
            aimed cue, as its own key would. Not a hand on the surface: it
            takes no foot (§101). Nothing while the faders are flipped - the
            knobs are the automation's then (169). */
        registry.add ({ "surface.page",
                        "Puts a page on every control surface's rotaries, as its page key would: eq, dyn,"
                        " send, fx, loop, or show for the surface's own page. Ignored while the faders are"
                        " flipped to a cue for automation.",
                        { { "page", 's', false } },
                        true,
                        [&table] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto word = args[0].getString();
                            const auto page = pageOfWord (word);

                            //  Pan and width are the sends' walk on from Send (§113), not a panel's.
                            if (! page.has_value() || *page == Page::pan || *page == Page::width)
                                return Outcome::rejected (reason::badValue);

                            table.askPage (word);
                            return Outcome::ok (args);
                        } });

        /*  THE MASTER DIAL (author, 2026-09-26: "Can selecting a parameter in
            the inspector or foot panel on-screen via mouse or touch assign it
            to the master rotary encoder on the D700?"). Any click or touch on
            a number the window draws sends this; the D700's click on the dial
            sends it empty. It stays on that cue's row when the pick moves.

            ONLY A NUMBER SOMEBODY DECIDES: a row the show stores and a client
            may write, one value, a number or a whole number, not a closed set.
            A name, a switch, a menu or a reading has nothing a turn could mean
            and is refused `bad-value`; an address that names nothing is
            `bad-address`. Which way the number moves is read off its row here,
            once, so the bridge turns it on the tick without the document. */
        registry.add ({ "surface.dial",
                        "Puts a number on the control surfaces' master dial by its address, or"
                        " frees the dial with an empty argument. One for every surface.",
                        { { "address", 's', false } },
                        true,
                        [&document, &table] (CommandContext&, const std::vector<osc::Value>& args)
                        {
                            const auto address = args[0].getString();

                            if (address.empty())
                            {
                                table.setDial ({});
                                return Outcome::ok (args);
                            }

                            const auto resolved = document.resolve (address);

                            if (! resolved.isValid())
                                return Outcome::rejected (reason::badAddress);

                            const auto& row = *resolved.attribute;
                            const auto number = row.type() == doc::ValueType::number
                                             || row.type() == doc::ValueType::integer;

                            /*  A LOOP POINT IS A NUMBER A HAND MAY WRITE (Phase 9c,
                                rule BQ amended by namespace draft §19.7): not the
                                show's but tonight's take's - which the document
                                resolves as a node it does not hold - written
                                through the take's door as a trim is through its
                                own: logged, never a step of the history, allowed
                                under the lock. */
                            const auto loopPoint = row.row->owner == "rackChannel"
                                                     && (row.row->name == "loopIn" || row.row->name == "loopOut");

                            if ((resolved.isDerived && ! loopPoint) || row.access() != doc::Access::readWrite
                                  || (row.persist() != doc::Persist::show && ! loopPoint)
                                  || ! number || row.isList() || row.isEnum())
                                return Outcome::rejected (reason::badValue);

                            SurfaceTable::Dial dial;
                            dial.address = address;
                            dial.integer = row.type() == doc::ValueType::integer;
                            dial.hasMinimum = row.row->hasMin;
                            dial.minimum = row.row->minimum;
                            dial.hasMaximum = row.row->hasMax;
                            dial.maximum = row.row->maximum;
                            dial.unit = std::string (row.row->unit);

                            if (row.hasDefault())
                                if (const auto rest = osc::parseDouble (row.defaultText()))
                                {
                                    dial.hasRest = true;
                                    dial.rest = *rest;
                                }

                            table.setDial (std::move (dial));
                            return Outcome::ok (args);
                        } });
    }
}

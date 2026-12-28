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

#pragma once

/*
    THE BRIDGE BETWEEN A BOX OF FADERS AND THE SHOW (namespace draft §16.6).

    What a surface's hands do becomes commands before each tick; what the tree
    says after it becomes motor moves, scribble strips, LEDs, rings and colour.
    Nothing else: the codec (McuCodec) owns the bytes, the profile table
    (SurfaceProfile) owns what a button means, and the engine owns every
    decision - a fader lifted from the bottom starting a clip is the Runner's
    rule over a trim, and the bridge only writes the trim.

    ONE WRITE VERB. A fader is `node.set` on its strip's `target`, a touch is
    `node.touch`/`node.release` on it, a pad is `strip.press`/`strip.release`
    - exactly what the virtual panel and the page send - with the origin
    `surface:<id>`, so the log says which hand did what and the touch table
    gates this surface as it gates every other client. A rotary on an EQ page
    (2026-09-25) is `node.set` on the aimed cue's row, and SELECT is
    `surface.aim`; which page is up is the surface's own and no command. The
    knob above a DCA strip (namespace draft §50) is one `node.setMany` over the
    DCA marks of what plays under it.

    THREE THREADS, AND ONE LOCK.
      - `arrived` runs on the MIDI callback thread. It asks whether a declared
        surface owns the port and pushes the raw bytes into an inbox, under one
        mutex, and does nothing else: no decoding, no document, no tree.
      - `declare`, `beforeTick` and `afterTick` run on the tick thread, which
        owns everything else here - the per-strip caches, the last snapshot,
        the table - exactly as it owns the model.
      - Every byte leaves through `MidiSink::send`, which queues it for the
        sender's worker thread: a SysEx busy-waits on Windows, and it does so
        there rather than on the thread that publishes the tree.

    WHAT IT COSTS A TICK. Before: the inbox's messages, and one coalesced write
    per strip that moved. After: about ten lookups in the snapshot per strip of
    each connected hardware surface, compared with what was last sent, and
    bytes only for what differs. Addresses are composed when a strip's cue, DCA
    or holder changes, never per tick; the caches are made at `declare`.

    NAMES NO JUCE TYPE, so a test with no MIDI interface in the room drives it
    end to end with bytes in and bytes out.
*/

#include <wfg/engine/command/Event.h>
#include <wfg/engine/midi/MidiSink.h>
#include <wfg/engine/surface/SurfaceTable.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace wfg::tree
{
    class TouchTable;
    class TreeSnapshot;
}

namespace wfg::surface
{
    /*  A PAD TAKEN FROM A PAD SURFACE (namespace draft §162; the author,
        2026-12-03): a note that a binding or a MIDI trigger listens for, on a
        port (empty is any) and a channel (nought is any). On a midiPads surface
        whose port it names, that note is not the surface's: it reaches the
        binding, the trigger and the patches, and the strips fill the pads left,
        as the cart fills the keys a Stream Deck's cue keys leave. */
    struct PadClaim
    {
        std::string port;
        int channel = 0;
        int note = 0;

        bool operator== (const PadClaim&) const = default;
    };

    /*  What the show declares about one surface, read off the document by the
        caller once per show revision. */
    struct SurfaceSpec
    {
        std::string id;
        std::string profile;              // the word: virtual | mcu | d700 | midiPads
        std::vector<std::string> ports;   // port ids, bank order: port 0 is strips 0..7, port 1 is 8..15
        bool enabled = true;
        int channel = 0;                  // midiPads: 0 for any, else 1..16
        int firstNote = 36;               // midiPads: the first pad's note
        std::vector<std::string> strips;  // strip ids, in index order
        std::vector<PadClaim> claims;     // midiPads: the show's notes taken by bindings and triggers, any port
    };

    /*  THE PADS A PAD SURFACE PLAYS, in strip order (§162): from `firstNote` up,
        `count` of them, past every note a claim on one of its ports takes - a
        claim's channel counted when both it and the surface name one. Pure. */
    std::vector<int> padNotes (int firstNote, int channel, const std::vector<std::string>& ports,
                               const std::vector<PadClaim>& claims, std::size_t count);

    /*  Whether a claim takes this message off a pad surface's port: a note-on,
        a note-off or a key's pressure on a claimed note and channel. Pure. */
    bool claimTakes (const std::vector<PadClaim>& claims, const std::string& port, const midi::Bytes& message);

    /*  What the machine knows about one declared port tonight. */
    struct PortState
    {
        bool bound = false;
        bool rx = true;
        bool tx = true;
        std::string name;                 // the show's name for it, for the sentence
    };

    //==========================================================================
    /*  A COLOUR AS THE D700 TAKES IT: three components, 0..127 each. */
    struct Rgb
    {
        int red = 0;
        int green = 0;
        int blue = 0;

        bool operator== (const Rgb&) const = default;
    };

    /** A cue's authored `#RRGGBB`, each eight-bit component halved to 0..127
        (control guide §4.4). Nothing for anything that is not that. */
    std::optional<Rgb> colourFromHex (std::string_view text);

    /*  A run's `timbre` - "h s l", the hue in degrees and the saturation and
        lightness from nought to one - as the colour an LED shows, 0..127: the
        hue and the saturation as analysed, at full brightness (author,
        2026-09-23: the saturation shows how broad the spectrum is, and is
        kept). The lightness is not read but for silence: a silent frame,
        lightness nought, is black, which is off. Nothing for an empty or
        malformed text: a run whose analysis has not arrived has no colour yet. */
    std::optional<Rgb> colourFromTimbre (std::string_view text);

    /*  EIGHT LEVELS A COMPONENT, which is what a colour is compared in: a
        colour is written again only when it moved a step somebody could see.
        What is written is the colour itself, not its level. */
    Rgb colourLevels (Rgb colour) noexcept;

    /*  WHAT AN RGB SURFACE'S LEDS ARE SENT for a colour as the eye should see
        it: the total light held to `ledLightBudget` channels' worth, each
        channel trimmed, the response straightened by `ledGamma`
        (SurfaceProfile.h). Every colour a D700 is sent passes through it. */
    Rgb forTheLeds (Rgb colour) noexcept;

    //==========================================================================
    class SurfaceBridge
    {
    public:
        using Submit = std::function<bool (Event)>;
        using PortStates = std::function<PortState (const std::string& portId)>;

        SurfaceBridge (midi::MidiSink& sink, SurfaceTable& table);
        ~SurfaceBridge();

        SurfaceBridge (const SurfaceBridge&) = delete;
        SurfaceBridge& operator= (const SurfaceBridge&) = delete;

        /*  Tick thread, when the show changes or a port is bound again: the
            surfaces the show declares, and a way to ask about a port.

            REPLACES THE DECLARATION. A surface whose ports are all bound with
            rx and tx on is CONNECTED, and the table says so; one that has
            just become connected is re-asserted in full on the next afterTick
            - asked who it is, then every display, LED, fader, ring and colour
            painted, because the firmware and whatever ran before may have left
            anything on it. Otherwise it is not connected and the table carries
            one sentence naming the first thing wrong: "the port \"D700 bank
            1\" has no device behind it", "... has rx turned off", "... has tx
            turned off", "a d700 surface needs its ports: none is declared",
            "it is switched off in the show", or a port another surface already
            carries. A virtual surface is always connected, and nothing is sent
            to it or read from it here.

            A surface NOT CONNECTED IS NEITHER DRIVEN NOR HEARD (§16.6), and a
            surface that stops being connected - or disappears - lets go of
            whatever its hands were holding: its held pads and gates are
            released and its touches given back (`node.releaseAll`), on the
            next beforeTick. A surface whose shape is unchanged keeps its
            caches, so a show edit repaints nothing.

            Answers whether the table changed, so the caller can ask the tree
            to rebuild. */
        bool declare (std::vector<SurfaceSpec> surfaces, const PortStates& portState);

        /*  Tick thread, just before the `declare` that follows a rebind: these
            ports were opened again - put on another device, or found their
            device again after it went. A unit arrives knowing nothing (PRD
            §4.9), and the same port name, connected before and after, kept
            what the bridge had sent the one before it (the author, 2026-11-03:
            a Mackie put where the D700 had been was sent no fader until a
            value moved). So the line of a surface on one of them lets go of what
            its hands held, and is asked who it is and painted whole once it is
            connected; the first line's serial, which is the surface's, is
            forgotten. The lines beside it are as they were - but a D700's two
            are one unit. A port no surface is on is nothing. */
        void portsRebound (const std::vector<std::string>& portIds);

        /*  MIDI callback thread: one complete message arrived on a port.

            True when a declared, enabled hardware surface owns that port - so
            the trigger matcher does not also see it - and false otherwise. A
            message for a surface that is not connected (a port unbound, rx off
            or tx off) is owned and dropped. Takes the inbox mutex for a push
            and nothing else. */
        bool arrived (const std::string& portId, const midi::Bytes& message);

        /*  Tick thread, before the Runner's hook (plan decision 13): drains the
            inbox in arrival order and submits what the hands did, reading
            targets and values off the snapshot the last afterTick kept.

            FADERS ARE COALESCED to one `node.set` per strip per tick, the latest
            position winning, and so are an encoder's detents and a pad's
            pressure: a moving fader sends hundreds of positions a second and
            the tree shows one a tick. Touches, presses, releases and buttons
            are submitted as they arrive, so a touch always reaches the queue
            before that tick's write.

            Answers whether the surface table changed - a surface said who it
            is - so the caller can ask the tree to rebuild. */
        bool beforeTick (const Submit& submit, std::int64_t tick);

        /*  Tick thread, after the tree is published: what each connected,
            enabled Mackie surface should show, compared with what it was last
            sent, and the difference sent. Keeps the snapshot for the next
            beforeTick. */
        void afterTick (std::shared_ptr<const tree::TreeSnapshot> snapshot,
                        const tree::TouchTable& touches, std::int64_t tick);

        /*  How many SysEx messages were NOT sent because `isSafeSysEx` refused
            them. Every one is a programming error - a command byte outside the
            six the D700 is known to survive - and nought is the only right
            answer. */
        std::size_t refusedSysEx() const noexcept;

        /*  A FADER THAT IS A BINDING'S CONTROL (namespace draft §162): a strip
            whose role is binding hands its hand's place to `moved`, and its
            motor stands where `travel` says; while `learning` names a binding,
            the next fader a hand moves becomes that binding's - the strip's
            role and binding written, and the binding's source, as one step.
            Set before the ticks start; all three on the tick thread. */
        struct BindingHooks
        {
            std::function<void (const std::string& binding, double travel)> moved;
            std::function<std::optional<double> (const std::string& binding)> travel;
            std::function<std::string()> learning;
        };

        void bindTo (BindingHooks hooks);

        /*  MIDI callback thread: whether this port carries a surface whose own
            faders Learn should be taught through (§162) - a Mackie or a D700 -
            rather than its raw messages. Takes the inbox mutex. */
        bool learnsThroughStrips (const std::string& portId) const;

    private:
        struct State;
        std::unique_ptr<State> impl;
    };
}

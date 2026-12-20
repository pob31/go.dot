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
    The control surfaces this show declares, the strips on them, and the DCAs
    those strips can ride (PRD §3.16, §3.27, §3.28; namespace draft §16.7).

    THREE OBJECTS, AND ONE OF THEM IS NEVER STORED. A surface is a box the show
    talks to through declared MIDI ports - "the D700 on P1 and P2, expecting
    the Mackie preset" - and a strip is one fader or pad on it. Both are the
    show's, and travel in the file. A DCA is a named trim that cues are marked
    with; its name is the show's, and its TRIM is what somebody's fader is
    doing tonight, which the tree publishes and the file never holds (§4.10).

    WHAT A STRIP IS DOING IS THE ENGINE'S ANSWER, READ AND NEVER WORKED OUT. The
    node its fader rides now, the word its display shows, the cue on it: all of
    it is published at /godot/slot/<id> from the run table, and a client that
    decided for itself which run held a strip would be a second answer to a
    question with one. What this file adds is what a column has to DRAW - the
    cue's name and colour, the DCA's short name, the value under the fader -
    looked up once per pass so that a panel reads one row per strip.

    BOTH THE SURFACES TAB AND THE VIRTUAL PANEL READ THIS, which is why a strip's
    row carries everything a column shows: two views that looked a strip up
    their own ways would come to disagree about it.

    std only, and a pure reading of the snapshot the window already holds.
*/

#include <wfg/engine/surface/DcaKnob.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <cstddef>
#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::client::model
{
    /** One declared control surface, as the tree publishes it at /godot/surface/<id>. */
    struct SurfaceRow
    {
        std::string id;
        std::string name;
        std::string profile;              // virtual | mcu | d700 | midiPads | streamDeck
        std::vector<std::string> ports;   // port ids, bank order (split on spaces)
        std::string preset;
        bool enabled = true;
        int strips = 0;
        bool connected = false;
        std::string problem;
        std::string serial;
        int channel = 0;                  // midiPads
        int firstNote = 36;               // midiPads

        //  A Stream Deck's (namespace draft §95).
        std::string device {};            // the deck's serial, or empty for the first free one
        std::string cart {};              // the cart it shows, or empty for the show's first
        bool showKeys = false;            // GO, Esc, Doh! and the standby's arrows on it
        int brightness = 70;
        std::string model {};             // the model found: mk2, plus, ... or empty
        std::string keys {};              // what each key shows, as surface/<id>/keys publishes it

        /** The name, or the profile's own words when it has none ("Mackie Control", "Asparion D700", "Pads", "Virtual panel"). */
        std::string label() const;

        /** Its state in words, never colour alone: "connected", "off" when not enabled, the engine's `problem` sentence when there is one, "not connected" otherwise. A virtual surface is always "connected". */
        std::string stateWord() const;
    };

    /** One strip, as /godot/slot/<id> publishes it (kind = strip), with what is on it. */
    struct StripRow
    {
        std::string id;
        std::string surface;
        int index = 0;
        std::string role;        // sampler | dca | binding
        std::string dca;         // the DCA a dca strip rides
        std::string binding;     // the binding a binding strip's fader drives (§162)
        std::string endpoint;    // absolute (a fader) | gate (a pad)
        std::string target;      // the node its fader rides now, or empty
        std::string word;        // free | dca | unassigned | armed | pending | playing | held | stopping | closing
        std::string cue;         // the member cue on it, or empty
        std::string holder;      // the run holding it, or empty
        std::string cueName;     // /godot/cue/<cue>/name
        std::string cueShortName;
        std::string cueNumber;
        std::string cueColour;   // #RRGGBB or empty
        std::string timbre;      // the holder run's timbre ("h s l"), or empty
        std::string tint {};     // a picture holder's tint (#RRGGBB, namespace draft §49), or empty
        std::string dcaName;     // for a dca strip: the DCA's shortName, else its name

        /*  FOR A DCA STRIP, WHAT IT RIDES AS ONE COLOUR (namespace draft §38,
            WR): "#RRGGBB" - its members' sound and pictures blended, as its
            rotary lights - or empty with nothing up. */
        std::string dcaColour;

        /*  FOR A DCA STRIP, WHAT THE KNOB ABOVE IT REACHES (namespace draft
            §50): the marks of what plays under its DCA now, the one shown
            first - the bridge's own rule - and whether pictures are assigned
            to it, which is where its knob starts. */
        std::vector<surface::DcaMark> dcaMarks;
        bool dcaPictures = false;
        bool dcaSound = false;  // and sound assigned to it: with pictures, its level reads in both (§80)

        bool hasLevel = false;   // whether `target` names a node with a value
        double levelDb = -120.0; // that value
        bool held = false;       // the holder run's `held`

        /*  A POOL ON THE STRIP (namespace draft §168): whether the cue on it is
            one, and the clip its last press started - its short name, else its
            name, else what it does, as the scribble says it (P.3) - or empty
            before the pool's first press. The label stays the pool's. */
        bool pool = false;
        std::string clip {};

        /** What a strip label shows: the cue's shortName, else its name; a dca strip's DCA name; "—" (an em dash) for a free one. Not cut: the caller fits it. */
        std::string label() const;

        /*  THE WORD UNDER THE LABEL: what the strip is doing, "free" for
            nothing - and on a pool's strip while it plays or is held, the clip
            its last press started after the word (namespace draft §168, P.7).
            UTF-8. */
        std::string wordShown() const;
    };

    struct DcaRow
    {
        std::string id;
        std::string name;
        std::string shortName;
        std::string parent;      // the DCA it sits inside
        double trimDb = 0.0;

        std::string label() const;   // shortName, else name, else the id
    };

    /** Every declared surface, in /godot/surface/order. */
    std::vector<SurfaceRow> readSurfaces (const tree::TreeSnapshot&);

    /*  WHETHER THE SHOW HAS A MASTER DIAL TO PUT A NUMBER ON (2026-09-26): a
        Mackie or a D700 it declares and has not switched off. A show with
        none sends no `surface.dial` for every click in the inspector. */
    bool hasMasterDial (const tree::TreeSnapshot&);

    /** Every strip of every surface: surface order, then index. */
    std::vector<StripRow> readStrips (const tree::TreeSnapshot&);

    /*  WHAT THE LAST PASS ENDED IN (namespace draft §30.4, §34), as
        `/godot/surface/lanePass` says it: the tick it ended on - nought or
        less for no pass yet - its cue, and `kept` with the points it wrote,
        the seconds they span (`spans`) and the lanes, by name; `untouched`,
        `locked` or `dropped`. */
    struct LanePass
    {
        std::int64_t tick = -1;
        std::string cue;
        std::string how;
        int points = 0;
        double from = 0.0;
        double to = 0.0;
        bool spans = false;
        std::vector<std::string> lanes;

        /*  The same lanes by key, as the engine spells them - `level`, a mix's
            identifier, `<mix>/pan`, an EQ's or dynamics' row - for the
            waveform to draw the first one written (namespace draft 169). */
        std::vector<std::string> keys;
    };

    /*  ONE FLIPPED FADER (namespace draft §34): the lane it shows - `level`,
        or a mix's identifier - the lane's name as a person reads it, the level
        or the mix's name, whether its REC is armed, and what it rides: the
        number as it is heard. */
    struct LaneFaderReading
    {
        std::string key;
        std::string name;
        bool armed = false;
        bool hasRide = false;
        double rideDb = 0.0;

        /*  AND THE KNOB ABOVE IT (namespace draft 152): a send's lean as it is
            heard, where the cue sends into this mix with one to ride. */
        bool hasLean = false;
        double lean = 0.0;

        /*  WHERE ITS KNOB'S RIDE IS WRITTEN: a mix's under its bus, an aux's
            under its slot (§177); empty for the level, which has no knob. */
        std::string leanAt;

        /*  That address, or a mix's for a reading that names none - one put
            together by hand rather than read from the tree. */
        std::string leanAddress() const
        {
            return ! leanAt.empty() ? leanAt : "/godot/bus/" + key + "/panRide";
        }
    };

    /*  THE FADERS FLIPPED TO A CUE (namespace draft §34), as the tree says:
        the cue, whether a pass runs, every lane on the faders in strip order
        - the level, then the show's mixes, then its auxes (§177) - and what
        the last pass ended in. */
    struct LaneRecordReading
    {
        std::string cue;
        bool flipped = false;
        bool recording = false;
        std::vector<LaneFaderReading> faders;
        LanePass pass;

        /*  THE LANE LOOKED AT (namespace draft 169, BSS), by key, as a flipped
            strip's SELECT or the window's own picker last said: `level`, a
            mix, `<mix>/pan`, an EQ's or dynamics' row. Empty while nothing is
            flipped. */
        std::string shown;

        /*  THE KNOBS' RIDES ON THE FLIPPED CUE'S EQ AND DYNAMICS (namespace
            draft 153), by row - the value as heard. Its two RECs, `eq` and
            `dyn`, are among `faders` after the mixes, as the REC row lists
            them, though no fader rides them. */
        std::map<std::string, double> paramRides;

        /** The fader of one lane, or null when the faders show no such lane. */
        const LaneFaderReading* faderOf (const std::string& key) const;

        /** The armed lanes' names, in strip order. */
        std::vector<std::string> armedNames() const;
    };

    LaneRecordReading readLaneRecord (const tree::TreeSnapshot&);

    /*  THE LANE A FLIPPED FADER RIDES, by its target (namespace draft §34):
        `level` for `/godot/surface/laneRide`, a mix's identifier for
        `/godot/bus/<mix>/laneRide`, an aux's for `/godot/slot/<aux>/laneRide`
        (§177), nothing for any other node. */
    std::optional<std::string> laneKeyOfRide (const std::string& target);

    /*  THE LANE RECORDER'S NAME: on the waveform's button at rest, and at the
        head of every sentence that says what a pass did, so the button and
        what it reports are one thing by one name. "Level autom." was the
        author's (2026-10-05, QY); since the faders record the sends too
        (2026-10-06, §34) it is "Autom." - the implementer's word, which the
        author kept when asked. */
    inline constexpr const char* laneRecorderName = "Autom.";

    /*  WHAT A PASS ENDED IN, IN WORDS (namespace draft §30.4): the points it
        wrote and the seconds they span - "Level autom.: 7 points, 12.0–41.5 s",
        minutes and seconds past a minute as the ruler writes them, a full stop
        for the decimal in every locale - or that nothing was written, and why.
        Empty for no pass. */
    std::string lanePassWords (const LanePass&);

    /** The strips of one surface, from a readStrips result, in index order. */
    std::vector<StripRow> stripsOf (const std::vector<StripRow>& strips, const std::string& surfaceId);

    /** Every declared DCA, in /godot/dca/order. */
    std::vector<DcaRow> readDcas (const tree::TreeSnapshot&);

    /** Menu choices for a DCA reference, {id, label}, "(none)" first with an empty id.
        The label is the DCA's whole name, which a menu has room for, and
        `DcaRow::label()` only when it has none. */
    std::vector<std::pair<std::string, std::string>> dcaChoices (const std::vector<DcaRow>&);

    /*  THE ROLE CELL'S ONE MENU (namespace draft §30, S4). The author,
        2026-10-05: "Removing sampler faders and adding some DCA in the
        surface parameters did not show the DCA anywhere". A DCA reached a
        fader only through two cells, the Role and then the DCA, and the
        second was a dash that took no click until the first said DCA - so
        the one way to do it was hidden behind a step nobody could see.

        Now one menu says both: "Sampler", then "DCA: <name>" for every DCA
        the show declares, in the show's order. A show with no DCA has one
        greyed item instead, pointing at ADD DCA, rather than offering a DCA
        strip that would ride nothing. And what the strip is NOW is always one
        of the items (`now`): a DCA strip riding none, or naming a DCA the show
        no longer declares, is shown as what it is, at the end, so the menu
        never opens with nothing picked - which would read as a strip with no
        role at all. */
    struct RoleChoice
    {
        std::string role;        ///< sampler | dca | binding; empty for the greyed "no DCA yet"
        std::string dca;         ///< the DCA a dca choice rides, by identifier; empty for sampler
        std::string binding;     ///< the binding a binding choice drives (§162)
        bool makes = false;      ///< "New binding": one is made, then the strip given it
        std::string label;
        bool enabled = true;
        bool now = false;        ///< what the strip is now
    };

    /*  A BINDING A FADER MAY DRIVE (§162), as the role menu names it: its
        identifier and "Binding: Console master". */
    struct BindingChoice
    {
        std::string id;
        std::string label;
    };

    std::vector<RoleChoice> roleChoices (const StripRow& strip, const std::vector<DcaRow>& dcas,
                                         const std::vector<BindingChoice>& bindings = {});

    /** What the Role cell shows: the label of the `roleChoices` item that is `now`. */
    std::string roleWords (const StripRow& strip, const std::vector<DcaRow>& dcas,
                           const std::vector<BindingChoice>& bindings = {});

    /*  WHICH FADER A BINDING IS DRIVEN BY (§162): "Asparion D700 · fader 3",
        as the strip menu names it, or empty when no strip names it. */
    std::string stripDriving (const std::string& bindingId, const std::vector<StripRow>& strips,
                              const std::vector<SurfaceRow>& surfaces);

    /*  THE WRITES ONE CHOICE MAKES, {address, value}, in the order they are
        sent: the role first, then the DCA. A DCA chosen is `role dca` and
        `dca <id>`; Sampler is `role sampler` and `dca` cleared, so a sampler
        strip carries no DCA that nothing shows. What is already so is not
        written, because each write is an undo step and a line in the log; a
        greyed item writes nothing. */
    std::vector<std::pair<std::string, std::string>> roleWrites (const StripRow& strip,
                                                                 const RoleChoice& choice);

    /*  WHICH FADERS RIDE A DCA, IN WORDS (namespace draft §30, S4): the DCA
        list's read-out, so a DCA no fader rides is seen at once rather than
        found out at the desk. "Fader 3", "Faders 3 and 7"; with more than one
        surface in the show each is named as the strip menu names it,
        "Asparion D700 · fader 5", one surface after another with "; "
        between. A pad is a pad. "no fader" when none does. Only a strip whose
        role is dca counts: the engine reads `dca` on no other. */
    std::string fadersRiding (const std::string& dcaId, const std::vector<StripRow>& strips,
                              const std::vector<SurfaceRow>& surfaces);

    /*  WHERE A STRIP DRAGGED IN THE SURFACES TAB LANDS (namespace draft §30,
        S4). `gap` is the gap between rows the hand let go in - 0 above the
        first strip, `count` below the last - and `from` the dragged strip's
        row. The answer is `object.move`'s member position, in the list AS IT
        STANDS with the dragged strip still counted (model/Reorder.h's rule,
        and `bus.move`'s): let go below itself, it takes the position of the
        strip it lands after, and above itself the position of the one it
        lands before. Nothing when letting go there leaves it where it is - in
        the gap either side of itself - or when either number is off the list. */
    std::optional<int> stripMovePosition (int from, int gap, int count);

    /*  THE STRIP MENU OF ONE SAMPLER MEMBER, {id, label} (author, 2026-09-25:
        "There should be a drop down menu to assign the strip. Like for the
        direct outs, it should state what is the previous assignment in
        chronological order of the cuelist unless it's free" - "Same for
        pads").

        "automatic" first, with an empty id, saying where automatic placement
        puts this member now. Then every sampler strip - faders and pads - in
        the order automatic placement fills them, each saying in words what is
        on it: another member of this group, what the nearest earlier sampler
        group in the list put there, or free. Never a refusal, as the
        direct-out menu never refuses: the mark informs the choice.

        What a strip carries is the engine's answer (`stripNow`,
        `stripsBefore`), never worked out here: the rule that places members
        lives where they are armed. */
    std::vector<std::pair<std::string, std::string>> stripChoices (const tree::TreeSnapshot&,
                                                                   const std::string& cueId);

    /** The five profiles, {word, label}: virtual "Virtual panel", mcu "Mackie Control", d700 "Asparion D700", midiPads "Pads", streamDeck "Stream Deck". */
    std::vector<std::pair<std::string, std::string>> profileChoices();

    //==========================================================================
    /*  A MASTER SECTION AND ITS EXTENSIONS (namespace draft §172; the author,
        2026-12-19: "a Main bank of eight and then the extra banks on separate
        lines sharing the first one and have the ports for the subsequent
        extensions"). A Mackie or a D700 is drawn as its master's line, then a
        line for each extension, a port each; what the lines share - the
        name, the profile, the preset, the switch - is the master's. */

    /** Whether a profile has extensions: a Mackie or a D700. */
    bool hasExtensions (const std::string& profile);

    /** Whether a profile is reached through a port at all: a Mackie, a D700 and a pad controller. */
    bool takesPorts (const std::string& profile);

    /*  ONE LINE OF THE SURFACES LIST: its surface, by place in the list read,
        and its bank - nought for the master's line, which is every other
        profile's only one. */
    struct SurfaceLine
    {
        std::size_t surface = 0;
        std::size_t bank = 0;

        bool extension() const noexcept { return bank > 0; }
        bool operator== (const SurfaceLine&) const = default;
    };

    /** Every surface's lines, in the surfaces' order: its master's, then an extension's for each port after the first. */
    std::vector<SurfaceLine> surfaceLines (const std::vector<SurfaceRow>& surfaces);

    /** An extension's line in words: "Extension 1 · faders 9–16" (UTF-8). Empty for the master's. */
    std::string extensionWords (std::size_t bank);

    /** The port a line is on, by identifier; empty for one not chosen yet, written `-` (§172). */
    std::string portOf (const SurfaceRow& surface, std::size_t bank);

    /*  THE PORTS A SURFACE IS WRITTEN WITH once one line's port is chosen, as
        `surface/<id>/ports` takes them: that line's port, or `-` for none,
        and every other line as it was. A master alone with no port is no
        ports at all. */
    std::string portsWithLine (const SurfaceRow& surface, std::size_t bank, const std::string& port);

    /*  AND ONCE AN EXTENSION'S LINE IS TAKEN AWAY: the lines after it move up
        a bank, since that unit is not there any more. Its strips are kept
        (BTA): a Mackie's go to its fader banks. */
    std::string portsWithoutLine (const SurfaceRow& surface, std::size_t bank);

    /*  WHAT ADD SURFACE OFFERS (namespace draft §172, BTB; the author: "In the
        add menu in either cases have the master section of the controler until
        one is added, then show extensions instead. Removing the master section
        removes the extensions and resets the add menu to adding a master
        section."). The profiles in their order, but a Mackie's and a D700's
        master offered only while the show has none, and its extension in its
        place once it has: `extends` names the surface it is added to, the
        first of that profile in the show's order - an older show may have
        two. */
    struct AddChoice
    {
        std::string profile;     ///< the profile a new surface is made with, or the one extended
        std::string extends;     ///< the surface an extension is added to; empty for a new surface
        std::string label;       ///< "Mackie Control", "Mackie Control extension"

        bool operator== (const AddChoice&) const = default;
    };

    std::vector<AddChoice> addChoices (const std::vector<SurfaceRow>& surfaces);

    /*  WHETHER A STRIP IS UNDER A FADER (§172, BTF): on a D700, whose strips
        are never banked (§127, BFQ), a strip past the faders its lines make -
        eight a line - is on none, and the window says so. A Mackie's go to
        its fader banks; any other profile's are always somewhere. */
    bool stripOnAFader (const SurfaceRow& surface, int index);

    /*  ONE KEY OF A STREAM DECK, as `surface/<id>/keys` says it (namespace
        draft §95): what it does - `cue` with the cue, `go`, `esc`, `doh`, `pause`,
        `standbyUp`, `standbyDown`, a page's word, or nothing - and its words,
        its colour as #rrggbb, and whether it is lit or dim. */
    struct DeckKeyRow
    {
        std::string action;
        std::string trigger;      ///< a learnt key's trigger (§104)
        std::string cue;
        std::string top;
        std::string label;
        std::string bottom;
        std::string colour;
        bool lit = false;
        bool dim = false;
    };

    std::vector<DeckKeyRow> deckKeysOf (const std::string& keysText);

    /** What a Stream Deck surface's Deck menu offers, {serial, label}: the first free deck (empty), then every deck plugged in, by model and serial ("Stream Deck MK.2 · AL12K1A00001"); a named deck not plugged in last, as "<serial> (not plugged in)". */
    std::vector<std::pair<std::string, std::string>> deckChoices (const tree::TreeSnapshot&, const std::string& current);

    /** What its Cart menu offers, {list, label}: the show's first cart (empty), then every cart by name. */
    std::vector<std::pair<std::string, std::string>> cartChoices (const tree::TreeSnapshot&);

    /** The columns and rows of a model's keys, by its word; the MK.2's five by three for a word nobody knows, or none found yet. */
    std::pair<int, int> deckGrid (const std::string& modelWord);

    /*  WHAT A SURFACE'S ROTARIES ARE DOING (author, 2026-09-25): the first
        surface, in the show's order, whose EQ or Send page is up, with the
        cue every surface is aimed at and the address its page last wrote -
        empty until a hand has adjusted something. Read by address, a handful
        of lookups a pass, since the window asks at every refresh. */
    struct SurfacePage
    {
        bool up = false;          ///< an EQ or Send page is up on some surface
        std::string surface;
        std::string word;         ///< eq, send or fx
        int index = 0;
        int count = 1;
        std::string edited;       ///< what it last wrote; empty since it came up
        std::string aim;          ///< /godot/surface/aim, whether or not a page is up
        int moves = 0;            ///< how often a hand moved it (namespace draft §101)
    };

    SurfacePage readSurfacePage (const tree::TreeSnapshot&);

    /** Every surface's page, in the show's order, up or not: `up` and `word`
        are that surface's own. */
    std::vector<SurfacePage> readSurfacePages (const tree::TreeSnapshot&);

    /*  WHICH SURFACE HOLDS THE FOOT (namespace draft §101; the author,
        2026-10-22: "Pressing the toggles on the Streamdeck or the Surface to
        assign EQ, Sends and so on should release when another device or the
        main UI. If the device would get disconnected when the Eq panel is
        selected then we wouldn't be able to exit the foot panel selected on
        the device."). The last hand wins, as it does for the aim: the surface
        whose page a hand moved last - a page key, a rotary or a dial - holds
        the foot while that page is up, and the window's own hand on the foot
        lets go of it until a surface moves again. A surface first seen, or
        connected again, has moved nothing: a Stream Deck+ plugged in with its
        dials on a page does not take the foot. */
    struct SurfaceHold
    {
        std::string surface;                    ///< the surface holding the foot, or empty: the window's own
        std::map<std::string, int> movesSeen;   ///< each surface's count when last looked at
    };

    /** The hold after one look at the pages; `windowMoved` is true when the
        foot is no longer what the hold last put there. Answers the page that
        holds the foot, or a page not up. */
    SurfacePage followSurfaces (SurfaceHold&, const std::vector<SurfacePage>&, bool windowMoved);
}

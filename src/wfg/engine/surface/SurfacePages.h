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
    A SURFACE'S EQ AND SEND PAGES, AS NUMBERS AND WORDS (author, 2026-09-25).

    Pick a sample with SELECT, press EQ, and the rotaries are that cue's EQ;
    press Send and they are its send levels. This file is what the rotaries
    mean on those pages - which control each one turns, how far a detent moves
    it, what its screen says, how its ring stands and which colour it wears -
    and nothing about bytes or the tree, which are the bridge's. So it is
    pure, and a test pins every law without a surface in the room.

    THE EQ MAP IS THE AUTHOR'S, sixteen controls in the order a hand meets
    them left to right: the high-pass, band one's shape, frequency, gain and
    width, band two's frequency, gain and width - then band three's, band
    four's shape and the rest of it, and the low-pass. Sixteen rotaries show
    them at once; eight show the first row, and a second press of EQ the
    second ("If there is only one set of rotaries the second press open the
    higher bands, if there are 2 banks of 8 then assign all of the bands").

    A PRESS SWITCHES: the high-pass and the low-pass in and out on their
    frequency's rotary, a band in and out on its gain's (eqB<n>On - off keeps
    the numbers), and a shape between its peak and its shelf. A frequency's
    or a width's press does nothing.

    std only.
*/

#include <wfg/engine/surface/FaderCurve.h>

#include <array>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>

namespace wfg::surface
{
    /*  What a surface's rotaries show. `fx` since 2026-09-26: the aimed cue's
        inserts, their parameters in each plugin's own order (the author's
        decision), the inserts walked in chain order. `loop` since Phase 9c:
        the aimed mic cue's take, on Pan. `dyn` since namespace draft §141
        (BIA): the aimed cue's own dynamics, reached by EQ walking on past its
        last page. */
    enum class Page { show, eq, send, fx, loop, pan, width, dyn };

    /** The word `surface/page` publishes: show, eq, send, fx, loop, pan, width or dyn. */
    std::string_view pageWord (Page page) noexcept;

    /** The page a word of surface/page names, or none for a word that names no page. */
    std::optional<Page> pageOfWord (std::string_view word) noexcept;

    /*  HOW A CONTROL MOVES AND READS. A frequency and a width are turned in
        ratios and drawn on a logarithmic ring; a gain in decibels, drawn from
        the centre; a shape is a choice of two; a send's level moves along the
        fader's own law, so its ring is where a fader would be. */
    enum class Law { frequency, gain, width, shape, level, pan, stereoWidth, decibels, time, ratio };

    /*  THE PAN PAGES (namespace draft §113, the author 2026-10-25): where the
        aimed cue's sends sit in their mixes, one rotary a mix channel as the
        Send page lays them, on the Pan button - a pan where one channel meets
        two, a balance where two meet two or one, in -1..1 and pressed back to
        the centre; then, Pan again, the widths of the sends two channels wide
        into two, in 0..1 and pressed to swap the sides. `Law::pan` is a lean,
        drawn from the centre; `Law::stereoWidth` a width, drawn from the left
        (`Law::width` is the EQ's Q). Both turn `pagePlacePerDetent` a detent.

        THE DYNAMICS PAGE'S (§141, BIG): `decibels` a threshold, a knee or a
        range - half a decibel a detent like a gain, but drawn from the left
        and with no plus sign, since it is no boost; `time` milliseconds in
        ratios, from nought where the range allows it (a gate's hold); `ratio`
        so many to one, in ratios. */
    inline constexpr double placeLeanMin = -1.0;
    inline constexpr double placeLeanMax = 1.0;
    inline constexpr double placeWidthMin = 0.0;
    inline constexpr double placeWidthMax = 1.0;

    /** What a press on a control does. */
    enum class Press { none, toggleSwitch, toggleShape };

    struct EqControl
    {
        std::string_view row;         // the media row it turns: eqB2Gain
        std::string_view label;       // at most twelve characters, a D700's first row
        std::string_view shortLabel;  // at most seven, an MCU scribble strip
        Law law;
        double minimum;
        double maximum;
        int colour;                   // 0 the high-pass, 1..4 the bands, 5 the low-pass (audio/EqColours.h)
        std::string_view switchRow;   // what takes this control's band out when it is false
        Press press;
        std::string_view shelf;       // a shape: the shelf its band may be
    };

    inline constexpr int eqControlCount = 16;

    /*  THE AUTHOR'S MAP. The ranges are the parameter table's; a test holds
        them to it. */
    inline constexpr std::array<EqControl, eqControlCount> eqControls { {
        { "eqHpfFreq", "HP freq",  "HP Frq",  Law::frequency, 20.0,  2000.0,  0, "eqHpf",  Press::toggleSwitch, {} },
        { "eqB1Shape", "B1 shape", "B1 Shp",  Law::shape,     0.0,   0.0,     1, "eqB1On", Press::toggleShape,  "lowShelf" },
        { "eqB1Freq",  "B1 freq",  "B1 Frq",  Law::frequency, 20.0,  20000.0, 1, "eqB1On", Press::none,         {} },
        { "eqB1Gain",  "B1 gain",  "B1 Gain", Law::gain,      -24.0, 24.0,    1, "eqB1On", Press::toggleSwitch, {} },
        { "eqB1Q",     "B1 Q",     "B1 Q",    Law::width,     0.1,   10.0,    1, "eqB1On", Press::none,         {} },
        { "eqB2Freq",  "B2 freq",  "B2 Frq",  Law::frequency, 20.0,  20000.0, 2, "eqB2On", Press::none,         {} },
        { "eqB2Gain",  "B2 gain",  "B2 Gain", Law::gain,      -24.0, 24.0,    2, "eqB2On", Press::toggleSwitch, {} },
        { "eqB2Q",     "B2 Q",     "B2 Q",    Law::width,     0.1,   10.0,    2, "eqB2On", Press::none,         {} },
        { "eqB3Freq",  "B3 freq",  "B3 Frq",  Law::frequency, 20.0,  20000.0, 3, "eqB3On", Press::none,         {} },
        { "eqB3Gain",  "B3 gain",  "B3 Gain", Law::gain,      -24.0, 24.0,    3, "eqB3On", Press::toggleSwitch, {} },
        { "eqB3Q",     "B3 Q",     "B3 Q",    Law::width,     0.1,   10.0,    3, "eqB3On", Press::none,         {} },
        { "eqB4Shape", "B4 shape", "B4 Shp",  Law::shape,     0.0,   0.0,     4, "eqB4On", Press::toggleShape,  "highShelf" },
        { "eqB4Freq",  "B4 freq",  "B4 Frq",  Law::frequency, 20.0,  20000.0, 4, "eqB4On", Press::none,         {} },
        { "eqB4Gain",  "B4 gain",  "B4 Gain", Law::gain,      -24.0, 24.0,    4, "eqB4On", Press::toggleSwitch, {} },
        { "eqB4Q",     "B4 Q",     "B4 Q",    Law::width,     0.1,   10.0,    4, "eqB4On", Press::none,         {} },
        { "eqLpfFreq", "LP freq",  "LP Frq",  Law::frequency, 1000.0, 20000.0, 5, "eqLpf", Press::toggleSwitch, {} },
    } };

    /*  THE DYNAMICS PAGE (namespace draft §141, BIA, BIG - the layout mine):
        the compressor's six, the gate's five, the key filter's two and the
        detector - fourteen, so the D700's sixteen rotaries hold the whole stage
        and a Mackie's eight two pages. A press on a threshold takes its half
        in and out; on the key filter, the whole stage; on the detector, peak or
        RMS - a choice of two as a band's shape is, "peak" one side and "rms"
        the other. Every control dims while what it belongs to is out. The
        ranges are the parameter table's; a test holds them to it. */
    inline constexpr int dynControlCount = 14;

    inline constexpr std::array<EqControl, dynControlCount> dynControls { {
        { "dynThreshold",     "Threshold",    "Thresh",  Law::decibels, -60.0, 0.0,     1, "dynCompOn", Press::toggleSwitch, {} },
        { "dynRatio",         "Ratio",        "Ratio",   Law::ratio,    1.0,   100.0,   1, "dynCompOn", Press::none,         {} },
        { "dynAttack",        "Attack",       "Attack",  Law::time,     0.05,  200.0,   1, "dynCompOn", Press::none,         {} },
        { "dynRelease",       "Release",      "Release", Law::time,     5.0,   2000.0,  1, "dynCompOn", Press::none,         {} },
        { "dynKnee",          "Knee",         "Knee",    Law::decibels, 0.0,   24.0,    1, "dynCompOn", Press::none,         {} },
        { "dynMakeup",        "Make-up",      "Makeup",  Law::gain,     -24.0, 24.0,    1, "dynCompOn", Press::none,         {} },
        { "dynGateThreshold", "Gate thresh",  "G Thrsh", Law::decibels, -90.0, 0.0,     3, "dynGateOn", Press::toggleSwitch, {} },
        { "dynGateRange",     "Gate range",   "G Range", Law::decibels, -80.0, 0.0,     3, "dynGateOn", Press::none,         {} },
        { "dynGateAttack",    "Gate attack",  "G Att",   Law::time,     0.05,  200.0,   3, "dynGateOn", Press::none,         {} },
        { "dynGateHold",      "Gate hold",    "G Hold",  Law::time,     0.0,   500.0,   3, "dynGateOn", Press::none,         {} },
        { "dynGateRelease",   "Gate release", "G Rel",   Law::time,     5.0,   2000.0,  3, "dynGateOn", Press::none,         {} },
        { "dynKeyLowCut",     "Key HP",       "Key HP",  Law::frequency, 20.0, 2000.0,  0, "dynOn",     Press::toggleSwitch, {} },
        { "dynKeyHighCut",    "Key LP",       "Key LP",  Law::frequency, 1000.0, 20000.0, 0, "dynOn",   Press::toggleSwitch, {} },
        { "dynDetector",      "Detector",     "Detect",  Law::shape,    0.0,   0.0,     5, "dynOn",     Press::toggleShape,  "rms" },
    } };

    /*  A PAGE'S CONTROLS by its kind: the EQ's sixteen or the dynamics'
        fourteen; none for a page whose controls are the show's (sends, pans,
        plugins, a take). `pageControl` is null past the end. */
    int pageControlCount (Page page) noexcept;
    const EqControl* pageControl (Page page, int index) noexcept;

    /*  THE DYNAMICS ON A SURFACE'S ROTARIES, THE COMPRESSOR ON ONE HALF AND
        THE GATE ON THE OTHER (namespace draft 169.7, BSV; the author,
        2026-12-19: "can we make the Dyn rotary layout in two banks compressor
        on one and gate on the other. Right now gate is spanning both."). Eight
        knobs each: the compressor's six and the detector, the gate's five and
        the key filter - the three the two share placed by the implementer,
        each where the other half's empty knob is not. Each slot an index of
        `dynControls`, -1 for a knob left empty. On a Mackie's eight, the
        compressor's page and the gate's. The Stream Deck+'s dials keep their
        own four pages (`deckDynPages`). */
    inline constexpr int dynKnobSlots = 16;

    inline constexpr std::array<int, dynKnobSlots> dynKnobs { {
        0, 1, 2, 3, 4, 5, -1, 13,       // threshold, ratio, attack, release, knee, make-up, -, detector
        6, 7, 8, 9, 10, -1, 11, 12,     // the gate's threshold, range, attack, hold, release, -, key HP, key LP
    } };

    /*  A ROTARY SLOT'S CONTROL on an EQ or dynamics page, by its place from
        the first knob of the page's first page: an index of the page's
        controls, or -1 for a knob left empty or past the end. `knobSlotCount`
        is how many slots the kind spreads over. */
    int knobSlotCount (Page page) noexcept;
    int knobControl (Page page, int slot) noexcept;

    /*  THE STREAM DECK+'S EQ, A BAND A PAGE (the author, 2026-10-22: "On the
        Streamdeck+ EQ layout, I would have 5 pages, one with the Low cut left
        and the high cut right. Then the first band which has 4 parameters,
        then the second band and so on, not mixing bands across pages."): four
        dials a page, each slot the index of an `eqControls` entry, or -1 for a
        dial left empty. A band's frequency, gain and width sit on the same
        dials on every page; a band with no shape leaves the first one empty. */
    inline constexpr int deckEqPageCount = 5;
    inline constexpr int deckEqDials = 4;

    inline constexpr std::array<std::array<int, deckEqDials>, deckEqPageCount> deckEqPages { {
        { 0, -1, -1, 15 },          // the high-pass on the left, the low-pass on the right
        { 1, 2, 3, 4 },             // band one: shape, frequency, gain, width
        { -1, 5, 6, 7 },            // band two
        { -1, 8, 9, 10 },           // band three
        { 11, 12, 13, 14 },         // band four
    } };

    /*  THE STREAM DECK+'S DYNAMICS, FOUR PAGES (namespace draft §141, BIA, BIG
        - the layout mine): the compressor's four that move most, then its knee
        and make-up beside the key filter, then the gate's four, then the gate's
        release and the detector. Each slot an index of `dynControls`, -1 for a
        dial left empty. A press on a threshold takes its half in and out, on a
        key cut the whole stage, on the detector peak or RMS. */
    inline constexpr int deckDynPageCount = 4;

    inline constexpr std::array<std::array<int, deckEqDials>, deckDynPageCount> deckDynPages { {
        { 0, 1, 2, 3 },             // threshold, ratio, attack, release
        { 4, 5, 11, 12 },           // knee, make-up, the key's high-pass and low-pass
        { 6, 7, 8, 9 },             // the gate's threshold, range, attack, hold
        { 10, 13, -1, -1 },         // the gate's release, the detector
    } };

    /** How many pages `controls` need on `rotaries` rotaries: one at least. */
    int pageCount (int controls, int rotaries) noexcept;

    /*  A NUMBER TURNED `steps` DETENTS by its law (SurfaceProfile.h's `page`
        numbers), kept within the range and rounded to what a hand can tell
        apart - a tenth of a hertz under a kilohertz and a hertz above, a
        tenth of a decibel, a hundredth of a width. A level turned up from
        silence starts where the fader's travel does. `fader` is the law a
        level moves along. */
    double turned (Law law, double value, int steps, double minimum, double maximum,
                   FaderLaw fader) noexcept;

    /** A shape turned: clockwise is the shelf, anticlockwise the peak. */
    std::string_view turnedShape (std::string_view current, int steps, std::string_view shelf) noexcept;

    /** A shape pressed: the peak becomes the shelf and anything else the peak. */
    std::string_view pressedShape (std::string_view current, std::string_view shelf) noexcept;

    /*  WHERE A CONTROL'S RING STANDS: a value and a fill. On a D700 the value
        is 0..127 and the fill is the MIDI channel it is sent on - 1 from the
        centre, 2 from the left (control guide §4.3); on an MCU it is one of
        eleven positions and Mackie's own mode - 1 boost/cut, 2 wrap. A gain
        fills from the centre and everything else from the left. A shape is
        empty as a peak and full as a shelf. */
    struct Ring
    {
        int value = 0;
        int mode = 2;

        bool operator== (const Ring&) const = default;
    };

    Ring d700RingFor (Law law, double value, double minimum, double maximum, FaderLaw fader) noexcept;
    Ring mcuRingFor (Law law, double value, double minimum, double maximum, FaderLaw fader) noexcept;

    /*  A PLUGIN'S PARAMETER ON THE FX PAGE (2026-09-26), normalised 0..1 as
        the plugin takes it. A stepped one (`parameterSteps` two or more) moves
        one step a detent, a continuous one `pageParameterTravelPerDetent` of
        its travel; within 0..1, unrounded - the plugin's own text says what
        it is, and a 128th is exact in binary. Its ring fills
        from the centre when its middle is its rest (`bipolar`, the catalogue's
        guess) and from the left otherwise. */
    double turnedParameter (double value, int steps, int parameterSteps) noexcept;
    Ring d700ParameterRing (double value, bool bipolar) noexcept;
    Ring mcuParameterRing (double value, bool bipolar) noexcept;

    /*  THE MASTER DIAL (author, 2026-09-26): whichever number was last
        clicked or touched in the window's inspector or foot panel, turned by
        the law its own row implies - the parameter table's type, unit and
        range, and nothing named. A frequency in ratios, a level along the
        fader, a gain in half decibels, a width in ratios, a time in tenths
        of a second (whole seconds past ten), a speed a semitone a detent
        (namespace draft §22.7), a whole number by one. So a row added to the
        table tomorrow turns sensibly with no line written here. */
    struct DialRange
    {
        bool integer = false;
        bool hasMinimum = false;
        double minimum = 0.0;
        bool hasMaximum = false;
        double maximum = 0.0;
        std::string_view unit;
    };

    /** A number turned `steps` detents of the dial, kept in its range. */
    double dialTurned (const DialRange& range, double value, int steps, FaderLaw fader) noexcept;

    /*  THE LOOP PAGE (Phase 9c, stage 9c.5, namespace draft §19.7; decision
        CD): the aimed mic cue's take on the first four rotaries - its in, its
        out, a third that slides both by the same amount and keeps the length,
        and the cue's level. The points are the take's door, not the show's,
        so the page writes them under the lock as it writes anything. */
    enum class LoopControl { in, out, slide, level };

    inline constexpr int loopControlCount = 4;

    struct LoopControlText
    {
        std::string_view label;       // at most twelve characters, a D700's first row
        std::string_view shortLabel;  // at most seven, an MCU scribble strip
    };

    inline constexpr std::array<LoopControlText, loopControlCount> loopControls { {
        { "Loop in",  "In" },
        { "Loop out", "Out" },
        { "Slide",    "Slide" },
        { "Level",    "Level" },
    } };

    /*  A LOOP POINT TURNED `steps` detents (SurfaceProfile.h's `loop`
        numbers): ten milliseconds a detent, fifty while the hand spins;
        rounded to the millisecond and never below nought. Where it may go
        in the take is the take's door's to say. */
    double loopPointTurned (double seconds, int steps) noexcept;

    /*  SECONDS TO THE MILLISECOND, digit by digit so no locale can move the
        point: "1.250 s"; `compact` drops the space for an MCU: "1.250s". */
    void secondsText (double seconds, bool compact, std::string& out);

    /** Where a time stands in a take, as a ring filled from the left: empty at nought. */
    Ring d700PositionRing (double seconds, double length) noexcept;
    Ring mcuPositionRing (double seconds, double length) noexcept;

    /** A shape's ring, which reads a word rather than a number. */
    Ring d700ShapeRing (std::string_view shape) noexcept;
    Ring mcuShapeRing (std::string_view shape) noexcept;

    /*  WHAT A CONTROL'S SCREEN SAYS ITS VALUE IS, written digit by digit so no
        locale can move the point: "80.0 Hz", "125 Hz", "2.00 kHz", "12.5 kHz";
        "+3.5 dB", "-inf dB"; "Q 0.70". `compact` drops the space before a unit
        for an MCU's seven characters. */
    void valueText (Law law, double value, bool compact, std::string& out);

    /** A shape as a screen says it: "Peak", "Lo shelf", "Hi shelf". */
    std::string_view shapeText (std::string_view shape, bool compact) noexcept;

    /*  WHETHER A PAGE BUTTON IS LIT THIS TICK: steadily with one page of its
        kind, and with more, `index + 1` blinks at the start of every cycle
        (SurfaceProfile.h's `pageBlink` numbers). */
    bool pageButtonLit (int index, int count, std::int64_t tick) noexcept;
}

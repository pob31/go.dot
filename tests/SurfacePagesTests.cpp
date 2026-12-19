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

/*  A SURFACE'S EQ AND SEND PAGES, AS NUMBERS AND WORDS (author, 2026-09-25):
    the map, the laws a detent moves by, what a screen says and where a ring
    stands - pure, so pinned here without a surface or a tree. The bridge's
    own cases, bytes in and bytes out, are in SurfaceBridgeTests.cpp. */

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/document/Schema.h>
#include <wfg/engine/json/JsonValue.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/surface/FaderCurve.h>
#include <wfg/engine/surface/SurfacePages.h>
#include <wfg/engine/surface/SurfaceProfile.h>

#include <clocale>
#include <cmath>
#include <fstream>
#include <iterator>
#include <set>
#include <string>
#include <string_view>
#include <vector>

using namespace wfg;

namespace
{
    bool near (double a, double b, double within = 1.0e-9) { return std::abs (a - b) < within; }

    std::string text (surface::Law law, double value, bool compact = false)
    {
        std::string out;
        surface::valueText (law, value, compact, out);
        return out;
    }

    const doc::AttributeRow* soundRow (std::string_view name)
    {
        for (const auto* row : doc::Schema::rowsForOwner ("sound"))
            if (row->name == name)
                return row;

        return nullptr;
    }
}

//==============================================================================
TEST_CASE ("surface pages: the EQ map is the author's, and every row in it is the table's")
{
    using surface::eqControls;

    /*  "1.1 High Pass frequency ... 2.8 Low Pass frequency": the high-pass
        first, the low-pass last, band one's shape, frequency, gain, width
        before band two's frequency, gain, width - then band three's, band
        four's shape, frequency, gain, width. */
    const std::string_view expected[] = { "eqHpfFreq", "eqB1Shape", "eqB1Freq", "eqB1Gain", "eqB1Q",
                                          "eqB2Freq",  "eqB2Gain",  "eqB2Q",
                                          "eqB3Freq",  "eqB3Gain",  "eqB3Q",
                                          "eqB4Shape", "eqB4Freq",  "eqB4Gain", "eqB4Q",   "eqLpfFreq" };

    REQUIRE (eqControls.size() == std::size (expected));

    for (std::size_t i = 0; i < eqControls.size(); ++i)
    {
        const auto& control = eqControls[i];
        INFO ("control " << i << ", " << std::string (control.row));

        CHECK (control.row == expected[i]);
        CHECK (control.label.size() <= 12u);
        CHECK (control.shortLabel.size() <= 7u);

        //  THE TABLE'S RANGES, so a page never writes what the document refuses.
        const auto* row = soundRow (control.row);
        REQUIRE (row != nullptr);

        if (control.law != surface::Law::shape)
        {
            REQUIRE (row->hasMin);
            REQUIRE (row->hasMax);
            CHECK (near (control.minimum, row->minimum));
            CHECK (near (control.maximum, row->maximum));
        }

        //  And the switch it answers to is a flag of the table.
        const auto* switchRow = soundRow (control.switchRow);
        REQUIRE (switchRow != nullptr);
        CHECK (switchRow->type == doc::ValueType::boolean);
    }

    /*  A PRESS SWITCHES the filters on their frequency, each band on its gain
        ("press to toggle on or off"), and a shape between peak and shelf. */
    std::set<std::string_view> switched;

    for (const auto& control : eqControls)
        if (control.press == surface::Press::toggleSwitch)
            switched.insert (control.row);

    CHECK (switched == std::set<std::string_view> { "eqHpfFreq", "eqB1Gain", "eqB2Gain", "eqB3Gain",
                                                    "eqB4Gain", "eqLpfFreq" });

    CHECK (eqControls[1].press == surface::Press::toggleShape);
    CHECK (eqControls[1].shelf == "lowShelf");
    CHECK (eqControls[11].press == surface::Press::toggleShape);
    CHECK (eqControls[11].shelf == "highShelf");

    //  Each wears its band's colour: the high-pass, the four bands, the low-pass.
    CHECK (eqControls.front().colour == 0);
    CHECK (eqControls[3].colour == 1);
    CHECK (eqControls[9].colour == 3);
    CHECK (eqControls.back().colour == 5);
}

TEST_CASE ("surface pages: the Stream Deck+'s EQ pages hold every control once, never two bands on a page")
{
    std::vector<int> seen (surface::eqControlCount, 0);

    for (std::size_t page = 0; page < surface::deckEqPages.size(); ++page)
    {
        int colour = -1;

        for (const auto index : surface::deckEqPages[page])
        {
            if (index < 0)
                continue;

            REQUIRE (index < surface::eqControlCount);
            ++seen[static_cast<std::size_t> (index)];

            //  The cuts share their page; every other page is one band's.
            const auto bandColour = surface::eqControls[static_cast<std::size_t> (index)].colour;

            if (page > 0)
            {
                CAPTURE (page);
                CHECK ((colour < 0 || colour == bandColour));
                colour = bandColour;
            }
        }
    }

    for (const auto count : seen)
        CHECK (count == 1);

    CHECK (surface::deckEqPages[0][0] == 0);
    CHECK (surface::deckEqPages[0][3] == surface::eqControlCount - 1);
}

TEST_CASE ("surface pages: sixteen rotaries show the EQ at once, eight in two pages")
{
    CHECK (surface::pageCount (surface::eqControlCount, 16) == 1);
    CHECK (surface::pageCount (surface::eqControlCount, 8) == 2);
    CHECK (surface::pageCount (surface::eqControlCount, 12) == 2);
    CHECK (surface::pageCount (3, 8) == 1);
    CHECK (surface::pageCount (17, 16) == 2);

    //  Never nought: a page with nothing on it is still one page.
    CHECK (surface::pageCount (0, 8) == 1);
    CHECK (surface::pageCount (5, 0) == 1);
}

TEST_CASE ("surface pages: a detent moves each control by its law, within its range")
{
    using surface::Law;
    const auto law = surface::FaderLaw::d700;

    SUBCASE ("a frequency, a sixteenth of an octave a detent")
    {
        CHECK (near (surface::turned (Law::frequency, 100.0, 16, 20.0, 20000.0, law), 200.0));
        CHECK (near (surface::turned (Law::frequency, 100.0, 2, 20.0, 20000.0, law), 109.1));
        CHECK (near (surface::turned (Law::frequency, 2000.0, -16, 20.0, 20000.0, law), 1000.0));

        //  Rounded to the hertz above a kilohertz.
        CHECK (near (surface::turned (Law::frequency, 2000.0, 1, 20.0, 20000.0, law), 2089.0));

        //  Held at its ends.
        CHECK (near (surface::turned (Law::frequency, 20.0, -3, 20.0, 20000.0, law), 20.0));
        CHECK (near (surface::turned (Law::frequency, 1900.0, 40, 20.0, 2000.0, law), 2000.0));
    }

    SUBCASE ("a gain, half a decibel a detent")
    {
        CHECK (near (surface::turned (Law::gain, 0.0, 1, -24.0, 24.0, law), 0.5));
        CHECK (near (surface::turned (Law::gain, 0.0, -3, -24.0, 24.0, law), -1.5));
        CHECK (near (surface::turned (Law::gain, 23.8, 2, -24.0, 24.0, law), 24.0));
    }

    SUBCASE ("a width, an eighth of a doubling a detent")
    {
        CHECK (near (surface::turned (Law::width, 0.7, 8, 0.1, 10.0, law), 1.4));
        CHECK (near (surface::turned (Law::width, 0.7, -8, 0.1, 10.0, law), 0.35));
        CHECK (near (surface::turned (Law::width, 0.1, -1, 0.1, 10.0, law), 0.1));
    }

    SUBCASE ("a send's level, along the fader's travel")
    {
        //  From silence, the first step of the travel; back down, silence.
        const auto first = surface::turned (Law::level, -120.0, 1, -120.0, 12.0, law);
        CHECK (first > -120.0);
        CHECK (near (surface::turned (Law::level, first, -1, -120.0, 12.0, law), -120.0));

        //  Near nought a detent is a small step, as a fader's is.
        const auto up = surface::turned (Law::level, 0.0, 1, -120.0, 12.0, law);
        CHECK (up > 0.0);
        CHECK (up < 0.5);
    }

    SUBCASE ("a shape: clockwise the shelf, anticlockwise the peak, and a press between them")
    {
        CHECK (surface::turnedShape ("peak", 1, "lowShelf") == "lowShelf");
        CHECK (surface::turnedShape ("lowShelf", -2, "lowShelf") == "peak");
        CHECK (surface::turnedShape ("lowShelf", 0, "lowShelf") == "lowShelf");
        CHECK (surface::pressedShape ("peak", "highShelf") == "highShelf");
        CHECK (surface::pressedShape ("highShelf", "highShelf") == "peak");
    }
}

TEST_CASE ("surface pages: what a screen says a value is, in every locale")
{
    using surface::Law;

    /*  WRITTEN DIGIT BY DIGIT: under a locale whose point is a comma, a
        screen still reads "2.00 kHz". */
    const auto* before = std::setlocale (LC_NUMERIC, nullptr);
    const std::string restore = before != nullptr ? before : "C";

    for (const char* locale : { "C", "fr_FR.UTF-8", "French_France.1252" })
    {
        if (std::setlocale (LC_NUMERIC, locale) == nullptr)
            continue;

        INFO ("locale " << locale);

        CHECK (text (Law::frequency, 80.0) == "80 Hz");
        CHECK (text (Law::frequency, 20.9) == "20.9 Hz");
        CHECK (text (Law::frequency, 125.0) == "125 Hz");
        CHECK (text (Law::frequency, 2000.0) == "2.00 kHz");
        CHECK (text (Law::frequency, 12500.0) == "12.5 kHz");
        CHECK (text (Law::frequency, 2000.0, true) == "2.00kHz");

        CHECK (text (Law::gain, 3.5) == "+3.5 dB");
        CHECK (text (Law::gain, -12.0) == "-12.0 dB");
        CHECK (text (Law::gain, 0.0) == "0.0 dB");
        CHECK (text (Law::gain, 3.5, true) == "+3.5dB");

        CHECK (text (Law::width, 0.7) == "Q 0.70");
        CHECK (text (Law::width, 10.0) == "Q 10.0");

        CHECK (text (Law::level, -6.0) == "-6.0 dB");
        CHECK (text (Law::level, -120.0) == "-inf dB");
        CHECK (text (Law::level, -120.0, true) == "-inf");

        //  A lean in percent, which side first; a width in percent (§113).
        CHECK (text (Law::pan, 0.0) == "C");
        CHECK (text (Law::pan, -0.3) == "L 30");
        CHECK (text (Law::pan, 1.0) == "R 100");
        CHECK (text (Law::pan, 0.25, true) == "R25");
        CHECK (text (Law::stereoWidth, 1.0) == "100 %");
        CHECK (text (Law::stereoWidth, 0.5, true) == "50%");
    }

    std::setlocale (LC_NUMERIC, restore.c_str());

    CHECK (surface::shapeText ("peak", false) == "Peak");
    CHECK (surface::shapeText ("lowShelf", false) == "Lo shelf");
    CHECK (surface::shapeText ("highShelf", true) == "HiShelf");

    //  Every label and every text fits its field.
    for (const auto& control : surface::eqControls)
        CHECK (control.label.size() + std::string (" off").size() <= 12u);
}

TEST_CASE ("surface pages: a ring stands at its value - a gain from the centre, the rest from the left")
{
    using surface::Law;
    const auto law = surface::FaderLaw::d700;

    //  A gain of nought is the middle of a ring that fills from the centre.
    CHECK (surface::d700RingFor (Law::gain, 0.0, -24.0, 24.0, law) == surface::Ring { 64, 1 });
    CHECK (surface::d700RingFor (Law::gain, 24.0, -24.0, 24.0, law) == surface::Ring { 127, 1 });
    CHECK (surface::mcuRingFor (Law::gain, 0.0, -24.0, 24.0, law) == surface::Ring { 6, 1 });

    //  A frequency evenly in octaves: a kilohertz is 0.566 of the way from 20 to 20000.
    const auto kilohertz = surface::d700RingFor (Law::frequency, 1000.0, 20.0, 20000.0, law);
    CHECK (kilohertz.mode == 2);
    CHECK (kilohertz.value == 1 + static_cast<int> (std::lround (std::log (50.0) / std::log (1000.0) * 126.0)));

    //  The bottom of a frequency's range is not silence: one step stays lit.
    CHECK (surface::d700RingFor (Law::frequency, 20.0, 20.0, 20000.0, law) == surface::Ring { 1, 2 });

    //  A send at silence is an empty ring; at the fader's top, a full one.
    CHECK (surface::d700RingFor (Law::level, -120.0, -120.0, 12.0, law) == surface::Ring { 0, 2 });
    CHECK (surface::d700RingFor (Law::level, 12.0, -120.0, 12.0, law).value == 127);

    //  A lean from the centre - hard left empty, the centre the middle; a width from the left, full as the file is (§113).
    CHECK (surface::d700RingFor (Law::pan, 0.0, -1.0, 1.0, law) == surface::Ring { 64, 1 });
    CHECK (surface::d700RingFor (Law::pan, -1.0, -1.0, 1.0, law) == surface::Ring { 0, 1 });
    CHECK (surface::mcuRingFor (Law::pan, 1.0, -1.0, 1.0, law) == surface::Ring { 11, 1 });
    CHECK (surface::d700RingFor (Law::stereoWidth, 1.0, 0.0, 1.0, law) == surface::Ring { 127, 2 });
    CHECK (surface::d700RingFor (Law::stereoWidth, 0.0, 0.0, 1.0, law) == surface::Ring { 0, 2 });

    //  And they turn two hundredths a detent, held at their ends.
    CHECK (surface::turned (Law::pan, 0.0, 3, -1.0, 1.0, law) == doctest::Approx (0.06));
    CHECK (surface::turned (Law::pan, 0.99, 3, -1.0, 1.0, law) == doctest::Approx (1.0));
    CHECK (surface::turned (Law::stereoWidth, 1.0, -5, 0.0, 1.0, law) == doctest::Approx (0.9));
    CHECK (surface::turned (Law::stereoWidth, 0.01, -5, 0.0, 1.0, law) == doctest::Approx (0.0));

    //  A shape: empty as a peak, full as a shelf.
    CHECK (surface::d700ShapeRing ("peak") == surface::Ring { 0, 2 });
    CHECK (surface::d700ShapeRing ("lowShelf") == surface::Ring { 127, 2 });
}

TEST_CASE ("surface pages: a page button blinks its page's number every second and a half")
{
    //  One page of its kind: lit steadily.
    for (std::int64_t tick = 0; tick < surface::pageBlinkCycleTicks; ++tick)
        CHECK (surface::pageButtonLit (0, 1, tick));

    /*  With more, page n blinks n times at the start of each cycle: count the
        dark-to-lit edges in one cycle. */
    const auto blinksOf = [] (int index, int count)
    {
        auto edges = 0;
        auto was = false;

        for (std::int64_t tick = 0; tick < surface::pageBlinkCycleTicks; ++tick)
        {
            const auto lit = surface::pageButtonLit (index, count, tick);
            edges += lit && ! was ? 1 : 0;
            was = lit;
        }

        return edges;
    };

    CHECK (blinksOf (0, 2) == 1);
    CHECK (blinksOf (1, 2) == 2);
    CHECK (blinksOf (2, 3) == 3);

    //  And the cycle is a second and a half, and repeats.
    CHECK (surface::pageBlinkCycleTicks == 75);
    CHECK (surface::pageButtonLit (1, 2, 0) == surface::pageButtonLit (1, 2, 75));
    CHECK_FALSE (surface::pageButtonLit (1, 2, 60));
}

TEST_CASE ("pages: a plugin parameter turns along its travel, a step at a time when it has steps, its ring from the centre when bipolar")
{
    //  Continuous: a hundred-and-twenty-eighth a detent, kept within 0..1.
    CHECK (surface::turnedParameter (0.5, 1, 0) == doctest::Approx (0.5 + 1.0 / 128.0));
    CHECK (surface::turnedParameter (0.5, -4, 0) == doctest::Approx (0.5 - 4.0 / 128.0));
    CHECK (surface::turnedParameter (0.999, 5, 0) == doctest::Approx (1.0));
    CHECK (surface::turnedParameter (0.001, -5, 0) == doctest::Approx (0.0));

    //  Stepped: one step a detent, landing on the steps.
    CHECK (surface::turnedParameter (0.5, 1, 3) == doctest::Approx (1.0));
    CHECK (surface::turnedParameter (0.0, 1, 5) == doctest::Approx (0.25));
    CHECK (surface::turnedParameter (0.26, -1, 5) == doctest::Approx (0.0));
    CHECK (surface::turnedParameter (1.0, 3, 2) == doctest::Approx (1.0));

    //  Rings: bipolar from the centre (fill 1), the rest from the left (fill 2).
    CHECK (surface::d700ParameterRing (0.5, true) == surface::Ring { 64, 1 });
    CHECK (surface::d700ParameterRing (0.0, false) == surface::Ring { 0, 2 });
    CHECK (surface::d700ParameterRing (1.0, false) == surface::Ring { 127, 2 });
    CHECK (surface::mcuParameterRing (0.5, true) == surface::Ring { 6, 1 });
    CHECK (surface::mcuParameterRing (1.0, false) == surface::Ring { 11, 2 });

    CHECK (surface::pageWord (surface::Page::fx) == "fx");
}

TEST_CASE ("surface pages: the master dial turns a number by what its own row says")
{
    /*  THE MASTER DIAL (author, 2026-09-26) turns whatever number was last
        clicked in the window, so its law is read off the row: type, unit and
        range. Each case here is a real row of the table, so a row whose unit
        or range changes shows up here as a law that changed with it. */
    const auto law = surface::FaderLaw::d700;

    const auto rangeOf = [] (std::string_view owner, std::string_view name)
    {
        surface::DialRange range;

        for (const auto* row : doc::Schema::rowsForOwner (owner))
            if (row->name == name)
            {
                range.integer = row->type == doc::ValueType::integer;
                range.hasMinimum = row->hasMin;
                range.minimum = row->minimum;
                range.hasMaximum = row->hasMax;
                range.maximum = row->maximum;
                range.unit = row->unit;
                return range;
            }

        FAIL ("no such row");
        return range;
    };

    const auto turned = [&] (std::string_view owner, std::string_view name, double value, int steps)
    {
        return surface::dialTurned (rangeOf (owner, name), value, steps, law);
    };

    SUBCASE ("a frequency, as a band's rotary turns it")
    {
        CHECK (near (turned ("sound", "eqB1Freq", 100.0, 16), 200.0));
        CHECK (near (turned ("sound", "eqHpfFreq", 1900.0, 40), 2000.0));
    }

    SUBCASE ("a decibel that reaches silence is a level, along the fader")
    {
        CHECK (near (turned ("sound", "level", -6.0, 1),
                     surface::turned (surface::Law::level, -6.0, 1, -120.0, 12.0, law)));
        CHECK (near (turned ("send", "level", -120.0, -1), -120.0));
    }

    SUBCASE ("a narrower decibel is a gain, half a decibel a detent")
    {
        CHECK (near (turned ("sound", "eqB2Gain", 0.0, 3), 1.5));
        CHECK (near (turned ("sound", "eqB2Gain", 23.5, 4), 24.0));
    }

    SUBCASE ("a width spans a hundredfold with no unit, and turns in ratios")
    {
        CHECK (near (turned ("sound", "eqB1Q", 0.7, 8), 1.4));
    }

    SUBCASE ("a time, a tenth of a second, and a whole one past ten")
    {
        CHECK (near (turned ("cue", "preWait", 0.0, 3), 0.3));
        CHECK (near (turned ("cue", "preWait", 0.0, -1), 0.0));
        CHECK (near (turned ("cue", "preWait", 9.9, 2), 11.0));
        CHECK (near (turned ("cue", "preWait", 11.0, -2), 9.9));
        CHECK (near (turned ("cue", "preWait", 30.0, 5), 35.0));
    }

    SUBCASE ("a speed, a semitone a detent, with nought below the grid")
    {
        //  Twelve detents are an octave, either way.
        CHECK (near (turned ("media", "rate", 1.0, 12), 2.0));
        CHECK (near (turned ("media", "rate", 1.0, -12), 0.5));
        CHECK (near (turned ("fade", "rate", 1.0, 1), 1.059));

        //  Kept to four figures, and a turn back from one still lands where it began.
        CHECK (near (turned ("media", "rate", turned ("media", "rate", 1.0, 1), -1), 1.0));

        //  Below 2^(-52/12) is nought, and up from nought is that lowest step.
        CHECK (near (turned ("media", "rate", 1.0, -52), 0.04961));
        CHECK (near (turned ("media", "rate", 0.04961, -1), 0.0));
        CHECK (near (turned ("media", "rate", 0.0, 1), 0.04961));

        /*  AND ON BELOW NOUGHT (namespace draft §41): the grid mirrored - a
            detent down from nought is the lowest step backwards, twelve more an
            octave faster backwards, and back up through nought the same way. */
        CHECK (near (turned ("media", "rate", 0.0, -1), -0.04961));
        CHECK (near (turned ("media", "rate", -1.0, -12), -2.0));
        CHECK (near (turned ("media", "rate", -1.0, 12), -0.5));
        CHECK (near (turned ("media", "rate", -0.04961, 1), 0.0));
        CHECK (near (turned ("media", "rate", 0.04961, -2), -0.04961));

        //  Typed off the grid, the first detent joins it on the side the turn goes.
        CHECK (near (turned ("media", "rate", 0.7, 1), 0.7071));
        CHECK (near (turned ("media", "rate", 0.7, -1), 0.6674));

        //  Held at twenty, and a step down from there is back on the grid.
        CHECK (near (turned ("media", "rate", 19.03, 1), 20.0));
        CHECK (near (turned ("media", "rate", 20.0, 1), 20.0));
        CHECK (near (turned ("media", "rate", 20.0, -1), 19.03));
    }

    SUBCASE ("a whole number, one a detent, held at its ends")
    {
        CHECK (near (turned ("group", "loops", 3.0, 2), 5.0));
        CHECK (near (turned ("group", "loops", 0.0, -1), 0.0));
        CHECK (near (turned ("midi", "channel", 16.0, 3), 16.0));
    }

    SUBCASE ("no detent, no move")
    {
        CHECK (near (turned ("sound", "level", -6.0, 0), -6.0));
    }
}

TEST_CASE ("surface pages: a dial turn leaves no long tail, and never stands still on a detent (§47, AAB)")
{
    /*  The author, 2026-10-09: "at times the values have a long trailing
        number". Every row a dial turns is turned two hundred detents up from
        its floor and back: each value written reads back as a short decimal,
        each detent moves it until an end holds it, and it reaches its ends. */
    const auto law = surface::FaderLaw::d700;

    const auto rangeOf = [] (std::string_view owner, std::string_view name)
    {
        surface::DialRange range;

        for (const auto* row : doc::Schema::rowsForOwner (owner))
            if (row->name == name)
            {
                range.integer = row->type == doc::ValueType::integer;
                range.hasMinimum = row->hasMin;
                range.minimum = row->minimum;
                range.hasMaximum = row->hasMax;
                range.maximum = row->maximum;
                range.unit = row->unit;
                return range;
            }

        FAIL ("no such row");
        return range;
    };

    //  The text the window and the log print: the shortest that reads back exactly.
    const auto decimalsOf = [] (double value)
    {
        const auto text = osc::formatDouble (value);
        const auto dot = text.find ('.');
        return dot == std::string::npos ? 0 : static_cast<int> (text.size() - dot - 1);
    };

    /*  A level stops where the D700's fader does, +7 dB, short of the row's
        +12: the dial moves along the fader (§17.18). */
    struct Swept { const char* owner; const char* name; int decimals; bool reachesTop; };

    for (const auto& row : { Swept { "sound", "level", 1, false }, Swept { "sound", "eqB1Freq", 1, true },
                             Swept { "sound", "eqB2Gain", 1, true }, Swept { "sound", "eqB1Q", 2, true },
                             Swept { "video", "opacity", 1, true }, Swept { "video", "hue", 0, true },
                             Swept { "video", "offsetX", 0, true }, Swept { "video", "gamma", 2, true },
                             Swept { "video", "contrast", 0, true }, Swept { "video", "scale", 0, true } })
    {
        CAPTURE (row.owner);
        CAPTURE (row.name);

        const auto range = rangeOf (row.owner, row.name);
        auto at = range.minimum;

        for (int detent = 0; detent < 200; ++detent)
        {
            const auto next = surface::dialTurned (range, at, 1, law);

            CAPTURE (next);
            CHECK (decimalsOf (next) <= row.decimals);

            if (row.reachesTop)
                CHECK ((next > at || near (at, range.maximum)));

            at = next;
        }

        if (row.reachesTop)
            CHECK (near (at, range.maximum));

        for (int detent = 0; detent < 200; ++detent)
        {
            const auto next = surface::dialTurned (range, at, -1, law);
            CHECK (decimalsOf (next) <= row.decimals);
            CHECK ((next < at || near (at, range.minimum)));
            at = next;
        }
    }

    //  Three tenths are "0.3", not 0.30000000000000004.
    const auto preWait = rangeOf ("cue", "preWait");
    CHECK (osc::formatDouble (surface::dialTurned (preWait, 0.0, 3, law)) == "0.3");
    CHECK (osc::formatDouble (surface::dialTurned (rangeOf ("sound", "eqB2Gain"), 0.0, -3, law)) == "-1.5");

    //  A number typed with a long tail joins the grain at the first detent, the way the turn goes.
    const auto opacity = rangeOf ("video", "opacity");
    CHECK (near (surface::dialTurned (opacity, 50.123456, 1, law), 50.9));
    CHECK (near (surface::dialTurned (opacity, 50.123456, -1, law), 49.3));
}

TEST_CASE ("surface pages: a loop point turns ten milliseconds a detent, fifty while the hand spins, and reads to the millisecond")
{
    /*  Phase 9c, stage 9c.5 (namespace draft 19.7): the Loop page's law for
        its points, its time on a screen in every locale, and where a point
        stands in its take as a ring. */
    CHECK (surface::loopPointTurned (1.0, 1) == doctest::Approx (1.01));
    CHECK (surface::loopPointTurned (1.0, -3) == doctest::Approx (0.97));
    CHECK (surface::loopPointTurned (1.0, 5) == doctest::Approx (1.25));        // spun: fifty a detent
    CHECK (surface::loopPointTurned (0.02, -4) == doctest::Approx (0.0));       // never below nought
    CHECK (surface::loopPointTurned (0.1234, 0) == doctest::Approx (0.123));    // to the millisecond

    std::string text;
    surface::secondsText (1.25, false, text);
    CHECK (text == "1.250 s");

    text.clear();
    surface::secondsText (0.0504, true, text);
    CHECK (text == "0.050s");

    text.clear();
    surface::secondsText (61.0, false, text);
    CHECK (text == "61.000 s");

    CHECK (surface::d700PositionRing (0.0, 4.0) == surface::Ring { 0, 2 });
    CHECK (surface::d700PositionRing (1.0, 4.0) == surface::Ring { 32, 2 });
    CHECK (surface::d700PositionRing (4.0, 4.0) == surface::Ring { 127, 2 });
    CHECK (surface::d700PositionRing (1.0, 0.0) == surface::Ring { 0, 2 });     // no take: an empty ring
    CHECK (surface::mcuPositionRing (4.0, 4.0) == surface::Ring { 11, 2 });

    CHECK (surface::pageWord (surface::Page::loop) == "loop");
    CHECK (surface::loopControls[0].label.size() <= 12u);
    CHECK (surface::loopControls[1].shortLabel.size() <= 7u);
}

//==============================================================================
TEST_CASE ("surface pages: on a surface's rotaries the compressor has one half and the gate the other, every control once (169, BSV)")
{
    /*  The author, 2026-12-19: "can we make the Dyn rotary layout in two banks
        compressor on one and gate on the other. Right now gate is spanning
        both." Eight knobs a half: the first holds the compressor and no gate,
        the second the gate and no compressor; the key filter and the detector,
        the two halves' both, wherever there is room. */
    using surface::Page;

    CHECK (surface::knobSlotCount (Page::dyn) == 16);
    CHECK (surface::knobSlotCount (Page::eq) == 16);
    CHECK (surface::pageCount (surface::knobSlotCount (Page::dyn), 16) == 1);
    CHECK (surface::pageCount (surface::knobSlotCount (Page::dyn), 8) == 2);

    std::vector<int> seen (surface::dynControls.size(), 0);

    for (int slot = 0; slot < surface::knobSlotCount (Page::dyn); ++slot)
    {
        CAPTURE (slot);
        const auto index = surface::knobControl (Page::dyn, slot);

        if (index < 0)
            continue;

        const auto* control = surface::pageControl (Page::dyn, index);
        REQUIRE (control != nullptr);
        ++seen[static_cast<std::size_t> (index)];

        //  The compressor's switch is the compressor's half's; the gate's, the gate's.
        if (slot < 8)
            CHECK (control->switchRow != "dynGateOn");
        else
            CHECK (control->switchRow != "dynCompOn");
    }

    for (const auto count : seen)
        CHECK (count == 1);

    //  Each half begins with its threshold, a press on which takes that half in and out.
    CHECK (surface::pageControl (Page::dyn, surface::knobControl (Page::dyn, 0))->row == "dynThreshold");
    CHECK (surface::pageControl (Page::dyn, surface::knobControl (Page::dyn, 8))->row == "dynGateThreshold");

    //  The EQ's slots are its controls, in order; past the end, none.
    CHECK (surface::knobControl (Page::eq, 15) == 15);
    CHECK (surface::knobControl (Page::eq, 16) == -1);
    CHECK (surface::knobControl (Page::dyn, 16) == -1);
    CHECK (surface::knobControl (Page::send, 0) == -1);
}

TEST_CASE ("surface pages: the Dynamics map is the stage's fourteen, every row the table's, and its laws read and turn as a hand expects (§141, BIG)")
{
    using surface::dynControls;
    using surface::Law;

    REQUIRE (dynControls.size() == 14u);
    CHECK (surface::pageControlCount (surface::Page::dyn) == 14);
    CHECK (surface::pageControlCount (surface::Page::eq) == 16);
    CHECK (surface::pageControlCount (surface::Page::send) == 0);
    CHECK (surface::pageControl (surface::Page::dyn, 0)->row == "dynThreshold");
    CHECK (surface::pageControl (surface::Page::dyn, 14) == nullptr);
    CHECK (surface::pageControl (surface::Page::eq, 15)->row == "eqLpfFreq");
    CHECK (surface::pageWord (surface::Page::dyn) == "dyn");

    //  Sixteen rotaries hold it on one page; eight need two; the Stream Deck+'s four, four.
    CHECK (surface::pageCount (14, 16) == 1);
    CHECK (surface::pageCount (14, 8) == 2);

    for (const auto& control : dynControls)
    {
        INFO (std::string (control.row));
        CHECK (control.label.size() <= 12u);
        CHECK (control.shortLabel.size() <= 7u);

        const auto* row = soundRow (control.row);
        REQUIRE (row != nullptr);

        if (control.law != Law::shape)
        {
            REQUIRE (row->hasMin);
            REQUIRE (row->hasMax);
            CHECK (near (control.minimum, row->minimum));
            CHECK (near (control.maximum, row->maximum));
        }

        const auto* switchRow = soundRow (control.switchRow);
        REQUIRE (switchRow != nullptr);
        CHECK (switchRow->type == doc::ValueType::boolean);
    }

    //  The detector is a choice of two: turned or pressed, peak and rms, the table's words.
    CHECK (surface::pressedShape ("peak", "rms") == "rms");
    CHECK (surface::pressedShape ("rms", "rms") == "peak");
    CHECK (surface::turnedShape ("peak", 1, "rms") == "rms");
    CHECK (surface::shapeText ("rms", true) == "RMS");
    CHECK (surface::shapeText ("peak", false) == "Peak");

    const auto faderLaw = surface::FaderLaw::generic;

    //  A threshold: half a decibel a detent, drawn from the left, with no plus sign.
    CHECK (surface::turned (Law::decibels, -20.0, 2, -60.0, 0.0, faderLaw) == doctest::Approx (-19.0));
    CHECK (surface::turned (Law::decibels, -0.5, 4, -60.0, 0.0, faderLaw) == doctest::Approx (0.0));
    CHECK (surface::d700RingFor (Law::decibels, -60.0, -60.0, 0.0, faderLaw).mode == 2);

    std::string text;
    surface::valueText (Law::decibels, 6.0, false, text);
    CHECK (text == "6.0 dB");

    //  A time in ratios: eight detents double it, kept to a grain a hand tells apart.
    CHECK (surface::turned (Law::time, 10.0, 8, 0.05, 200.0, faderLaw) == doctest::Approx (20.0));
    CHECK (surface::turned (Law::time, 150.0, -8, 5.0, 2000.0, faderLaw) == doctest::Approx (75.0));
    CHECK (surface::turned (Law::time, 200.0, 8, 0.05, 200.0, faderLaw) == doctest::Approx (200.0));

    //  A hold from nought starts at a millisecond, and under one goes back to nought.
    CHECK (surface::turned (Law::time, 0.0, 1, 0.0, 500.0, faderLaw) == doctest::Approx (1.0));
    CHECK (surface::turned (Law::time, 1.0, -1, 0.0, 500.0, faderLaw) == doctest::Approx (0.0));
    CHECK (surface::turned (Law::time, 0.0, -3, 0.0, 500.0, faderLaw) == doctest::Approx (0.0));

    surface::valueText (Law::time, 10.0, false, text);
    CHECK (text == "10.0 ms");
    surface::valueText (Law::time, 150.0, true, text);
    CHECK (text == "150ms");
    surface::valueText (Law::time, 1200.0, false, text);
    CHECK (text == "1.20 s");
    surface::valueText (Law::time, 0.5, false, text);
    CHECK (text == "0.50 ms");

    //  A ratio in ratios: "4.0:1", then whole numbers from ten.
    CHECK (surface::turned (Law::ratio, 4.0, 8, 1.0, 100.0, faderLaw) == doctest::Approx (8.0));
    CHECK (surface::turned (Law::ratio, 1.0, -8, 1.0, 100.0, faderLaw) == doctest::Approx (1.0));
    surface::valueText (Law::ratio, 4.0, false, text);
    CHECK (text == "4.0:1");
    surface::valueText (Law::ratio, 20.0, false, text);
    CHECK (text == "20:1");
    CHECK (surface::d700RingFor (Law::ratio, 100.0, 1.0, 100.0, faderLaw).value == 127);
}

//==============================================================================
TEST_CASE ("surface pages: the remote's copy of the tables is these headers' (namespace draft §68, A.7)")
{
    /*  The Android remote draws the EQ page and its faders from
        tests/fixtures/remote/surface-tables.json, a copy it vendors. This holds
        the file to the headers, so a control, a range, a colour, a detent or
        the fader's curve changed here and not there fails here. */
    std::ifstream in (std::string (WFG_TEST_FIXTURES_DIR) + "/remote/surface-tables.json", std::ios::binary);
    REQUIRE (in.good());
    const std::string body { std::istreambuf_iterator<char> (in), std::istreambuf_iterator<char>() };

    const auto parsed = json::parse (body);
    INFO (parsed.error);
    REQUIRE (parsed.value.has_value());

    const auto lawWord = [] (surface::Law law) -> std::string
    {
        switch (law)
        {
            case surface::Law::frequency: return "frequency";
            case surface::Law::gain:      return "gain";
            case surface::Law::width:     return "width";
            case surface::Law::shape:     return "shape";
            case surface::Law::level:     return "level";
            case surface::Law::pan:       return "pan";
            case surface::Law::stereoWidth: return "stereoWidth";
            case surface::Law::decibels:  return "decibels";
            case surface::Law::time:      return "time";
            case surface::Law::ratio:     return "ratio";
        }

        return {};
    };

    const auto pressWord = [] (surface::Press press) -> std::string
    {
        switch (press)
        {
            case surface::Press::none:         return "none";
            case surface::Press::toggleSwitch: return "toggleSwitch";
            case surface::Press::toggleShape:  return "toggleShape";
        }

        return {};
    };

    //  The EQ page's controls, and the Dynamics page's (namespace draft §141, BIG), each as its list.
    const auto check = [&] (const char* listName, const auto& table)
    {
        const auto* controls = parsed.value->find (listName);
        REQUIRE (controls != nullptr);
        REQUIRE (controls->asArray().size() == table.size());

        for (std::size_t at = 0; at < table.size(); ++at)
        {
            const auto& control = table[at];
            const auto& copy = controls->asArray()[at];
            INFO ("control " << at << ": " << control.row);

            const auto word = [&copy] (const char* key) { return copy.find (key) != nullptr ? copy.find (key)->asString() : std::string {}; };
            const auto number = [&copy] (const char* key) { return copy.find (key) != nullptr ? copy.find (key)->asNumber() : -1.0e9; };

            CHECK (word ("row") == control.row);
            CHECK (word ("label") == control.label);
            CHECK (word ("short") == control.shortLabel);
            CHECK (word ("law") == lawWord (control.law));
            CHECK (near (number ("min"), control.minimum));
            CHECK (near (number ("max"), control.maximum));
            CHECK (static_cast<int> (number ("colour")) == control.colour);
            CHECK (word ("switch") == control.switchRow);
            CHECK (word ("press") == pressWord (control.press));
            CHECK (word ("shelf") == control.shelf);
        }
    };

    check ("eqControls", surface::eqControls);
    check ("dynControls", surface::dynControls);

    const auto* detent = parsed.value->find ("detent");
    REQUIRE (detent != nullptr);
    CHECK (near (detent->find ("octavesPerDetent")->asNumber(), surface::pageOctavesPerDetent));
    CHECK (near (detent->find ("gainStepDb")->asNumber(), surface::pageGainStepDb));
    CHECK (near (detent->find ("widthDoublingsPerDetent")->asNumber(), surface::pageWidthDoublingsPerDetent));
    CHECK (near (detent->find ("levelTravelPerDetent")->asNumber(), surface::pageLevelTravelPerDetent));
    CHECK (near (detent->find ("placePerDetent")->asNumber(), surface::pagePlacePerDetent));
    CHECK (near (detent->find ("timeDoublingsPerDetent")->asNumber(), surface::pageTimeDoublingsPerDetent));
    CHECK (near (detent->find ("ratioDoublingsPerDetent")->asNumber(), surface::pageRatioDoublingsPerDetent));

    const auto* fader = parsed.value->find ("fader");
    REQUIRE (fader != nullptr);
    CHECK (near (fader->find ("silenceDb")->asNumber(), surface::faderSilenceDb));
    CHECK (near (fader->find ("loudestDb")->asNumber(), surface::faderLoudestDb));

    const auto& points = fader->find ("points")->asArray();
    REQUIRE (points.size() == surface::faderCurve::points.size());

    for (std::size_t at = 0; at < points.size(); ++at)
    {
        CHECK (near (points[at].asArray()[0].asNumber(), surface::faderCurve::points[at].first));
        CHECK (near (points[at].asArray()[1].asNumber(), surface::faderCurve::points[at].second));
    }
}

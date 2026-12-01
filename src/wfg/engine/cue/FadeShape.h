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
    THE SHAPE OF A FADE (namespace draft §158; the author, 2026-12-01: "I would
    keep the option to have parametric and custom fades too", and QLab's up and
    down shapes read). How far along the way from where a value was to where
    the fade sends it, at each moment of the fade - in the value's own domain,
    decibels for a level, so a straight shape is what a hand on a fader does.

    Four shapes:

    - LINEAR: straight.
    - S-CURVE: eased out of the start and into the end - a raised cosine,
      (1 - cos pi t) / 2, QLab's own S-curve as measured (§158.5; the author's
      pick, 2026-12-01: "Raised cosine everywhere"; it was a smoothstep, at
      most a hundredth of the way from this).
    - PARAMETRIC: QLab's parametric curve, as measured (§158.5): a value
      going UP is 1 - (1 - sin(pi t / 2))^a, where a is the intensity to the
      power 1.06 - one a quarter sine, higher quicker at first and flatter at
      the end, lower the other way - and a value going DOWN follows the same
      curve turned round, (1 - cos(pi t / 2))^a, flatter at first, as QLab's
      own help says ("Higher numbers cause the upfade to have a steeper
      beginning and a flatter ending, and the downfade to have a flatter
      beginning and a steeper ending").
    - CUSTOM: drawn, as (time, how far) pairs, both fractions of the fade -
      straight between them, and always from nought at the start to the whole
      way at the end, whatever is drawn there, so a fade never jumps at either
      end. QLab's linear shape with points added is this (§158.5). Unlike the
      dB drawing (`fade/points`), it says nothing of levels: the same shape
      moves a level, a send, an EQ number or a picture's opacity, whatever
      they start and end at.

    And two of them per fade: what RISES follows one, what FALLS the other -
    the same unless somebody said otherwise, as QLab's up and down shapes are.
    Each value a fade moves takes the one of its own direction.

    AND THE LAW THEY ARE STRAIGHT IN, for a level (§158; the author's pick,
    2026-12-01: "QLab's law as a per-fade option"), QLab's three Audio
    Domains, measured (§158.5): DECIBELS, Go.dot's - what a hand on a fader
    does - and QLab's Decibel; SLIDER, QLab's default, straight in the gain to
    the power 0.3638, a console's taper: halfway through a straight fade from
    -10 to -40 dB it is at -20.6 dB where decibels are at -25; GAIN, QLab's
    Linear, straight in the gain itself (-15.7 dB there). It applies to what
    a fade moves as a level - the level itself, a DCA's or an aux's, a send -
    and nothing else.

    No JUCE: arithmetic on numbers, shared by the Runner, the importers and
    the window that draws the shape.
*/

#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::cue
{
    /*  The two shapes a fade had before §158, kept for what still has only these
        two words - a transport cue's fade, a MIDI cue's fade - and as the way an
        older caller names a shape. */
    enum class FadeCurve
    {
        /** Straight in dB - what a hand on a fader does. */
        linear,

        /** Eased at both ends, for a fade that should not announce itself. */
        sCurve
    };

    /** From the document's spelling. Anything unknown reads as linear. */
    FadeCurve fadeCurveFrom (const std::string& text) noexcept;

    struct FadeShape
    {
        enum class Kind { linear, sCurve, parametric, custom };

        Kind kind = Kind::linear;
        double intensity = 1.0;                             ///< parametric: QLab's number, 0..10, 1 a quarter sine
        std::vector<std::pair<double, double>> points;      ///< custom: (time, how far), both 0..1, in time order

        FadeShape() = default;

        /*  Implicit, so that every caller that named one of the two old words
            names a shape. */
        FadeShape (FadeCurve curve) noexcept : kind (curve == FadeCurve::sCurve ? Kind::sCurve : Kind::linear) {}

        /*  HOW FAR ALONG at `progress` (0..1, clamped): nought at the start and
            one at the end, exactly, whatever the shape. `falling` is a value
            going down, which a parametric curve takes turned round. */
        double along (double progress, bool falling = false) const noexcept;

        bool operator== (const FadeShape& other) const noexcept
        {
            //  Neither less than the other: the strict build refuses == on two doubles.
            return kind == other.kind && ! (intensity < other.intensity) && ! (other.intensity < intensity)
                   && points == other.points;
        }
    };

    /*  The law a level moves straight in (above). */
    enum class FadeLaw { decibels, slider, gain };

    /** QLab's slider domain, measured (§158.5): straight in the gain to this power. */
    inline constexpr double sliderLawExponent = 0.3638;

    /** The document's word for a law: dB, slider, gain. */
    const char* fadeLawWord (FadeLaw) noexcept;

    /*  A LEVEL ALONG A FADE: `along` of the way from `fromDb` to `toDb`, in the
        law's terms, back in decibels. */
    double levelAlong (double fromDb, double toDb, double along, FadeLaw) noexcept;

    /*  WHAT RISES AND WHAT FALLS: `falling` empty is "the same as rising". */
    struct FadeShapes
    {
        FadeShape rising;
        std::optional<FadeShape> falling;
        FadeLaw law = FadeLaw::decibels;

        FadeShapes() = default;
        FadeShapes (FadeCurve curve) noexcept : rising (curve) {}
        FadeShapes (FadeShape shape) : rising (std::move (shape)) {}

        /*  The shape a value moving from `from` to `to` follows: falling's when
            it goes down and there is one, rising's otherwise. */
        const FadeShape& toward (double from, double to) const noexcept
        {
            return to < from && falling.has_value() ? *falling : rising;
        }

        /*  HOW FAR ALONG a value moving from `from` to `to` is: the shape of its
            direction, a parametric one turned round when it falls. */
        double alongFor (double from, double to, double progress) const noexcept
        {
            return toward (from, to).along (progress, to < from);
        }

        /*  A LEVEL NOW: its shape's way along, in the fade's law. */
        double levelAt (double fromDb, double toDb, double progress) const noexcept
        {
            return levelAlong (fromDb, toDb, alongFor (fromDb, toDb, progress), law);
        }

        bool operator== (const FadeShapes& other) const noexcept
        {
            return rising == other.rising && falling == other.falling && law == other.law;
        }
    };

    /** The word a shape is spelled with in the document: linear, sCurve, parametric, custom. */
    std::string fadeShapeWord (FadeShape::Kind) noexcept;

    /*  A CUSTOM SHAPE'S POINTS from the document's list - "t v t v ..." - or
        nullopt when it is not one: an odd count, a number that does not read,
        a time or a value outside 0..1, times that go back. Empty text is an
        empty list. */
    std::optional<std::vector<std::pair<double, double>>> readShapePoints (const std::string& text);

    /** The same list as the document writes it. */
    std::string shapePointsText (const std::vector<std::pair<double, double>>& points);

    /*  ONE SHAPE FROM ITS THREE ROWS: the word, the intensity and the drawing.
        A word not known is linear (as fadeCurveFrom); a custom shape whose
        drawing will not read is linear too - a fade that plays straight rather
        than one that does nothing on a show night. */
    FadeShape fadeShapeFrom (const std::string& word, double intensity, const std::string& points);

    /*  BOTH, FROM THE SIX ROWS: `fallWord` "same" or empty is no falling shape
        of its own. */
    FadeShapes fadeShapesFrom (const std::string& word, double intensity, const std::string& points,
                               const std::string& fallWord, double fallIntensity, const std::string& fallPoints,
                               const std::string& law = {});
}

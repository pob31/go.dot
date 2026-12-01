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
    - S-CURVE: eased out of the start and into the end (a smoothstep).
    - PARAMETRIC: bent one way by its intensity, -100..100 - nought straight,
      above nought quick at first (at 100 the fourth root of the time), below
      nought slow at first (at -100 its fourth power): the convention the DCA
      knob's curve already uses (§50). PROVISIONAL: QLab's parametric curve is
      to be measured (§158.5) and this one refitted to it.
    - CUSTOM: drawn, as (time, how far) pairs, both fractions of the fade -
      straight between them, and always from nought at the start to the whole
      way at the end, whatever is drawn there, so a fade never jumps at either
      end. Unlike the dB drawing (`fade/points`), it says nothing of levels:
      the same shape moves a level, a send, an EQ number or a picture's
      opacity, whatever they start and end at.

    And two of them per fade: what RISES follows one, what FALLS the other -
    the same unless somebody said otherwise, as QLab's up and down shapes are.
    Each value a fade moves takes the one of its own direction.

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
        double intensity = 0.0;                             ///< parametric: -100..100
        std::vector<std::pair<double, double>> points;      ///< custom: (time, how far), both 0..1, in time order

        FadeShape() = default;

        /*  Implicit, so that every caller that named one of the two old words
            names a shape. */
        FadeShape (FadeCurve curve) noexcept : kind (curve == FadeCurve::sCurve ? Kind::sCurve : Kind::linear) {}

        /*  HOW FAR ALONG at `progress` (0..1, clamped): nought at the start and
            one at the end, exactly, whatever the shape. */
        double along (double progress) const noexcept;

        bool operator== (const FadeShape& other) const noexcept
        {
            //  Neither less than the other: the strict build refuses == on two doubles.
            return kind == other.kind && ! (intensity < other.intensity) && ! (other.intensity < intensity)
                   && points == other.points;
        }
    };

    /*  WHAT RISES AND WHAT FALLS: `falling` empty is "the same as rising". */
    struct FadeShapes
    {
        FadeShape rising;
        std::optional<FadeShape> falling;

        FadeShapes() = default;
        FadeShapes (FadeCurve curve) noexcept : rising (curve) {}
        FadeShapes (FadeShape shape) : rising (std::move (shape)) {}

        /*  The shape a value moving from `from` to `to` follows: falling's when
            it goes down and there is one, rising's otherwise. */
        const FadeShape& toward (double from, double to) const noexcept
        {
            return to < from && falling.has_value() ? *falling : rising;
        }

        bool operator== (const FadeShapes& other) const noexcept
        {
            return rising == other.rising && falling == other.falling;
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
                               const std::string& fallWord, double fallIntensity, const std::string& fallPoints);
}

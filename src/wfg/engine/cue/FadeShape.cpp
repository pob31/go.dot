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

#include <wfg/engine/cue/FadeShape.h>

#include <wfg/engine/osc/OscValue.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <sstream>

namespace wfg::cue
{
    FadeCurve fadeCurveFrom (const std::string& text) noexcept
    {
        /*  Anything unknown is linear rather than a refusal, because this is
            read from a document the grammar has already checked - the enum is a
            closed set there - and a fade that refused to run because somebody
            hand-edited a word would be a cue that does nothing on a show night.
            Linear is the shape that surprises nobody. */
        return text == "sCurve" ? FadeCurve::sCurve : FadeCurve::linear;
    }

    double levelAlong (double fromDb, double toDb, double along, FadeLaw law) noexcept
    {
        if (law == FadeLaw::decibels)
            return fromDb + (toDb - fromDb) * along;

        /*  THE SLIDER'S, straight in the gain to the power 0.3638, or THE GAIN'S,
            straight in the gain itself - and back. Arrives exactly: a
            breakpoint at silence is silence, not a hair above. */
        if (along <= 0.0)
            return fromDb;

        if (along >= 1.0)
            return toDb;

        const auto power = law == FadeLaw::slider ? sliderLawExponent : 1.0;
        const auto f = [power] (double db) { return std::pow (10.0, power * db / 20.0); };
        const auto value = f (fromDb) + (f (toDb) - f (fromDb)) * along;
        return value > 0.0 ? 20.0 / power * std::log10 (value) : std::min (fromDb, toDb);
    }

    namespace
    {
        constexpr double pi = 3.14159265358979323846;
    }

    double FadeShape::along (double progress, bool falling) const noexcept
    {
        const auto t = std::clamp (progress, 0.0, 1.0);

        //  The ends are the ends, whatever the shape: a fade never jumps at either.
        if (t <= 0.0)
            return 0.0;

        if (t >= 1.0)
            return 1.0;

        switch (kind)
        {
            case Kind::linear:
                return t;

            /*  A RAISED COSINE, QLab's S-curve (§158.5): monotonic on [0,1] with
                no slope at either end - it leaves the start without a corner and
                arrives without one. It cannot overshoot. */
            case Kind::sCurve:
                return 0.5 - 0.5 * std::cos (pi * t);

            /*  QLAB'S PARAMETRIC CURVE (§158.5), a = intensity^1.06: up, 1 - (1 -
                sin)^a; down, the same turned round. An intensity of nought would
                be a jump at the end, which no fade here makes: it is held a
                hair above. */
            case Kind::parametric:
            {
                const auto a = std::pow (std::clamp (intensity, 0.01, 10.0), 1.06);

                return falling ? std::pow (1.0 - std::cos (pi * t / 2.0), a)
                               : 1.0 - std::pow (1.0 - std::sin (pi * t / 2.0), a);
            }

            /*  STRAIGHT BETWEEN THE POINTS DRAWN, from (0, 0) and to (1, 1)
                wherever the drawing starts and ends. */
            case Kind::custom:
            {
                double fromT = 0.0, fromV = 0.0;

                for (const auto& [pointT, pointV] : points)
                {
                    if (pointT <= 0.0)
                        continue;           // the start is nought, drawn or not

                    if (pointT >= 1.0)
                        break;              // and the end the whole way

                    if (t <= pointT)
                    {
                        const auto span = pointT - fromT;
                        return span > 0.0 ? fromV + (pointV - fromV) * (t - fromT) / span : pointV;
                    }

                    fromT = pointT;
                    fromV = pointV;
                }

                const auto span = 1.0 - fromT;
                return span > 0.0 ? fromV + (1.0 - fromV) * (t - fromT) / span : 1.0;
            }
        }

        return t;
    }

    const char* fadeLawWord (FadeLaw law) noexcept
    {
        switch (law)
        {
            case FadeLaw::decibels: return "dB";
            case FadeLaw::slider:   return "slider";
            case FadeLaw::gain:     return "gain";
        }

        return "dB";
    }

    std::string fadeShapeWord (FadeShape::Kind kind) noexcept
    {
        switch (kind)
        {
            case FadeShape::Kind::linear:     return "linear";
            case FadeShape::Kind::sCurve:     return "sCurve";
            case FadeShape::Kind::parametric: return "parametric";
            case FadeShape::Kind::custom:     return "custom";
        }

        return "linear";
    }

    std::optional<std::vector<std::pair<double, double>>> readShapePoints (const std::string& text)
    {
        std::vector<double> numbers;
        std::istringstream words (text);
        std::string word;

        while (words >> word)
        {
            const auto value = osc::parseDouble (word);

            if (! value.has_value() || ! std::isfinite (*value))
                return std::nullopt;

            numbers.push_back (*value);
        }

        if (numbers.size() % 2 != 0)
            return std::nullopt;

        std::vector<std::pair<double, double>> points;

        for (std::size_t at = 0; at + 1 < numbers.size(); at += 2)
        {
            const auto t = numbers[at];
            const auto v = numbers[at + 1];

            if (t < 0.0 || t > 1.0 || v < 0.0 || v > 1.0 || (! points.empty() && t < points.back().first))
                return std::nullopt;

            points.emplace_back (t, v);
        }

        return points;
    }

    std::string shapePointsText (const std::vector<std::pair<double, double>>& points)
    {
        std::string text;

        for (const auto& [t, v] : points)
        {
            const auto rounded = [] (double value) { return osc::formatDouble (std::round (value * 10000.0) / 10000.0); };
            text += (text.empty() ? "" : " ") + rounded (t) + " " + rounded (v);
        }

        return text;
    }

    FadeShape fadeShapeFrom (const std::string& word, double intensity, const std::string& points)
    {
        FadeShape shape;

        if (word == "sCurve")
            shape.kind = FadeShape::Kind::sCurve;
        else if (word == "parametric")
        {
            shape.kind = FadeShape::Kind::parametric;
            shape.intensity = std::isfinite (intensity) ? std::clamp (intensity, 0.0, 10.0) : 1.0;
        }
        else if (word == "custom")
        {
            if (auto read = readShapePoints (points); read.has_value())
            {
                shape.kind = FadeShape::Kind::custom;
                shape.points = std::move (*read);
            }
        }

        return shape;
    }

    FadeShapes fadeShapesFrom (const std::string& word, double intensity, const std::string& points,
                               const std::string& fallWord, double fallIntensity, const std::string& fallPoints,
                               const std::string& law)
    {
        FadeShapes shapes { fadeShapeFrom (word, intensity, points) };
        shapes.law = law == "slider" ? FadeLaw::slider : law == "gain" ? FadeLaw::gain : FadeLaw::decibels;

        if (! fallWord.empty() && fallWord != "same")
            shapes.falling = fadeShapeFrom (fallWord, fallIntensity, fallPoints);

        return shapes;
    }
}

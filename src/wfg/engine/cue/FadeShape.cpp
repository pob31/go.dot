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

    double FadeShape::along (double progress) const noexcept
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

            /*  SMOOTHSTEP, which is monotonic on [0,1] and has zero slope at both
                ends - so it leaves the start without a corner and arrives
                without one either. It cannot overshoot. */
            case Kind::sCurve:
                return t * t * (3.0 - 2.0 * t);

            /*  A POWER OF THE TIME, as the DCA knob's curve (§50): four to the
                minus intensity over a hundred, so 100 is the fourth root - quick
                at first - and -100 the fourth power - slow at first. Provisional
                until QLab's parametric curve is measured (§158.5). */
            case Kind::parametric:
            {
                const auto exponent = std::pow (4.0, -std::clamp (intensity, -100.0, 100.0) / 100.0);
                return std::pow (t, exponent);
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
            shape.intensity = std::isfinite (intensity) ? std::clamp (intensity, -100.0, 100.0) : 0.0;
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
                               const std::string& fallWord, double fallIntensity, const std::string& fallPoints)
    {
        FadeShapes shapes { fadeShapeFrom (word, intensity, points) };

        if (! fallWord.empty() && fallWord != "same")
            shapes.falling = fadeShapeFrom (fallWord, fallIntensity, fallPoints);

        return shapes;
    }
}

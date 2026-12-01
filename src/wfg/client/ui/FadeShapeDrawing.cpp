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

#include <wfg/client/ui/FadeShapeDrawing.h>

#include <wfg/client/ui/Look.h>
#include <wfg/engine/cue/FadeShape.h>

#include <algorithm>
#include <cmath>

namespace wfg::client::ui
{
    namespace
    {
        constexpr float dot = 4.0f;         // a point's radius
        constexpr float reach = 8.0f;       // how near a pointer has to be to take one
    }

    FadeShapeDrawing::FadeShapeDrawing (const model::Theme& themeToUse, bool fallingToUse)
        : theme (themeToUse), falling (fallingToUse)
    {
        setTooltip (falling ? "How far down the way it falls, at each moment: click to add a point, drag to move it, "
                              "double-click to take it off"
                            : "How far up the way it rises, at each moment: click to add a point, drag to move it, "
                              "double-click to take it off");
    }

    void FadeShapeDrawing::show (const std::string& text)
    {
        if (dragging >= 0)
            return;

        const auto read = cue::readShapePoints (text);
        auto shown = read.value_or (std::vector<std::pair<double, double>> {});

        //  The ends are the shape's, not the drawing's.
        shown.erase (std::remove_if (shown.begin(), shown.end(), [] (const auto& p) { return p.first <= 0.0 || p.first >= 1.0; }),
                     shown.end());

        if (shown != points)
        {
            points = std::move (shown);
            repaint();
        }
    }

    void FadeShapeDrawing::setLive (bool liveToUse)
    {
        if (live != liveToUse)
        {
            live = liveToUse;
            repaint();
        }
    }

    juce::Rectangle<float> FadeShapeDrawing::plot() const
    {
        return getLocalBounds().toFloat().reduced (dot + 2.0f);
    }

    juce::Point<float> FadeShapeDrawing::toScreen (double t, double v) const
    {
        const auto area = plot();
        const auto level = falling ? 1.0 - v : v;      // falling: from the top-left down
        return { area.getX() + static_cast<float> (t) * area.getWidth(),
                 area.getBottom() - static_cast<float> (level) * area.getHeight() };
    }

    std::pair<double, double> FadeShapeDrawing::fromScreen (juce::Point<float> at) const
    {
        const auto area = plot();
        const auto t = std::clamp (static_cast<double> ((at.x - area.getX()) / area.getWidth()), 0.001, 0.999);
        const auto level = std::clamp (static_cast<double> ((area.getBottom() - at.y) / area.getHeight()), 0.0, 1.0);
        return { t, falling ? 1.0 - level : level };
    }

    int FadeShapeDrawing::pointNear (juce::Point<float> at) const
    {
        for (std::size_t k = 0; k < points.size(); ++k)
            if (toScreen (points[k].first, points[k].second).getDistanceFrom (at) <= reach)
                return static_cast<int> (k);

        return -1;
    }

    void FadeShapeDrawing::paint (juce::Graphics& g)
    {
        const auto area = plot();
        const auto ink = Look::colour (theme, live ? "ink" : "ink-off");

        g.setColour (Look::colour (theme, "ground").brighter (0.06f));
        g.fillRect (getLocalBounds());
        g.setColour (ink.withAlpha (0.25f));
        g.drawRect (area, 1.0f);
        g.drawLine (area.getX(), area.getCentreY(), area.getRight(), area.getCentreY(), 0.5f);
        g.drawLine (area.getCentreX(), area.getY(), area.getCentreX(), area.getBottom(), 0.5f);

        //  The line through the points, from one end to the other.
        juce::Path line;
        line.startNewSubPath (toScreen (0.0, 0.0));

        for (const auto& [t, v] : points)
            line.lineTo (toScreen (t, v));

        line.lineTo (toScreen (1.0, 1.0));
        g.setColour (live ? Look::colour (theme, "standby") : ink);
        g.strokePath (line, juce::PathStrokeType (2.0f));

        g.setColour (ink);

        for (const auto& [t, v] : points)
            g.fillEllipse (juce::Rectangle<float> (dot * 2.0f, dot * 2.0f).withCentre (toScreen (t, v)));
    }

    void FadeShapeDrawing::mouseDown (const juce::MouseEvent& event)
    {
        if (! live)
            return;

        dragging = pointNear (event.position);

        //  A click away from every point adds one there.
        if (dragging < 0)
        {
            const auto added = fromScreen (event.position);
            points.push_back (added);
            std::sort (points.begin(), points.end());
            dragging = pointNear (toScreen (added.first, added.second));
            repaint();
        }
    }

    void FadeShapeDrawing::mouseDrag (const juce::MouseEvent& event)
    {
        if (! live || dragging < 0)
            return;

        /*  A POINT STAYS BETWEEN ITS NEIGHBOURS in time, so the order the
            drawing reads in is the order it was drawn in. */
        auto moved = fromScreen (event.position);
        const auto index = static_cast<std::size_t> (dragging);
        const auto lowest = index == 0 ? 0.001 : points[index - 1].first + 0.001;
        const auto highest = index + 1 >= points.size() ? 0.999 : points[index + 1].first - 0.001;
        moved.first = std::clamp (moved.first, lowest, std::max (lowest, highest));
        points[index] = moved;
        repaint();
    }

    void FadeShapeDrawing::mouseUp (const juce::MouseEvent&)
    {
        if (dragging >= 0)
        {
            dragging = -1;
            handBack();
        }
    }

    void FadeShapeDrawing::mouseDoubleClick (const juce::MouseEvent& event)
    {
        if (! live)
            return;

        if (const auto hit = pointNear (event.position); hit >= 0)
        {
            points.erase (points.begin() + hit);
            dragging = -1;
            repaint();
            handBack();
        }
    }

    void FadeShapeDrawing::handBack()
    {
        if (onChange)
            onChange (cue::shapePointsText (points));
    }
}

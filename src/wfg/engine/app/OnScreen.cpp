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

#include <wfg/engine/app/OnScreen.h>

#include <algorithm>
#include <limits>

namespace wfg::app
{
    namespace
    {
        bool inView (juce::Rectangle<int> window, const std::vector<juce::Rectangle<int>>& areas)
        {
            const auto strip = window.withHeight (std::min (titleStrip, window.getHeight()));
            const auto across = std::min (inViewAcross, std::max (1, window.getWidth() / 3));
            const auto down = std::min (inViewDown, std::max (1, strip.getHeight()));

            for (const auto& area : areas)
            {
                const auto seen = strip.getIntersection (area);

                if (seen.getWidth() >= across && seen.getHeight() >= down)
                    return true;
            }

            return false;
        }

        juce::Rectangle<int> nearestTo (juce::Rectangle<int> window, const std::vector<juce::Rectangle<int>>& areas)
        {
            const auto centre = window.getCentre();
            juce::Rectangle<int> best;
            auto bestDistance = std::numeric_limits<double>::max();

            for (const auto& area : areas)
            {
                if (area.isEmpty())
                    continue;

                const auto distance = centre.getDistanceFrom (area.getConstrainedPoint (centre));

                if (distance < bestDistance)
                {
                    bestDistance = distance;
                    best = area;
                }
            }

            return best;
        }
    }

    juce::Rectangle<int> intoView (juce::Rectangle<int> window,
                                   const std::vector<juce::Rectangle<int>>& areas,
                                   juce::Rectangle<int> preferred)
    {
        if (window.isEmpty() || areas.empty() || inView (window, areas))
            return window;

        const auto target = ! preferred.isEmpty() ? preferred : nearestTo (window, areas);

        if (target.isEmpty())
            return window;

        const auto width = std::min (window.getWidth(), target.getWidth());
        const auto height = std::min (window.getHeight(), target.getHeight());

        //  Kept where it was against that display if its centre is on it; centred on it otherwise.
        if (target.contains (window.getCentre()))
            return { juce::jlimit (target.getX(), target.getRight() - width, window.getX()),
                     juce::jlimit (target.getY(), target.getBottom() - height, window.getY()),
                     width, height };

        return juce::Rectangle<int> (width, height).withCentre (target.getCentre());
    }

    void bringIntoView (juce::Component& window, const juce::Component* near)
    {
        auto* peer = window.getPeer();

        if (peer == nullptr)
            return;

        std::vector<juce::Rectangle<int>> areas;

        for (const auto& display : juce::Desktop::getInstance().getDisplays().displays)
            areas.push_back (display.userBounds.getSmallestIntegerContainer());

        juce::Rectangle<int> preferred;

        if (near != nullptr && near->isOnDesktop() && near->isShowing())
            if (const auto* display = juce::Desktop::getInstance().getDisplays().getDisplayForRect (near->getScreenBounds()))
                preferred = display->userBounds.getSmallestIntegerContainer();

        //  The native frame counted: on Windows and the Mac the title bar sits above the component.
        const auto frame = peer->getFrameSizeIfPresent() ? *peer->getFrameSizeIfPresent() : juce::BorderSize<int>();
        const auto inner = window.getBounds();
        const auto outer = frame.addedTo (inner);
        const auto wanted = intoView (outer, areas, preferred);

        if (wanted != outer)
            window.setBounds (frame.subtractedFrom (wanted));
    }
}

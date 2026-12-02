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

#include <wfg/client/ui/RadiosPanelComponent.h>

#include <wfg/client/ui/Icons.h>
#include <wfg/client/ui/Look.h>

#include <algorithm>
#include <cmath>

namespace wfg::client::ui
{
    namespace
    {
        int severity (model::RadioLevel level)
        {
            switch (level)
            {
                case model::RadioLevel::ok:   return 0;
                case model::RadioLevel::low:  return 1;
                case model::RadioLevel::gone: return 2;
            }
            return 2;
        }

        //  -100 dBm and below an empty bar, -40 and above a full one: what a receiver's own meter spans.
        float rfFill (double dbm)
        {
            return static_cast<float> (std::clamp ((dbm + 100.0) / 60.0, 0.0, 1.0));
        }

        //  -60 dBFS an empty bar, 0 a full one.
        float audioFill (double dbfs)
        {
            return static_cast<float> (std::clamp ((dbfs + 60.0) / 60.0, 0.0, 1.0));
        }

        //  How full the battery is, from whatever the receiver says: per cent, else bars.
        std::optional<float> batteryFill (const model::RadioChannel& channel)
        {
            if (channel.batteryPercent)
                return static_cast<float> (std::clamp (*channel.batteryPercent / 100.0, 0.0, 1.0));
            if (channel.batteryBars && channel.batteryBarsMax > 0.0)
                return static_cast<float> (std::clamp (*channel.batteryBars / channel.batteryBarsMax, 0.0, 1.0));
            return std::nullopt;
        }
    }

    RadiosPanelComponent::RadiosPanelComponent (const model::Theme& t, Actions a, bool asStrip)
        : theme (t), actions (std::move (a)), strip (asStrip)
    {
        setRepaintsOnMouseActivity (false);
    }

    void RadiosPanelComponent::applyTheme (const model::Theme& t)
    {
        theme = t;
        repaint();
    }

    void RadiosPanelComponent::setActions (Actions a)
    {
        actions = std::move (a);
    }

    void RadiosPanelComponent::show (const std::vector<model::RadioTile>& next)
    {
        /*  The strip says the worst first (BOV); the panel keeps the model's
            order - the persistent mics, then the rest as they are watched - so
            a tile does not jump about as a battery drains. */
        auto ordered = next;
        if (strip)
            std::stable_sort (ordered.begin(), ordered.end(), [] (const model::RadioTile& a, const model::RadioTile& b)
                              { return severity (a.status.level) > severity (b.status.level); });

        const auto same = ordered.size() == tiles.size()
                            && std::equal (ordered.begin(), ordered.end(), tiles.begin(),
                                           [] (const model::RadioTile& a, const model::RadioTile& b)
                                           {
                                               return a.watched.cueId == b.watched.cueId && a.name == b.name
                                                   && a.status.word == b.status.word && a.status.reasons == b.status.reasons
                                                   && a.number == b.number
                                                   && model::batteryText (a.channel.value_or (model::RadioChannel {}))
                                                        == model::batteryText (b.channel.value_or (model::RadioChannel {}))
                                                   && model::rfText (a.channel ? a.channel->bestRf() : std::nullopt)
                                                        == model::rfText (b.channel ? b.channel->bestRf() : std::nullopt)
                                                   && (a.channel ? a.channel->audio : std::nullopt).has_value()
                                                        == (b.channel ? b.channel->audio : std::nullopt).has_value();
                                           });
        tiles = std::move (ordered);

        if (! same || ! strip)
            repaint();
    }

    int RadiosPanelComponent::unit() const
    {
        return juce::roundToInt (13.0 * theme.type);
    }

    std::vector<RadiosPanelComponent::Placed> RadiosPanelComponent::layout (int width) const
    {
        std::vector<Placed> out;
        const auto u = unit();
        const auto gap = u / 2;

        if (strip)
        {
            //  Chips along one row, onto a second only when they do not fit.
            const auto chipH = juce::roundToInt (u * 1.8);
            const auto chipW = u * 17;
            auto x = gap, y = gap / 2;

            for (std::size_t i = 0; i < tiles.size(); ++i)
            {
                if (x + chipW > width && x > gap)
                {
                    x = gap;
                    y += chipH + gap / 2;
                }

                Placed placed;
                placed.area = { x, y, chipW, chipH };
                placed.stop = placed.area.withLeft (placed.area.getRight() - chipH).reduced (chipH / 4);
                if (tiles[i].channel && tiles[i].channel->rxMute == std::optional<bool> (true)
                      && ! tiles[i].channel->rxMuteAddress.empty())
                    placed.unmute = juce::Rectangle<int> (placed.stop.getX() - u * 6, y + chipH / 2, u * 6 - u / 4, chipH / 2 - 2);
                placed.tile = i;
                out.push_back (placed);
                x += chipW + gap;
            }

            return out;
        }

        //  Tiles in rows, as many across as fit.
        const auto tileW = u * 19;
        const auto tileH = u * 8;
        const auto across = std::max (1, (width - gap) / (tileW + gap));

        for (std::size_t i = 0; i < tiles.size(); ++i)
        {
            const auto column = static_cast<int> (i) % across;
            const auto row = static_cast<int> (i) / across;

            Placed placed;
            placed.area = { gap + column * (tileW + gap), gap + row * (tileH + gap), tileW, tileH };
            placed.stop = juce::Rectangle<int> (placed.area.getRight() - u * 2, placed.area.getY() + u / 4, u * 2 - u / 4, u * 2 - u / 4);

            //  The Rx line, as paintTile lays it: under the head, the receiver's line and Tx.
            if (tiles[i].channel && tiles[i].channel->rxMute == std::optional<bool> (true)
                  && ! tiles[i].channel->rxMuteAddress.empty())
            {
                const auto rxTop = placed.area.getY() + juce::roundToInt (u * (0.35 + 1.6 + 1.1 + 1.35));
                placed.unmute = juce::Rectangle<int> (placed.area.getRight() - u * 7, rxTop + u / 8, u * 7 - u / 2,
                                                      juce::roundToInt (u * 1.35) - u / 4);
            }
            placed.tile = i;
            out.push_back (placed);
        }

        return out;
    }

    int RadiosPanelComponent::stripHeight (int width) const
    {
        if (tiles.empty())
            return 0;

        const auto placed = layout (width);
        auto bottom = 0;
        for (const auto& p : placed)
            bottom = std::max (bottom, p.area.getBottom());
        return bottom + unit() / 4;
    }

    juce::Colour RadiosPanelComponent::toneOf (model::RadioLevel level) const
    {
        switch (level)
        {
            case model::RadioLevel::ok:   return Look::colour (theme, "live");
            case model::RadioLevel::low:  return Look::colour (theme, "stopping");
            case model::RadioLevel::gone: return Look::colour (theme, "failed");
        }
        return Look::colour (theme, "failed");
    }

    void RadiosPanelComponent::paint (juce::Graphics& g)
    {
        g.fillAll (Look::colour (theme, strip ? "panel-high" : "panel"));

        if (tiles.empty())
        {
            if (! strip)
            {
                //  An idle string, where idle eyes wander (§4.7) - the author's words owed.
                g.setColour (Look::colour (theme, "ink-faint"));
                g.setFont (Look::font (theme, 13.0f));
                g.drawFittedText ("No radio mic is watched. A radio cue's GO puts its mic here, and keeps it here until "
                                  "it is stopped.", getLocalBounds().reduced (unit()), juce::Justification::centred, 3);
            }
            return;
        }

        for (const auto& placed : layout (getWidth()))
        {
            if (strip)
                paintChip (g, tiles[placed.tile], placed);
            else
                paintTile (g, tiles[placed.tile], placed);
        }
    }

    void RadiosPanelComponent::paintChip (juce::Graphics& g, const model::RadioTile& tile, const Placed& placed) const
    {
        const auto u = static_cast<float> (unit());
        const auto tone = toneOf (tile.status.level);
        auto area = placed.area.toFloat();

        g.setColour (Look::colour (theme, "panel-in"));
        g.fillRoundedRectangle (area, u * 0.3f);
        g.setColour (tone);
        g.drawRoundedRectangle (area.reduced (0.5f), u * 0.3f, tile.status.level == model::RadioLevel::ok ? 1.0f : 2.0f);

        auto inner = area.reduced (u * 0.35f, u * 0.2f);
        icons::draw (g, model::iconForLevel (tile.status.level), inner.removeFromLeft (inner.getHeight()), tone);
        inner.removeFromLeft (u * 0.3f);
        inner.removeFromRight (placed.stop.getWidth() + u * 0.2f);

        //  The name, then the word when it is not OK, then battery and RF: all written, none by colour alone.
        g.setFont (Look::font (theme, 12.0f));
        g.setColour (Look::colour (theme, "ink"));
        auto said = juce::String (tile.name);
        if (tile.status.level != model::RadioLevel::ok)
            said << "  " << tile.status.word;
        g.drawFittedText (said, inner.removeFromTop (inner.getHeight() * 0.55f).toNearestInt(), juce::Justification::centredLeft, 1);

        g.setFont (Look::font (theme, 10.5f));
        g.setColour (Look::colour (theme, "ink-dim"));
        const auto channel = tile.channel.value_or (model::RadioChannel {});
        g.drawFittedText (juce::String (model::batteryText (channel)) + "   " + juce::String (model::rfText (channel.bestRf())),
                          inner.toNearestInt(), juce::Justification::centredLeft, 1);

        if (! placed.unmute.isEmpty())
            paintUnmute (g, placed.unmute);

        //  The ×: stop watching.
        g.setColour (Look::colour (theme, hovered == static_cast<int> (placed.tile) ? "ink" : "ink-faint"));
        const auto x = placed.stop.toFloat().reduced (u * 0.15f);
        g.drawLine ({ x.getTopLeft(), x.getBottomRight() }, 1.5f);
        g.drawLine ({ x.getTopRight(), x.getBottomLeft() }, 1.5f);
    }

    void RadiosPanelComponent::paintTile (juce::Graphics& g, const model::RadioTile& tile, const Placed& placed) const
    {
        const auto u = static_cast<float> (unit());
        const auto tone = toneOf (tile.status.level);
        const auto ink = Look::colour (theme, "ink");
        const auto dim = Look::colour (theme, "ink-dim");
        const auto faint = Look::colour (theme, "ink-faint");
        auto area = placed.area.toFloat();

        g.setColour (Look::colour (theme, "panel-in"));
        g.fillRoundedRectangle (area, u * 0.4f);
        g.setColour (tone);
        g.drawRoundedRectangle (area.reduced (0.5f), u * 0.4f, tile.status.level == model::RadioLevel::ok ? 1.0f : 2.0f);

        auto inner = area.reduced (u * 0.5f, u * 0.35f);

        //  THE HEAD: the mark and its word, the number and the name, why it is watched, the ×.
        auto head = inner.removeFromTop (u * 1.6f);
        icons::draw (g, model::iconForLevel (tile.status.level), head.removeFromLeft (head.getHeight()), tone);
        head.removeFromLeft (u * 0.3f);
        head.removeFromRight (placed.stop.getWidth() + u * 0.2f);

        g.setFont (Look::font (theme, 11.0f));
        g.setColour (tone);
        const auto word = juce::String (tile.status.word);
        const auto wordWidth = static_cast<float> (juce::GlyphArrangement::getStringWidthInt (g.getCurrentFont(), word)) + u * 0.5f;
        g.drawText (word, head.removeFromLeft (wordWidth).toNearestInt(), juce::Justification::centredLeft, false);

        g.setFont (Look::font (theme, 12.5f));
        g.setColour (ink);
        const auto title = (tile.number.empty() ? juce::String() : juce::String (tile.number) + "  ") + juce::String (tile.name);
        g.drawFittedText (title, head.toNearestInt(), juce::Justification::centredLeft, 1);

        const auto x = placed.stop.toFloat().reduced (u * 0.45f);
        g.setColour (Look::colour (theme, hovered == static_cast<int> (placed.tile) ? "ink" : "ink-faint"));
        g.drawLine ({ x.getTopLeft(), x.getBottomRight() }, 1.5f);
        g.drawLine ({ x.getTopRight(), x.getBottomLeft() }, 1.5f);

        //  Which receiver and channel, and why it is watched.
        g.setFont (Look::font (theme, 10.0f));
        g.setColour (faint);
        g.drawFittedText (juce::String (tile.device) + "  \xc2\xb7  " + juce::String (model::whyText (tile.watched.why)),
                          inner.removeFromTop (u * 1.1f).toNearestInt(), juce::Justification::centredLeft, 1);

        const auto channel = tile.channel.value_or (model::RadioChannel {});
        const auto labelW = u * 2.2f;

        const auto bar = [&] (juce::Rectangle<float> where, std::optional<float> fill, juce::Colour colour)
        {
            g.setColour (Look::colour (theme, "rule"));
            g.drawRect (where, 1.0f);
            if (fill)
            {
                g.setColour (colour);
                g.fillRect (where.reduced (1.5f).withWidth ((where.getWidth() - 3.0f) * *fill));
            }
        };

        //  Tx: THE PACK - its battery as a bar and in words, MUTE when it says so.
        {
            auto line = inner.removeFromTop (u * 1.35f);
            g.setFont (Look::font (theme, 10.0f));
            g.setColour (dim);
            g.drawText ("Tx", line.removeFromLeft (labelW).toNearestInt(), juce::Justification::centredLeft, false);

            const auto fill = batteryFill (channel);
            const auto batteryLow = tile.status.level == model::RadioLevel::low
                                    && std::any_of (tile.status.reasons.begin(), tile.status.reasons.end(),
                                                    [] (const std::string& r) { return r.rfind ("Battery", 0) == 0
                                                                                     || r.find ("battery is low") != std::string::npos; });
            bar (line.removeFromLeft (u * 5.0f).reduced (0.0f, u * 0.3f), fill,
                 batteryLow ? Look::colour (theme, "stopping") : Look::colour (theme, "live"));
            line.removeFromLeft (u * 0.4f);

            g.setFont (Look::font (theme, 11.0f));
            g.setColour (ink);
            auto said = juce::String (model::batteryText (channel));
            if (channel.packOn == std::optional<bool> (false))
                said = "no pack";
            g.drawFittedText (said, line.toNearestInt(), juce::Justification::centredLeft, 1);

            //  THE PACK MUTED, in the warning's colour and in words (§4.8).
            if (channel.packMute == std::optional<bool> (true))
            {
                g.setColour (Look::colour (theme, "stopping"));
                g.drawText ("MUTE Tx", line.toNearestInt(), juce::Justification::centredRight, false);
            }
        }

        //  Rx: THE RECEIVER - each antenna a bar and its dBm, then the audio, INTERF when it says so.
        {
            auto line = inner.removeFromTop (u * 1.35f);
            g.setFont (Look::font (theme, 10.0f));
            g.setColour (dim);
            g.drawText ("Rx", line.removeFromLeft (labelW).toNearestInt(), juce::Justification::centredLeft, false);

            auto bars = line.removeFromLeft (u * 5.0f).reduced (0.0f, u * 0.3f);
            const auto antennas = std::max<std::size_t> (1, channel.rf.size());
            const auto each = (bars.getWidth() - static_cast<float> (antennas - 1) * 2.0f) / static_cast<float> (antennas);
            for (std::size_t a = 0; a < antennas; ++a)
            {
                const auto where = bars.removeFromLeft (each);
                bars.removeFromLeft (2.0f);
                const auto dbm = a < channel.rf.size() ? channel.rf[a] : std::nullopt;
                bar (where, dbm ? std::optional<float> (rfFill (*dbm)) : std::nullopt,
                     dbm && *dbm < tile.thresholds.rfDbm ? Look::colour (theme, "stopping") : Look::colour (theme, "live"));
            }
            line.removeFromLeft (u * 0.4f);

            g.setFont (Look::font (theme, 11.0f));
            g.setColour (ink);
            auto said = juce::String (model::rfText (channel.bestRf()));
            if (channel.interference == std::optional<bool> (true))
                said << "  INTERF";
            g.drawFittedText (said, line.toNearestInt(), juce::Justification::centredLeft, 1);

            //  THE RECEIVER'S OUTPUT MUTED: a button that unmutes it, or the word where the receiver cannot be set.
            if (! placed.unmute.isEmpty())
                paintUnmute (g, placed.unmute);
            else if (channel.rxMute == std::optional<bool> (true))
            {
                g.setColour (Look::colour (theme, "stopping"));
                g.drawText ("MUTE Rx", line.toNearestInt(), juce::Justification::centredRight, false);
            }
        }

        //  THE AUDIO, when the receiver meters it.
        if (channel.audio)
        {
            auto line = inner.removeFromTop (u * 1.35f);
            g.setFont (Look::font (theme, 10.0f));
            g.setColour (dim);
            g.drawText ("AF", line.removeFromLeft (labelW).toNearestInt(), juce::Justification::centredLeft, false);
            bar (line.removeFromLeft (u * 5.0f).reduced (0.0f, u * 0.3f), audioFill (*channel.audio), Look::colour (theme, "fade"));
            line.removeFromLeft (u * 0.4f);
            g.setFont (Look::font (theme, 11.0f));
            g.setColour (ink);
            g.drawFittedText (juce::String (std::to_string (std::lround (*channel.audio))) + " dBFS", line.toNearestInt(),
                              juce::Justification::centredLeft, 1);
        }
    }

    void RadiosPanelComponent::paintUnmute (juce::Graphics& g, juce::Rectangle<int> where) const
    {
        const auto tone = Look::colour (theme, "stopping");
        g.setColour (tone.withAlpha (0.25f));
        g.fillRoundedRectangle (where.toFloat(), 3.0f);
        g.setColour (tone);
        g.drawRoundedRectangle (where.toFloat().reduced (0.5f), 3.0f, 1.0f);
        g.setColour (Look::colour (theme, "ink"));
        g.setFont (Look::font (theme, 10.0f));
        g.drawFittedText ("UNMUTE Rx", where, juce::Justification::centred, 1);
    }

    void RadiosPanelComponent::mouseUp (const juce::MouseEvent& event)
    {
        for (const auto& placed : layout (getWidth()))
        {
            if (! placed.area.contains (event.getPosition()))
                continue;

            const auto& cueId = tiles[placed.tile].watched.cueId;

            if (placed.stop.contains (event.getPosition()))
            {
                if (actions.stopWatching)
                    actions.stopWatching (cueId);
            }
            else if (placed.unmute.contains (event.getPosition()))
            {
                if (actions.unmuteReceiver && tiles[placed.tile].channel)
                    actions.unmuteReceiver (tiles[placed.tile].channel->rxMuteAddress);
            }
            else if (actions.pick)
                actions.pick (cueId);

            return;
        }
    }

    void RadiosPanelComponent::mouseMove (const juce::MouseEvent& event)
    {
        auto now = -1;
        for (const auto& placed : layout (getWidth()))
            if (placed.stop.contains (event.getPosition()))
                now = static_cast<int> (placed.tile);

        if (now != hovered)
        {
            hovered = now;
            repaint();
        }
    }

    void RadiosPanelComponent::mouseExit (const juce::MouseEvent&)
    {
        if (hovered != -1)
        {
            hovered = -1;
            repaint();
        }
    }

    juce::String RadiosPanelComponent::getTooltip()
    {
        const auto at = getMouseXYRelative();

        for (const auto& placed : layout (getWidth()))
        {
            if (! placed.area.contains (at))
                continue;

            if (placed.stop.contains (at))
                return "Stop watching this mic (watch.stop). Its receiver is not touched.";

            if (placed.unmute.contains (at))
                return "Unmute the receiver's output for this mic (node.set "
                         + juce::String (tiles[placed.tile].channel->rxMuteAddress) + " false).";

            const auto& tile = tiles[placed.tile];
            auto said = juce::String (tile.name) + " - " + juce::String (tile.device) + ", "
                          + juce::String (model::whyText (tile.watched.why)) + ": " + juce::String (tile.status.word);
            for (const auto& reason : tile.status.reasons)
                said << "\n" << juce::String (reason);
            return said;
        }

        return {};
    }
}

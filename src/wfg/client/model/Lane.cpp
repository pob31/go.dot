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

#include <wfg/client/model/Lane.h>

#include <wfg/client/model/TimeText.h>
#include <wfg/client/model/Fader.h>
#include <wfg/client/model/Text.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstddef>

namespace wfg::client::model
{
    namespace
    {
        /*  The closest two points may be in time: a millisecond. The engine's
            door refuses seconds that do not climb STRICTLY, so the window keeps
            them apart rather than finding out afterwards. */
        constexpr double apart = 0.001;
    }

    std::string laneAddress (const std::string& cueId)
    {
        return "/godot/cue/" + cueId + "/levelLane";
    }

    std::string sendLaneAddress (const std::string& sendId)
    {
        return "/godot/send/" + sendId + "/levelLane";
    }

    std::vector<LanePoint> readLane (const tree::TreeSnapshot& snapshot, const std::string& cueId)
    {
        if (cueId.empty() || text (snapshot, "/godot/cue/" + cueId + "/kind") != "media")
            return {};

        return readLaneAt (snapshot, laneAddress (cueId));
    }

    std::vector<LanePoint> readLaneAt (const tree::TreeSnapshot& snapshot, const std::string& address)
    {
        std::vector<LanePoint> out;

        /*  A LIST NODE, read by its values as a fade's points are: `text`
            answers empty for one, deliberately. */
        if (const auto* node = snapshot.find (address))
        {
            const auto& values = node->values;

            //  A second AND a level, so an odd count is not a lane at all.
            if (values.size() % 2 == 0)
                for (std::size_t at = 0; at + 1 < values.size(); at += 2)
                    out.push_back ({ values[at].getFloat64(), values[at + 1].getFloat64() });
        }

        return out;
    }

    double laneLevelAt (const std::vector<LanePoint>& points, double seconds)
    {
        if (points.empty())
            return 0.0;

        if (! (seconds > points.front().seconds))
            return points.front().levelDb;

        for (std::size_t at = 1; at < points.size(); ++at)
        {
            const auto& before = points[at - 1];
            const auto& after = points[at];

            if (seconds > after.seconds)
                continue;

            const auto span = after.seconds - before.seconds;

            if (! (span > 0.0))
                return after.levelDb;

            /*  STRAIGHT IN dB, which is what the engine plays between points. */
            return before.levelDb
                     + (after.levelDb - before.levelDb) * (seconds - before.seconds) / span;
        }

        return points.back().levelDb;
    }

    namespace
    {
        /*  THE FADER'S FOUR POINTS (model/Fader.cpp), level then height, and
            the slope the curve has at each: a monotone cubic through them
            (Fritsch and Carlson's) - at an inner point the harmonic mean of
            the two lines either side, at an end that end's line - so it rises
            all the way, meets every point and turns no corner anywhere. */
        struct Knot
        {
            double db, height, slope;
        };

        constexpr double lineBelow = (0.20 - 0.00) / (-60.0 - silenceDb);
        constexpr double lineMiddle = (0.85 - 0.20) / (0.0 - -60.0);
        constexpr double lineAbove = (1.00 - 0.85) / (loudestDb - 0.0);

        constexpr std::array<Knot, 4> knots
        {{
            { silenceDb, 0.00, lineBelow },
            { -60.0,     0.20, 2.0 * lineBelow * lineMiddle / (lineBelow + lineMiddle) },
            { 0.0,       0.85, 2.0 * lineMiddle * lineAbove / (lineMiddle + lineAbove) },
            { loudestDb, 1.00, lineAbove },
        }};
    }

    double laneHeightFor (double levelDb)
    {
        const auto level = std::clamp (levelDb, silenceDb, loudestDb);

        for (std::size_t at = 1; at < knots.size(); ++at)
        {
            const auto& below = knots[at - 1];
            const auto& above = knots[at];

            if (level > above.db && at + 1 < knots.size())
                continue;

            //  Hermite's cubic over this stretch, by how far along it the level is.
            const auto span = above.db - below.db;
            const auto t = (level - below.db) / span;
            const auto t2 = t * t;
            const auto t3 = t2 * t;

            return (2.0 * t3 - 3.0 * t2 + 1.0) * below.height
                     + (t3 - 2.0 * t2 + t) * span * below.slope
                     + (-2.0 * t3 + 3.0 * t2) * above.height
                     + (t3 - t2) * span * above.slope;
        }

        return 1.0;
    }

    double laneLevelForHeight (double height)
    {
        /*  BACK FROM A HEIGHT by halving: the curve only rises, so sixty
            halvings of the throw land on the level well inside a thousandth of
            a decibel - for a hand's press or a box typed, never per pixel. */
        const auto wanted = std::clamp (height, 0.0, 1.0);
        auto low = silenceDb;
        auto high = loudestDb;

        for (int step = 0; step < 60; ++step)
        {
            const auto middle = 0.5 * (low + high);

            if (laneHeightFor (middle) < wanted)
                low = middle;
            else
                high = middle;
        }

        return 0.5 * (low + high);
    }

    std::string panLaneAddress (const std::string& sendId)
    {
        return "/godot/send/" + sendId + "/panLane";
    }

    double laneHeightOn (LaneAxis axis, double value)
    {
        if (axis.kind == LaneAxis::Kind::param)
        {
            if (! (axis.high > axis.low))
                return 0.0;

            const auto v = std::clamp (value, axis.low, axis.high);

            if (axis.frequency && axis.low > 0.0)
                return std::log (v / axis.low) / std::log (axis.high / axis.low);

            return (v - axis.low) / (axis.high - axis.low);
        }

        return axis == LaneAxis::lean ? (std::clamp (value, -1.0, 1.0) + 1.0) * 0.5 : laneHeightFor (value);
    }

    double laneValueOn (LaneAxis axis, double height)
    {
        if (axis.kind == LaneAxis::Kind::param)
        {
            const auto h = std::clamp (height, 0.0, 1.0);

            if (axis.frequency && axis.low > 0.0)
                return axis.low * std::pow (axis.high / axis.low, h);

            return axis.low + h * (axis.high - axis.low);
        }

        return axis == LaneAxis::lean ? std::clamp (height * 2.0 - 1.0, -1.0, 1.0) : laneLevelForHeight (height);
    }

    double laneRestHeight (LaneAxis axis)
    {
        return laneHeightOn (axis, axis.kind == LaneAxis::Kind::param ? axis.rest : 0.0);
    }

    double laneValueAt (const std::vector<LanePoint>& points, double seconds, const LaneAxis& axis)
    {
        if (points.empty() && axis.kind == LaneAxis::Kind::param)
            return axis.rest;

        return laneLevelAt (points, seconds);
    }

    std::string paramText (double value, const std::string& unit)
    {
        const auto fixed = [] (double v, int places)
        {
            const auto scale = std::pow (10.0, places);
            return osc::formatDouble (std::round (v * scale) / scale);
        };

        if (unit == "Hz")
            return value >= 1000.0 ? fixed (value / 1000.0, 2) + " kHz" : fixed (value, value < 100.0 ? 1 : 0) + " Hz";

        if (unit == "dB" || unit == "ms")
            return fixed (value, 1) + " " + unit;

        return fixed (value, 2) + (unit.empty() ? "" : " " + unit);
    }

    std::optional<double> paramFrom (const std::string& typed, const std::string& unit)
    {
        std::string word;

        for (const auto c : withPoint (typed))      // a comma for the point (audit 2026-12-26, B154)
            if (std::isspace (static_cast<unsigned char> (c)) == 0)
                word += static_cast<char> (std::tolower (static_cast<unsigned char> (c)));

        std::string lowered;

        for (const auto c : unit)
            lowered += static_cast<char> (std::tolower (static_cast<unsigned char> (c)));

        auto times = 1.0;

        //  Its unit after it, as the window writes it; a frequency in kilohertz too.
        if (lowered == "hz" && word.size() > 3 && word.compare (word.size() - 3, 3, "khz") == 0)
        {
            word.resize (word.size() - 3);
            times = 1000.0;
        }
        else if (! lowered.empty() && word.size() > lowered.size()
                   && word.compare (word.size() - lowered.size(), lowered.size(), lowered) == 0)
        {
            word.resize (word.size() - lowered.size());
        }
        else if (lowered == "hz" && word.size() > 1 && word.back() == 'k')
        {
            word.pop_back();
            times = 1000.0;
        }

        if (! word.empty() && word.front() == '+')
            word.erase (word.begin());

        const auto value = osc::parseDouble (word);

        if (! value.has_value())
            return std::nullopt;

        return *value * times;
    }

    std::string leanText (double lean)
    {
        const auto percent = std::lround (std::abs (std::clamp (lean, -1.0, 1.0)) * 100.0);

        if (percent == 0)
            return "C";

        return (lean < 0.0 ? "L " : "R ") + std::to_string (percent);
    }

    std::optional<double> leanFrom (const std::string& typed)
    {
        std::string word;

        for (const auto c : withPoint (typed))      // a comma for the point (audit 2026-12-26, B154)
            if (std::isspace (static_cast<unsigned char> (c)) == 0)
                word += static_cast<char> (std::tolower (static_cast<unsigned char> (c)));

        if (word == "c" || word == "centre" || word == "center")
            return 0.0;

        //  "L 30" and "R 30" as the window writes them, a share of a side in hundredths.
        if (word.size() > 1 && (word.front() == 'l' || word.front() == 'r'))
        {
            const auto share = osc::parseDouble (word.substr (1));

            if (! share.has_value() || *share < 0.0 || *share > 100.0)
                return std::nullopt;

            return (word.front() == 'l' ? -*share : *share) / 100.0;
        }

        if (! word.empty() && word.front() == '+')
            word.erase (word.begin());

        const auto lean = osc::parseDouble (word);

        if (! lean.has_value() || *lean < -1.0 || *lean > 1.0)
            return std::nullopt;

        return *lean;
    }

    std::size_t nearestLanePoint (const std::vector<LanePoint>& points, double seconds, double height,
                                  double secondsTolerance, double heightTolerance, LaneAxis axis)
    {
        auto best = static_cast<std::size_t> (-1);

        if (! (secondsTolerance > 0.0) || ! (heightTolerance > 0.0))
            return best;

        auto nearest = 2.0;

        for (std::size_t at = 0; at < points.size(); ++at)
        {
            const auto ds = std::abs (points[at].seconds - seconds);
            const auto dh = std::abs (laneHeightOn (axis, points[at].levelDb) - height);

            if (ds > secondsTolerance || dh > heightTolerance)
                continue;

            const auto apartHere = ds / secondsTolerance + dh / heightTolerance;

            if (apartHere < nearest)
            {
                nearest = apartHere;
                best = at;
            }
        }

        return best;
    }

    bool onLaneLine (const std::vector<LanePoint>& points, double seconds, double height,
                     double heightTolerance, LaneAxis axis)
    {
        return std::abs (laneHeightOn (axis, laneValueAt (points, seconds, axis)) - height) <= heightTolerance;
    }

    LanePoint dragLanePoint (const std::vector<LanePoint>& points, std::size_t at,
                             double seconds, double levelDb, double fileLength, LaneAxis axis)
    {
        if (at >= points.size())
            return {};

        auto low = 0.0;
        auto high = fileLength > 0.0 ? fileLength : seconds;

        if (at > 0)
            low = points[at - 1].seconds + apart;

        if (at + 1 < points.size())
            high = std::min (high, points[at + 1].seconds - apart);

        /*  A POINT HEMMED IN on both sides by neighbours a millisecond apart
            stays where it is rather than clamping into a range that is upside
            down, which `std::clamp` would make undefined. */
        if (high < low)
            high = low = points[at].seconds;

        LanePoint moved;
        moved.seconds = std::clamp (std::max (seconds, 0.0), low, high);
        moved.levelDb = axis.kind == LaneAxis::Kind::param ? std::clamp (levelDb, axis.low, axis.high)
                      : axis == LaneAxis::lean              ? std::clamp (levelDb, -1.0, 1.0)
                                                            : std::clamp (levelDb, silenceDb, loudestDb);

        return moved;
    }

    std::vector<LanePoint> withLanePoint (const std::vector<LanePoint>& points, std::size_t at,
                                          double seconds, double levelDb, double fileLength, LaneAxis axis)
    {
        auto out = points;

        if (at < out.size())
            out[at] = dragLanePoint (points, at, seconds, levelDb, fileLength, axis);

        return out;
    }

    std::optional<std::vector<LanePoint>> insertLanePoint (const std::vector<LanePoint>& points,
                                                           double seconds, double fileLength, const LaneAxis& axis)
    {
        if (seconds < 0.0 || (fileLength > 0.0 && seconds > fileLength))
            return std::nullopt;

        for (const auto& point : points)
            if (std::abs (point.seconds - seconds) < apart)
                return std::nullopt;

        auto out = points;

        //  ON THE LINE IT ALREADY DRAWS, so adding a point changes nothing yet.
        out.push_back ({ seconds, laneValueAt (points, seconds, axis) });

        std::stable_sort (out.begin(), out.end(),
                          [] (const LanePoint& a, const LanePoint& b) { return a.seconds < b.seconds; });

        return out;
    }

    std::vector<LanePoint> removeLanePoint (const std::vector<LanePoint>& points, std::size_t at)
    {
        auto out = points;

        if (at < out.size())
            out.erase (out.begin() + static_cast<std::ptrdiff_t> (at));

        return out;
    }

    std::string writeLane (const std::vector<LanePoint>& points)
    {
        std::string out;

        for (const auto& point : points)
        {
            if (! out.empty())
                out += ' ';

            /*  Through the OSC formatter, the one locale-proof one here: a
                French locale must not turn 4.5 into something the engine's
                parser refuses. */
            out += osc::formatDouble (std::round (point.seconds * 10000.0) / 10000.0) + " "
                     + osc::formatDouble (std::round (point.levelDb * 100.0) / 100.0);
        }

        return out;
    }

    std::string whyNotALane (const std::vector<LanePoint>& points, LaneAxis axis)
    {
        for (std::size_t at = 0; at < points.size(); ++at)
        {
            if (points[at].seconds < 0.0)
                return "a point before the file starts";

            if (at > 0 && ! (points[at].seconds > points[at - 1].seconds))
                return "two points at the same moment";

            if (axis == LaneAxis::lean && (points[at].levelDb < -1.0 || points[at].levelDb > 1.0))
                return "a lean past a side";

            if (axis.kind == LaneAxis::Kind::param && (points[at].levelDb < axis.low || points[at].levelDb > axis.high))
                return "a value outside its range";

            if (axis == LaneAxis::level && (points[at].levelDb < silenceDb || points[at].levelDb > loudestDb))
                return "a level no cue may be written at";
        }

        return {};
    }

    std::optional<double> levelFrom (const std::string& typed)
    {
        std::string word;

        for (const auto c : withPoint (typed))      // a comma for the point (audit 2026-12-26, B154)
            if (std::isspace (static_cast<unsigned char> (c)) == 0)
                word += static_cast<char> (std::tolower (static_cast<unsigned char> (c)));

        //  "dB" after the number is how the window writes one, so it is how one is typed back.
        if (word.size() > 2 && word.compare (word.size() - 2, 2, "db") == 0)
            word.resize (word.size() - 2);

        //  And "-inf" is how it writes silence (`faderText`).
        if (word == "silence" || word == "-inf")
            return silenceDb;

        if (! word.empty() && word.front() == '+')
            word.erase (word.begin());

        const auto level = osc::parseDouble (word);

        if (! level.has_value() || *level < silenceDb || *level > loudestDb)
            return std::nullopt;

        return level;
    }
}

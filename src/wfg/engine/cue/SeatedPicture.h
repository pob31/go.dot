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
    WHERE A PICTURE IS, AND WHAT IS MOVING IT, for the other machine of a pair
    (BYB, the author's, 2026-12-26: "Send the faded picture's values to the
    backup"; audit 2026-12-26, B120; namespace draft §198.14).

    A backup seated beside a running main brings each picture up from its cue,
    and a cue does not say where a fade has left it: a backdrop faded out was up
    in full on the backup, a title moved was where it is written. So the main's
    position (pair/Position.h) says each value that has been moved, by the
    number `video::Property` gives it, and each fade of a picture as far on as
    it is. Ticks are the main's, moved onto the backup's with the rest.

    std only, and `FadeShape.h`: both the Runner and the position read it.
*/

#include <wfg/engine/cue/FadeShape.h>

#include <cstdint>
#include <string>
#include <vector>

namespace wfg::cue
{
    struct SeatedPicture
    {
        struct Value
        {
            int property = 0;
            double now = 0.0;

            /*  A RAMP ALREADY PLACED - a fade-in the GO placed whole: where it
                goes and when it is there. Nought, and `now` is where it stays. */
            std::int64_t endTick = 0;
            double end = 0.0;

            /** Where it is at `tick`, `now` having been true at `from`. */
            double at (std::int64_t tick, std::int64_t from) const noexcept
            {
                if (endTick == 0 || endTick <= from)
                    return endTick == 0 ? now : end;

                if (tick >= endTick)
                    return end;

                return tick <= from ? now : now + (end - now) * static_cast<double> (tick - from) / static_cast<double> (endTick - from);
            }
        };

        std::string run;
        std::vector<Value> values;
        double speed = 1.0;                 ///< a movie's, as a fade has left it
        std::int64_t endsAtTick = -1;       ///< Esc's fade-out under way: the tick it is black

        const Value* valueOf (int property) const noexcept
        {
            for (const auto& value : values)
                if (value.property == property)
                    return &value;

            return nullptr;
        }
    };

    /*  A FADE OF A PICTURE, begun or about to: `VideoFade` as the Runner holds
        it, by numbers. */
    struct SeatedPictureFade
    {
        struct Move
        {
            int property = 0;
            double from = 0.0, to = 0.0;
        };

        std::string self, target;           ///< the fade cue's run - empty for a Doh!'s - and the picture's
        std::vector<Move> moves;
        bool movesRate = false;
        double rateFrom = 1.0, rateTo = 1.0;
        std::int64_t startTick = 0;
        int ticks = 0;
        FadeShapes shape;
        bool stopWhenDone = false;
        bool begun = false;
        bool putBack = false;
        bool reports = true;
    };
}

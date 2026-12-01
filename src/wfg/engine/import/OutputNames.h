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
    WHAT AN OUTPUT'S NAME SAYS IT IS (namespace draft §157; the author,
    2026-12-01). A QLab workspace names its cue outputs, and the names
    usually say what the rig is:

    - AFTER A PROCESSOR - WFS..., Holo..., L-ISA, Fletcher, Soundscape - the
      outputs feed a spatial processor channel by channel: DIRECT OUTS, mono,
      or a stereo direct out where a left and a right of one name make a pair.
    - A LEFT AND A RIGHT OF ONE NAME - FOH L and FOH R, Face G and Face D,
      Lointain J and Lointain C, Surround L and R - a STEREO MIX. The sides
      are read in English, French (gauche/droite, jardin/cour) and their
      neighbours (links/rechts, izq/der, sx/dx).
    - A CENTRE, OR A MIX'S NAME ALONE - FOH C, Face C, Lointain, Sub - a MONO
      MIX. In French C is Cour as well as Centre: beside a J of the same name
      it is Cour, and the two are a pair; beside an L, G, R or D it is the
      centre; alone it is taken for the centre and the guess says it may not
      be.

    Every one of these is a guess, offered to be confirmed - the import
    window lists it beside the output with its reason, the report says it -
    and an output whose name says none of this (an interface's own "DVS OUT
    3", QLab's "Output 3") is left to the outputs' order, as before.

    Pure: names in, guesses out, nothing read and nothing asked.
*/

#include <map>
#include <string>
#include <vector>

namespace wfg::import
{
    struct OutputGuess
    {
        std::vector<int> outputs;   ///< one, or a pair: its left, then its right (QLab's numbers, from one)
        bool mix = true;            ///< a mix; false: a direct out
        std::string why;            ///< the reason, said where it is confirmed
        bool doubt = false;         ///< what the name leaves open: a lone C, a side alone
    };

    /*  EVERY OUTPUT WHOSE NAME SAYS SOMETHING, in the order of its first
        output; an output it says nothing of is in none. `names` by output,
        from one. */
    std::vector<OutputGuess> guessOutputs (const std::map<int, std::string>& names);
}

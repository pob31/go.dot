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

#include <wfg/engine/import/OutputNames.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <set>

namespace wfg::import
{
    namespace
    {
        enum class Side { none, left, right, centre, c };

        /*  ONE NAME TAKEN APART: what it is named after, the side it ends on,
            whether it ends on a number, and the processor it names. */
        struct Parsed
        {
            int output = 0;
            std::string stem;           ///< folded, lower case, its words joined by one space
            Side side = Side::none;
            bool jardin = false;        ///< its left is J or Jardin: a C beside it is Cour
            bool numbered = false;
            std::string processor;      ///< as it is spelled in the reason; empty for none
        };

        bool isAny (const std::string& word, std::initializer_list<const char*> words)
        {
            return std::any_of (words.begin(), words.end(), [&word] (const char* one) { return word == one; });
        }

        /*  THE PROCESSORS THE AUTHOR NAMED (2026-12-01): WFS*, Holo*, L-ISA,
            Fletcher, Soundscape - read from the name with its separators
            taken out, so L-ISA, L ISA and LISA are one. */
        std::string processorOf (const std::string& compact)
        {
            const auto starts = [&compact] (const char* prefix) { return compact.rfind (prefix, 0) == 0; };

            if (starts ("wfs"))         return "WFS";
            if (starts ("holo"))        return "Holophonix";
            if (starts ("lisa"))        return "L-ISA";
            if (starts ("fletcher"))    return "Fletcher";
            if (starts ("soundscape"))  return "Soundscape";
            return {};
        }

        /*  A MIX'S OWN NAME, said alone: a mono mix of that name. */
        bool isMixName (const std::string& compact)
        {
            const auto starts = [&compact] (const char* prefix) { return compact.rfind (prefix, 0) == 0; };

            return isAny (compact, { "foh", "face", "front", "frontfill", "upstage", "main", "pa", "rear", "arriere", "arrière",
                                     "centre", "center", "lfe", "mono" })
                   || starts ("loin") || starts ("surr") || starts ("srnd") || starts ("sub");
        }

        Parsed parse (int output, const std::string& name)
        {
            Parsed parsed;
            parsed.output = output;

            const auto lower = juce::String::fromUTF8 (name.c_str()).toLowerCase();
            std::string compact;
            juce::StringArray words;

            {
                juce::String spaced;

                for (auto at = lower.getCharPointer(); ! at.isEmpty(); ++at)
                {
                    const auto character = *at;
                    const auto kept = juce::CharacterFunctions::isLetterOrDigit (character);
                    spaced += kept ? juce::String::charToString (character) : juce::String (" ");

                    if (kept)
                        compact += juce::String::charToString (character).toStdString();
                }

                words.addTokens (spaced, " ", {});
                words.removeEmptyStrings();
            }

            parsed.processor = processorOf (compact);

            if (words.size() >= 2)
            {
                const auto last = words[words.size() - 1].toStdString();

                if (words[words.size() - 1].containsOnly ("0123456789"))
                    parsed.numbered = true;
                else if (isAny (last, { "l", "left", "lft", "g", "gauche", "links", "sx", "izq", "izquierda", "sinistra" }))
                    parsed.side = Side::left;
                else if (isAny (last, { "j", "jardin" }))
                    parsed.side = Side::left, parsed.jardin = true;
                else if (isAny (last, { "r", "right", "rgt", "d", "droite", "rechts", "dx", "der", "derecha", "destra" }))
                    parsed.side = Side::right;
                else if (last == "cour")
                    parsed.side = Side::right, parsed.jardin = true;
                else if (last == "c")
                    parsed.side = Side::c;
                else if (isAny (last, { "centre", "center", "ctr", "mono" }))
                    parsed.side = Side::centre;

                if (parsed.numbered || parsed.side != Side::none)
                    words.remove (words.size() - 1);
            }

            parsed.stem = words.joinIntoString (" ").toStdString();
            return parsed;
        }
    }

    std::vector<OutputGuess> guessOutputs (const std::map<int, std::string>& names)
    {
        std::vector<Parsed> all;

        for (const auto& [output, name] : names)
            if (output >= 1 && ! name.empty())
                all.push_back (parse (output, name));

        std::vector<OutputGuess> out;
        std::set<int> done;

        const auto said = [] (const Parsed& one, const std::string& otherwise)
        {
            return one.processor.empty() ? otherwise : "named after a processor (" + one.processor + ")";
        };

        //  --- The sides of one name, a stem at a time ---------------------------
        std::map<std::string, std::vector<const Parsed*>> byStem;

        for (const auto& one : all)
            if (one.side != Side::none && ! one.stem.empty())
                byStem[one.stem].push_back (&one);

        for (auto& [stem, ones] : byStem)
        {
            const auto jardin = std::any_of (ones.begin(), ones.end(), [] (const Parsed* p) { return p->jardin && p->side == Side::left; });
            const auto sided = std::any_of (ones.begin(), ones.end(), [] (const Parsed* p)
                                            { return p->side == Side::left || p->side == Side::right; });

            std::vector<const Parsed*> lefts, rights;

            for (const auto* one : ones)
            {
                /*  C IS COUR BESIDE A JARDIN, the centre beside any other side,
                    and taken for the centre - in doubt - alone. */
                if (one->side == Side::c && jardin)
                {
                    rights.push_back (one);
                    continue;
                }

                if (one->side == Side::centre || one->side == Side::c)
                {
                    const auto alone = one->side == Side::c && ! sided;
                    out.push_back ({ { one->output }, one->processor.empty(),
                                     ! one->processor.empty() ? said (*one, {})
                                     : alone ? "C taken for Centre - it may be Cour, its Jardin not named"
                                             : "a centre",
                                     alone });
                    done.insert (one->output);
                    continue;
                }

                (one->side == Side::left ? lefts : rights).push_back (one);
            }

            //  A left and a right, in the order of their outputs: a pair.
            const auto pairs = std::min (lefts.size(), rights.size());

            for (std::size_t at = 0; at < pairs; ++at)
            {
                const auto& left = *lefts[at];
                const auto& right = *rights[at];
                const auto direct = ! left.processor.empty() || ! right.processor.empty();

                out.push_back ({ { left.output, right.output }, ! direct,
                                 direct ? said (! left.processor.empty() ? left : right, {}) + ", a left and a right"
                                        : left.jardin ? "Jardin and Cour of one name"
                                                      : "a left and a right of one name",
                                 false });
                done.insert (left.output);
                done.insert (right.output);
            }

            //  A side whose other side is not named: alone, in doubt.
            for (const auto* rest : { &lefts, &rights })
                for (std::size_t at = pairs; at < rest->size(); ++at)
                {
                    const auto& one = *(*rest)[at];
                    out.push_back ({ { one.output }, one.processor.empty(),
                                     ! one.processor.empty() ? said (one, {})
                                     : std::string (rest == &lefts ? "a left" : "a right")
                                       + " whose other side is not named",
                                     one.processor.empty() });
                    done.insert (one.output);
                }
        }

        //  --- Named alone: after a processor, or a mix's own name ---------------
        for (const auto& one : all)
        {
            if (done.count (one.output) != 0)
                continue;

            if (! one.processor.empty())
            {
                out.push_back ({ { one.output }, false, said (one, {}), false });
                continue;
            }

            if (! one.numbered && one.side == Side::none)
            {
                std::string compact;

                for (const auto character : one.stem)
                    if (character != ' ')
                        compact += character;

                if (isMixName (compact))
                    out.push_back ({ { one.output }, true, "named as a mix of its own", false });
            }
        }

        std::sort (out.begin(), out.end(), [] (const OutputGuess& a, const OutputGuess& b)
                   { return a.outputs.front() < b.outputs.front(); });
        return out;
    }
}

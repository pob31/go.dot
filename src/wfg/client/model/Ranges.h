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
    A media cue's RANGES, and what dragging one of their edges would write.

    PRD §3.24: a cue's content carries an ordered list of regions of its file,
    each with an in-point, an out-point, a loop count from one to for ever, and
    a name. Playback walks the list, so document order is playlist order and
    the regions need be neither contiguous nor in file order — a cue is then a
    playlist over one file, which is how alternate takes and versioned sections
    live in a show without duplicating media.

    THREE THINGS CAN BE DRAGGED and only three, which is what keeps this small:
    an in-point, an out-point, and a SLICE — the place where one range ends and
    the next begins at the same instant. A slice is the interesting one. Two
    ranges that meet are what a designer means by a loop boundary inside a
    file, and dragging the join has to move BOTH numbers or the two will part
    and leave a silent gap nobody asked for. So a slice is one gesture and two
    writes, and it is found rather than declared: any two neighbours that meet
    are a slice, and they stop being one the moment somebody pulls them apart.

    WHAT IT DOES NOT DO is judge. `range/@in` and `@out` are ordinary writable
    rows and the engine already refuses what it must; this file answers where
    the hand is and what number that implies, and the write goes through
    `node.set` like every other. It does clamp into the file and keep a range
    from turning inside out, because a drag that produced an impossible number
    would be a gesture that refuses itself halfway.

    std only, and pure: every case below can be asserted with no window, no
    engine and no file.
*/

#include <cstddef>
#include <map>
#include <optional>
#include <string>
#include <utility>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    struct RangeRow
    {
        std::string id;
        std::string name;
        double in = 0.0;
        double out = 0.0;
        int loops = 1;      ///< nought is for ever
        bool pingPong = false;  ///< out and back between its points (namespace draft §41)
        int index = 0;      ///< where it sits in the cue's list
        bool toEnd = false; ///< runs to the end of what the cue plays, however long (§99); last, so a row built by position keeps its meaning

        double length() const noexcept { return out - in; }

        /*  Exact, and said without `==` on a double: the strict build compiles
            with -Wfloat-equal, which a defaulted comparison would trip. */
        bool operator== (const RangeRow& other) const noexcept
        {
            const auto same = [] (double a, double b) { return ! (a < b) && ! (b < a); };

            return id == other.id && name == other.name && same (in, other.in) && same (out, other.out)
                && loops == other.loops && pingPong == other.pingPong && index == other.index && toEnd == other.toEnd;
        }
    };

    /** Every range of this cue, in the order playback walks them. */
    std::vector<RangeRow> readRanges (const tree::TreeSnapshot&, const std::string& cueId);

    /*  EVERY RANGE IN THE SHOW, gathered in ONE pass and grouped by the cue
        that owns it, each cue's list in playlist order.

        The running pane wants the ranges of every cue it is drawing, and
        asking `readRanges` per row would walk the tree once per row, twenty-
        five times a second - the per-row habit the boundary check exists to
        stop. One walk answers for all of them, and `readRanges` is this with
        one cue picked out of it. */
    std::map<std::string, std::vector<RangeRow>> rangesByCue (const tree::TreeSnapshot&);

    /*  EACH END AS IT PLAYS (namespace draft §99, AXQ-AXR): a range that runs
        to the end is drawn to the end of what the cue plays, and any other no
        further than that end - what the engine plays, so the bar and the
        table show what will be heard. A `fileLength` of nought or less is a
        length not known, and leaves the numbers; so does a range that begins
        at or past the end, which plays nothing and is marked for it. The
        cue's mark reads the written numbers, before this. */
    void endsAsPlayed (std::vector<RangeRow>&, double fileLength);

    /*  A NUMBER THAT REACHES THE END MEANS THE END (namespace draft §99, AXQ):
        an out point within a millisecond of the end of what the cue plays, or
        past it, is sent as the end - so the bounce, the movie's shorter sound
        or the longer file that comes next still plays to its own. Asked of
        the cue's `duration` row, which is what it plays; a length not known
        is never the end.

        `rangeEndWrites` is what one write of `address` should be: for a
        range's `out` that reaches the end, that write and `toEnd` true, in
        that order (the out point's write clears it), as one `node.setMany` -
        one record, one step of Undo; empty for anything else, which is
        written as it was. `reachesItsEnd` asks the same of a range about to
        be made. */
    std::vector<std::pair<std::string, std::string>> rangeEndWrites (const tree::TreeSnapshot&,
                                                                     const std::string& address,
                                                                     const std::string& value);
    bool reachesItsEnd (const tree::TreeSnapshot&, const std::string& cueId, double out);

    /*  WHAT THE POINTER IS OVER. `slice` names the pair that meet there, and
        is preferred to either edge on its own: at a join the two handles sit
        on the same pixel, and picking one of them would silently tear the
        loop. */
    enum class Handle { none, in, out, slice };

    struct Hit
    {
        Handle handle = Handle::none;
        std::string rangeId;   ///< the range whose edge it is; the EARLIER one of a slice
        std::string nextId;    ///< for a slice, the later one
    };

    /*  Which edge is within `tolerance` seconds of `seconds`, the nearest
        winning. A tolerance in seconds rather than pixels because this file
        knows nothing about pixels; the caller turns its grab radius into
        seconds through `View`. */
    Hit hitTest (const std::vector<RangeRow>&, double seconds, double tolerance);

    /*  Whether two numbers are the same instant. Named because a slice is
        defined by it and because `==` on doubles is not what this repository
        writes (the strict build compiles with -Wfloat-equal, and the question
        here is genuinely "near enough" rather than "bit for bit"). */
    bool sameInstant (double a, double b) noexcept;

    /** One write a drag implies: an address suffix, and the seconds to put there. */
    struct RangeWrite
    {
        std::string rangeId;
        const char* attribute = "in";   ///< "in" or "out"
        double seconds = 0.0;
    };

    /*  WHERE THAT DRAG LANDS, as the writes it implies — one for an edge, two
        for a slice. Empty when the hit was nothing, or when the drag would
        turn a range inside out or push it past the file: a gesture that cannot
        be honoured writes nothing rather than writing half of itself.

        `smallest` is how short a range may be got to; below it the drag stops
        rather than collapsing the range to nothing, because a range of no
        length is not a shorter range, it is a mistake with no visible handle
        left to undo it by. */
    std::vector<RangeWrite> dragTo (const Hit&, double seconds,
                                    const std::vector<RangeRow>&, double fileLength,
                                    double smallest = 0.05);

    /*  THE ADDRESS OF ONE OF A RANGE'S ROWS. In one place because two callers
        now assemble it - the bar's drag and the table's boxes - and a prefix
        spelt twice is a prefix that will one day be spelt two ways. */
    std::string rangeAddress (const std::string& rangeId, const char* attribute);

    /*  A TIME AS THE TABLE WRITES IT AND READS IT BACK: seconds to the
        millisecond, and minutes once there are any, so a cue point three
        minutes into a file is not read off as "187.4".

        `timeFrom` takes either form and nothing else - `nullopt` for anything
        that is not a time, so a mistyped cell leaves the number where it was
        instead of moving it to nought. Both go through `osc::parseDouble` and
        `osc::formatDouble`, which is this project's one locale-independent
        pair: in fr_FR a comma is what a hand types and a full stop is what the
        document holds, and only these two know that. */
    std::string timeText (double seconds);
    std::optional<double> timeFrom (const std::string& text);

    /*  ONE SLICE'S LENGTH, MEASURED ON THE PICTURE (namespace draft §173, the
        author's, 2026-12-19: "show temporarily double ended arrows with the
        duration of the slices on the waveform and fade them out after a
        couple of seconds. Make them yellow if similar and make the shorter
        one orange if the last segment is too short"). A span of the file and
        whether it came out shorter than the length it was given - by how
        much, so the words under the arrow can say it and the colour is never
        the only thing that does (§4.8). */
    struct Measure
    {
        double in = 0.0;
        double out = 0.0;
        bool shorter = false;
        double shortBy = 0.0;

        /*  THE FILE LEFT OVER after the last slice a paste laid down, on a
            destination longer than the slices it was given (§173, BTL): drawn
            dashed and dim, "not in a slice", rather than as a slice. */
        bool rest = false;
    };

    /*  THE SAME LENGTH AGAIN, ONE SLICE FURTHER ON (author, 2026-09-21: *"be
        able to copy a duration from one slice to the next so the next out
        point is at the same time from the previous"*).

        ON A SLICE WITH ONE AFTER IT it moves that NEXT range's out-point and
        nothing else: its in-point stays where it is, so a join with this
        range survives the gesture and a list of equal-length slices is built
        by pressing the same button down the table.

        ON THE LAST SLICE IT MAKES THE NEXT ONE (namespace draft §173, the
        author's, 2026-12-19: "Can the copy length to next slice create
        automatically the next slice if there's room for a new slice without
        having the user create a new slice and then cut it?"): a range from
        this one's out-point, joined to it, the same length - up to the end of
        the file or the next slice in it, whichever comes first.

        WHERE THE FILE ENDS FIRST THE SLICE IS CUT SHORT THERE (his pick, BTG:
        "Make a shorter slice that runs to the end of the file") - in both
        cases, the next slice moved as the new one made (BTH, mine): the
        arrows the gesture draws say "shorter" in orange, which is what makes
        a clamp honest where it used to be refused as the button lying.

        `nothing` with a sentence in `why` when there is no length to copy,
        no length of file known, or no room at all. `measures` is this slice
        and the one it gave its length to, for the picture. */
    struct LengthCopy
    {
        enum class Kind { nothing, setNext, create };

        Kind kind = Kind::nothing;
        std::string rangeId;        ///< `setNext`: the range whose out-point moves
        double in = 0.0;            ///< the span the next or the new slice will have
        double out = 0.0;
        bool shorter = false;       ///< cut short by the end of the file or the next slice in it
        std::vector<Measure> measures;
        std::string why;

        /*  `setNext`: the slice that began where the next one ended, whose
            in-point moves to `out` with it so the two stay joined (BTN); empty
            when none did. And whether it was that slice's own end, rather than
            the file's, that cut the next one short. */
        std::string followingId;
        bool stoppedBySlice = false;
    };

    LengthCopy copyLength (const std::vector<RangeRow>&, std::size_t index, double fileLength,
                           double smallest = 0.01);

    /*  A SLICE AS LONG AS THE PREVIOUS ONE, from the empty part after the last
        slice in the file (namespace draft §173, the author's: "put a add
        slice contextual option on the empty section to the right of the
        waveform with the options to either make it match the previous slice
        lenght or to split the remainder in N sections"). The previous one is
        the slice whose out-point is furthest into the file, which is where
        the empty part begins - not the last in the list, which §3.24 lets be
        anywhere. */
    LengthCopy lengthAfterLast (const std::vector<RangeRow>&, double fileLength, double smallest = 0.01);

    /*  WHAT IT DID, in a sentence for the panel's head - the table's arrow and
        the waveform's menus say the same - or why it did nothing. */
    std::string lengthCopyWords (const LengthCopy&);

    /*  SLICES PASTED ONTO ANOTHER FILE (namespace draft §173, the author's,
        2026-12-19: "copy/paste slices times and looping from one media to
        another as best as possible. The destination may be too small or longer
        than the original one, this can be shown with doubled ended arrows whan
        pasting"). What the engine's paste does with them, said the same way
        (BTL): on a file `length` long, a slice beginning at or past its end is
        left out, one across it runs to the end - orange, and by how much - and
        the file left over after the last slice is a dashed "rest". A length
        not known measures every slice as it was. */
    struct PasteFit
    {
        std::vector<Measure> measures;
        int leftOut = 0;
        int cutShort = 0;
        double rest = 0.0;
    };

    PasteFit pasteFit (const std::vector<RangeRow>& source, double length);

    /** That fit as words, after "pasted": empty when every slice fits as it was. */
    std::string pasteFitWords (const PasteFit&);

    /** `count` equal spans from `from` to `to`, measured: what cutting a span into slices draws. */
    std::vector<Measure> equalMeasures (double from, double to, int count);

    /*  THE BEAT GRID OVER A CUE'S FILE (namespace draft §173, the author's:
        "we can also show the grid if the media cue if there is a tempo value",
        and his pick, BTJ: the show's tempo, on a cue that follows it or is
        quantised). A beat is `60 / bpm` seconds of the room and `rate` times
        that of the file; the grid counts from `origin`, where the cue starts
        playing, which is where a quantised GO puts a beat. One line a beat
        between `from` and `to`, bar lines marked and numbered from one. Lines
        before the origin count back from it, bars nought and below. */
    struct GridLine
    {
        double seconds = 0.0;
        bool bar = false;
        int barNumber = 0;      ///< for a bar line: one at the origin
    };

    std::vector<GridLine> beatGrid (double origin, double bpm, double rate, int beatsPerBar,
                                    double from, double to, std::size_t most = 4096);

    /*  WHERE A NEW RANGE WOULD GO: after the last one, to the end of the file,
        or the whole file when there are none yet. `nullopt` when there is no
        room left - the material is already spoken for, and the honest answer
        is to say so rather than to make a range of no length. */
    std::optional<std::pair<double, double>> nextRange (const std::vector<RangeRow>&,
                                                        double fileLength,
                                                        double smallest = 0.05);

    /*  WHAT THE PLUS WOULD DO WITH THE PLAYHEAD WHERE IT IS (author,
        2026-09-21: *"even if the ranges amount to the full file, pressing the
        [+] range button will split the range where the cursor is. No split if
        the cursor is already on a cut or either the start or end of the
        file"*).

        ONE BUTTON, THREE ANSWERS, and which one it is depends only on where
        the head is standing:

          - inside a range, it CUTS it there, so a cue whose ranges already
            cover the whole file can still be divided - which is the ordinary
            way a bed becomes a set of slices;
          - in a gap, or on a cue with no ranges at all, it MAKES one from the
            head to whatever comes next;
          - on a cut, at the top of the file or at its end, it does NOTHING,
            and says why - there is no range to divide at a place that is
            already a boundary, and a second cut on a cut would make a region
            of no length.

        `why` is filled only for `nothing`, and is a sentence for the panel to
        show rather than a code: the button is live-looking either way, and an
        operator who presses it deserves to learn what would have made it
        work. */
    struct RangeAdd
    {
        enum class Kind { nothing, split, create };

        Kind kind = Kind::nothing;
        double at = 0.0;              ///< where to cut, for `split`
        double in = 0.0, out = 0.0;   ///< the span to make, for `create`
        std::string why;              ///< for `nothing`, in words
    };

    /*  `startOffset` is where a cue with no ranges begins: its first range is
        made from there (namespace draft §81, ATZ), as the cue already played. */
    RangeAdd addAt (const std::vector<RangeRow>&, double seconds, double fileLength,
                    double smallest = 0.05, double startOffset = 0.0);

    /*  THE INSTANTS WORTH SNAPPING TO while a range edge is dragged: every
        other edge, the ends of the file, and the playhead if one is running.
        Returned rather than applied, so the caller decides the tolerance and
        so a test can read the list. */
    std::vector<double> snapTargets (const std::vector<RangeRow>&, const std::string& movingId,
                                     double fileLength);

    /** `seconds` pulled to the nearest target within `tolerance`, or left alone. */
    double snapTo (double seconds, const std::vector<double>& targets, double tolerance);
}

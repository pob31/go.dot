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
    A VIDEO CUE'S PICTURE AS ITS PANEL DRAWS IT (namespace draft §47, AAG).

    The author, 2026-10-09: "Could we have another foot panel with all colour
    and geometry adjustments rather listing them in the inspector." The panel
    draws the cue's canvas with the picture's frame on it - where it lies, how
    large, how turned - its mask's outline, its four curves; a hand drags them.
    What a drag MEANS is here, as numbers, so a test can drag a pointer and
    read where the picture would go:

      - THE FRAME is `video::Placement`'s, the projector's own arithmetic, so
        the outline the hand drags is where the picture is drawn;
      - A MOVE is the pointer's travel in the canvas's pixels, as percent of
        its width and height (VQ), up being up (VT);
      - A CORNER scales about the picture's middle, by how much further from
        it the pointer is than where the corner was taken;
      - THE TURN is the pointer's angle about the middle, clockwise (VT),
        fifteen degrees a step with Shift held;
      - A MASK'S OUTLINE is points 0..1 of the canvas from its top-left (VF),
        a point added on the edge nearest the press;
      - A CURVE is (in, out) pairs 0..1 (§36.6): its ends stay at in 0 and 1.

    std only, as every model file is.
*/

#include <wfg/engine/video/Geometry.h>

#include <array>
#include <map>
#include <string>
#include <utility>
#include <vector>

namespace wfg::tree { class TreeSnapshot; }

namespace wfg::client::model
{
    /** A point on the canvas, in its pixels from its middle, y up - `Placement`'s space. */
    struct CanvasPoint
    {
        double x = 0.0;
        double y = 0.0;
    };

    /** A mask's corner: 0..1 of the canvas from its top-left (VF). */
    struct MaskPoint
    {
        double x = 0.0;
        double y = 0.0;
    };

    /*  A TEXT CUE'S FIELD (namespace draft 61, AKM): a blank its words hold,
        what it shows tonight, and the address anybody fills it at. */
    struct FieldReading
    {
        std::string name;
        std::string value;
        std::string address;
    };

    /*  A FONT FAMILY THE SHOW CARRIES (namespace draft §62, AKV), as the
        engine's machine lists it at `/godot/engine/fonts`: its name, its styles
        in words, whether it comes from the folder around the show's, whether
        a face's licence restricts carrying it. */
    struct CarriedFamily
    {
        std::string family;
        std::string styles;
        bool around = false;
        bool restricted = false;
    };

    std::vector<CarriedFamily> carriedFamilies (const std::string& listing);

    /*  WHAT THE LAST OF fonts.add, .carry AND .remove DID (namespace draft §62,
        ALA), as `/godot/engine/fontsJob` says it. `number` counts them; nought
        before any. */
    struct FontsJob
    {
        unsigned number = 0;
        std::string state;          ///< working, done
        std::string verb;           ///< add, carry, remove
        std::string subject;        ///< the file or the family
        std::string result;         ///< carried, removed, restricted, already-carried, not-a-font, not-installed, not-carried, no-folder, failed
        std::string detail;
    };

    FontsJob fontsJobOf (const std::string& text);

    /** The job in a sentence, for the panel's head. */
    std::string fontsJobWords (const FontsJob& job);

    /** A curve's point: what comes in, what goes out, each 0..1. */
    using CurvePoints = std::vector<std::pair<double, double>>;

    struct PictureReading
    {
        std::string cueId;
        std::string source;             ///< fill, mask, picture, movie, capture
        std::string file;               ///< as the document names it: its size is the media table's
        std::string canvas;

        double canvasWidth = 1920.0;
        double canvasHeight = 1080.0;

        /*  The picture's own size; nought until the analyser has read it, when
            the frame is drawn the canvas's shape. Filled by the panel from the
            media table, which the tree does not carry. */
        double pictureWidth = 0.0;
        double pictureHeight = 0.0;

        std::string fit = "fit";
        double scale = 100.0;
        double offsetX = 0.0;
        double offsetY = 0.0;
        double rotation = 0.0;
        bool flipH = false;
        bool flipV = false;

        double contrast = 100.0;
        double saturation = 100.0;
        double gamma = 1.0;
        double hue = 0.0;

        /*  The curves: the luminosity's, then red, green and blue. Empty is
            the straight line, which changes nothing. */
        std::array<CurvePoints, 4> curves;

        std::vector<MaskPoint> shape;
        double feather = 0.0;
        bool invert = false;

        std::string paint;              ///< #RRGGBB

        double blur = 20.0;             ///< a blur cue's radius, canvas px (61, AKN)

        /*  ITS OWN ALPHA AND ITS KEY (namespace draft 61): whether its alpha is
            read; for a capture whether its input sends one at all (AKF); the
            key and its numbers. */
        bool useAlpha = true;
        bool inputAlpha = false;
        std::string key = "none";       ///< none, luma, matte or colour
        std::string keyColour = "#00FF00";
        double keyLevel = 50.0;
        double keySoftness = 100.0;
        double keySpill = 50.0;
        bool keyInvert = false;

        /*  A TEXT CUE'S WORDS AND THEIR STYLE (namespace draft 61, AKJ, AKK),
            its letters the paint above. */
        std::string words;
        std::string font;
        double fontSize = 8.0;
        bool bold = false;
        bool italic = false;
        std::string align = "centre";
        std::string alignV = "middle";
        double lineSpacing = 100.0;
        double wrap = 90.0;
        std::string outlineColour = "#000000";
        double outline = 0.0;
        double outlineBlur = 0.0;

        /*  Its blanks, in the order the words first hold them, with tonight's values. */
        std::vector<FieldReading> fields;

        /*  THE FONTS THE SHOW CARRIES on the engine's machine, and what the last
            fonts.* command did there (namespace draft §62): the font menu's. */
        std::vector<CarriedFamily> carried;
        std::string fontsJob;

        bool locked = false;

        /*  HOW SOLID, in % (VR), and a movie's speed: the inspector's rows,
            read for a fade's panel, which moves them (§94). */
        double opacity = 100.0;
        double rate = 1.0;

        /*  ON A FADE (namespace draft §94): the fade whose `video` pairs are
            laid over the target's numbers above, and those pairs by row -
            each a value the fade moves, and where to. Empty on a cue's own
            panel. */
        std::string fadeId;
        std::map<std::string, double> fadeMoves;

        bool onFade() const noexcept { return ! fadeId.empty(); }

        /*  WHICH OF A FADE'S SECTIONS THE PANEL SHOWS (namespace draft §155):
            `geometry` - how solid, the place, size and turn, a speed, a blur -
            or `grading`, the grade's four numbers. A cue's own panel shows
            both, and reads neither. */
        std::string fadeSection = "geometry";

        /*  WHAT A FADE MAY MOVE ON THIS SOURCE, by row (§36, VS; AKN): the
            opacity always; the place, size and turn on all but a blur cue,
            whose frame is the canvas; a movie's speed; a blur cue's blur; and
            on what is graded its contrast, saturation, gamma and hue (§155). */
        std::vector<std::string> fadeRows() const;

        //  Of those, the section shown's.
        std::vector<std::string> fadeSectionRows() const;

        /*  WHAT THIS SOURCE HAS: every source a place on its canvas (VW); a
            picture, a movie and a capture a grade; a fill and a mask a colour;
            a mask an outline. */
        bool graded() const noexcept  { return source == "picture" || source == "movie" || source == "capture"; }
        bool painted() const noexcept { return source == "fill" || source == "mask"; }
        bool masked() const noexcept  { return source == "mask" || source == "blur"; }
        bool texted() const noexcept  { return source == "text"; }
        bool blurred() const noexcept { return source == "blur"; }

        /*  A picture, a movie and a capture can be keyed and have their alpha
            switched (61, AKA) - what is graded. Keyed: a key on, or its alpha
            switched off, which the panel says in words. */
        bool keyable() const noexcept { return graded(); }
        bool keyed() const noexcept   { return key != "none" || ! useAlpha; }
    };

    /*  THE ROWS A KEY'S CHOICE WRITES (namespace draft 61, AKH): the key; and
        the first time a cue is keyed by colour with its level and softness
        untouched - brightness's defaults, as wide as the whole scale - a green
        screen's tighter ones beside it, so it is one undo step. */
    std::vector<std::pair<std::string, std::string>> keyChoice (const PictureReading& reading, const std::string& key);

    /*  A GRADE'S NUMBER - contrast, saturation, gamma, hue: what a fade's
        Grading section moves (namespace draft §155). */
    bool isGradeRow (const std::string& row);

    /*  ONE OF A FILL'S OR A MASK'S COLOUR'S CHANNELS - paintRed, paintGreen,
        paintBlue - which the Grading section moves together, as one colour,
        and which `isGradeRow` counts among its rows (§155). */
    bool isPaintRow (const std::string& row);

    /*  THE ROWS EACH HALF OF THE PANEL EDITS, by name: what leaves the
        inspector for it. */
    const std::vector<std::string>& pictureRows();

    /** One cue's picture, read from the tree; empty `cueId` for a cue that is not a video cue. */
    PictureReading readPicture (const tree::TreeSnapshot& snapshot, const std::string& cueId);

    /*  A FADE'S PICTURE (namespace draft §94): its target's, with the fade's
        `video` pairs laid over it - where the fade takes the picture, drawn
        as the frame it arrives at. `cueId` is the target's, empty with a
        `notice` for a fade aimed at no video cue. */
    PictureReading readFadePicture (const tree::TreeSnapshot& snapshot, const std::string& fadeId,
                                    std::string& notice);

    /** The projector's arithmetic, for this reading. */
    video::Placement placementOf (const PictureReading& reading);

    /*  THE FRAME'S CORNERS on the canvas - bottom-left, bottom-right,
        top-right, top-left, as drawn before any flip - and its middle. */
    std::array<CanvasPoint, 4> frameCorners (const PictureReading& reading);
    CanvasPoint frameMiddle (const PictureReading& reading);

    /*  A MOVE: the offsets, in % of the canvas, after the pointer travelled
        from `from` to `to` with the picture at `startX`, `startY`. */
    std::pair<double, double> offsetsMoved (const PictureReading& reading, double startX, double startY,
                                            CanvasPoint from, CanvasPoint to);

    /*  A CORNER DRAGGED: the scale, in %, that puts the corner taken at `from`
        where the pointer is, about the picture's middle; 0..1000. */
    double scaleDragged (const PictureReading& reading, double startScale, CanvasPoint from, CanvasPoint to);

    /*  THE TURN: degrees clockwise, the pointer's angle about the middle since
        it was taken at `from`; fifteen degrees a step when `snapped`. */
    double rotationDragged (const PictureReading& reading, double startRotation, CanvasPoint from, CanvasPoint to,
                            bool snapped);

    /*  AN ARROW KEY ON THE FRAME: a tenth of a percent, or one with Shift. */
    double nudged (double value, int direction, bool coarse);

    /*  AN ARROW KEY ON A NUMBER (2026-10-20): one `step` in `direction`, ten
        with Shift, on the step's grid so tenths do not drift, held to
        low..high. */
    double stepped (double value, double step, int direction, bool coarse, double low, double high);

    /*  WHAT A HAND SENT, UNTIL THE DOCUMENT HAS IT (2026-10-20). A number
        written comes back only after the tick and the next reading, so a key
        held down would step from the old value again and again, and the
        slider be pulled back between presses. Each row keeps what was sent
        until the document reads the same, or for a second - an edit from
        elsewhere then winning - as PatchCanvas keeps its text. */
    class HeldNumbers
    {
    public:
        void send (const std::string& row, double value, double nowMs);

        /** The value held for `row` while the document has not caught up, else the document's. */
        double valueOf (const std::string& row, double documentValue, double nowMs);

        void clear() { held.clear(); }

        static constexpr double patienceMs = 1000.0;

    private:
        struct Held
        {
            double value = 0.0;
            double atMs = 0.0;
        };

        std::map<std::string, Held> held;
    };

    /*  A MASK'S OUTLINE: the point within `radius` of (x, y), or -1; one added
        on the edge nearest (x, y); one moved, held to -1..2 as the engine
        holds it; one taken away, never below three. */
    int maskPointNear (const std::vector<MaskPoint>& shape, double x, double y, double radius);
    std::vector<MaskPoint> maskWithPointAdded (const std::vector<MaskPoint>& shape, double x, double y);
    std::vector<MaskPoint> maskWithPointMoved (const std::vector<MaskPoint>& shape, int index, double x, double y);
    std::vector<MaskPoint> maskWithPointRemoved (const std::vector<MaskPoint>& shape, int index);

    /*  A CURVE: the straight line it starts as when somebody first touches it;
        the point within `radius` of (in, out), or -1; one added, kept in
        order; one moved - the ends only up and down; one taken away, never an
        end. */
    CurvePoints curveOrLine (const CurvePoints& points);
    int curvePointNear (const CurvePoints& points, double in, double out, double radius);
    CurvePoints curveWithPointAdded (const CurvePoints& points, double in, double out);
    CurvePoints curveWithPointMoved (const CurvePoints& points, int index, double in, double out);
    CurvePoints curveWithPointRemoved (const CurvePoints& points, int index);

    /*  AS A ROW IS WRITTEN: numbers in words, four decimals at most, in no
        locale's spelling - what `node.set` takes for a list row. */
    std::string maskText (const std::vector<MaskPoint>& shape);
    std::string curveText (const CurvePoints& points);
}

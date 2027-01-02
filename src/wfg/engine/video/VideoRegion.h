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
    WHAT THE ENGINE AND THE RENDERER SAY TO EACH OTHER (Phase 8a, namespace
    draft 35.4, decisions UV and VC).

    One memory-mapped file, laid out by the engine and read by both as the
    structure below - the editor helper's region in the same discipline: every
    field a lock-free atomic, or a byte array published under a sequence the
    reader checks. It outlives the renderer: a renderer that crashes and is
    started again reads the same file, and draws again what was up (VC),
    because the ENGINE HOLDS THE WHOLE SCENE here and the renderer nothing of
    its own.

    ENGINE TO RENDERER, all written on the tick thread, never waiting:
      - the CLOCK: a sample of Go.dot's and the moment it was read, a pair the
        renderer turns into "which sample is this frame shown at";
      - the CONFIGURATION: the canvases and the outputs, as the show says them;
      - the LAYERS: one slot per video run, what it is, and a ring of the
        points its opacity goes through (video::Point), and when it goes.

    RENDERER TO ENGINE: ready or failed-and-why, a heartbeat, the displays this
    machine has (VL), and per output whether it is bound and how its frames
    are going - and, for a renderer started with `--no-window`, the colour at
    the middle of each canvas, which is how CI looks at a picture with no
    screen.

    NAMES NO JUCE TYPE, so a test lays one out in a vector and drives both ends
    with no file and no process. Numbers cross as numbers; text only where a
    name is the thing (an identifier, a display's name) - never a document's
    number to parse (VM).
*/

#include <wfg/engine/video/Mapping.h>
#include <wfg/engine/video/VideoSink.h>

#include <algorithm>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wfg::video::region
{
    /** "GotV", read as a little-endian word. */
    constexpr std::uint32_t magic = 0x56746f47u;

    /** Bumped whenever the structure below changes shape. */
    constexpr std::uint32_t version = 29;

    constexpr int idChars = 16;
    constexpr int nameChars = 160;
    constexpr int textChars = 256;
    constexpr int pathChars = 1024;

    /** Files held ready ahead of GO, at most (VX; namespace draft §48, AAO). */
    constexpr int maxPrepared = static_cast<int> (preloadsAtMost);

    constexpr int maxCanvases = 16;
    constexpr int maxOutputs = 16;
    constexpr int maxDisplays = 16;
    constexpr int maxLayers = 64;

    /** Zones on one output over its own canvas, at most (namespace draft 40, WY). */
    constexpr int maxZones = 8;

    /** Video inputs a show declares, at most (namespace draft 44, YB). */
    constexpr int maxInputs = 16;

    /** Video inserts a show declares, at most (namespace draft 44, YE). */
    constexpr int maxInserts = 8;

    /** Room for what other programs offer, one line each (`videoInputs/available`). */
    constexpr int availableChars = 8192;

    /*  A DECKLINK CARD (namespace draft §71): room for the cards found, one
        line each with their formats (`videoOutput/cards`), and the most
        channels of sound a card output embeds. */
    constexpr int cardsChars = 16384;
    constexpr int maxCardChannels = 32;

    /*  THE MONITOR'S PICTURE OF A CANVAS (namespace draft 40, the author's
        "video monitor window for the canvases"), at most this many pixels
        across and down - drawn small, on the CPU, while a window wants it. */
    constexpr int previewWidth = 256;
    constexpr int previewHeight = 144;

    /*  THE MONITOR'S TILE OF THE PICKED CUE (namespace draft §47, AAH): the
        cue alone, as it would look on its canvas, at most this many pixels
        across and down. */
    constexpr int tileWidth = 512;
    constexpr int tileHeight = 288;

    /*  ONE MOVING VALUE'S POINTS, at most, held at once; a power of two. A
        ring per value, so a fade placing a point a tick on one never pushes
        out the last point of another - which would drop that value back to
        where the cue began. A second and more of a fade's ticks. */
    constexpr std::uint32_t pointsPerLayer = 64;

    /** "Not going": a layer whose removal has not been placed. */
    constexpr std::int64_t notRemoved = std::numeric_limits<std::int64_t>::max();

    enum class Source : std::uint32_t { fill = 0, mask = 1, picture = 2, movie = 3, capture = 4, text = 5, blur = 6 };

    inline Source sourceFrom (std::string_view word) noexcept
    {
        if (word == "mask")    return Source::mask;
        if (word == "picture") return Source::picture;
        if (word == "movie")   return Source::movie;
        if (word == "capture") return Source::capture;
        if (word == "text")    return Source::text;
        if (word == "blur")    return Source::blur;
        return Source::fill;
    }

    enum class Blend : std::uint32_t { normal = 0, add = 1, screen = 2, multiply = 3 };

    inline Blend blendFrom (std::string_view word) noexcept
    {
        if (word == "add")      return Blend::add;
        if (word == "screen")   return Blend::screen;
        if (word == "multiply") return Blend::multiply;
        return Blend::normal;
    }

    enum class Fit : std::uint32_t { fit = 0, fill = 1, stretch = 2 };

    /*  WHAT AN OUTPUT DOES WITH ITS CANVAS (namespace draft §44, YA): shows it
        on a display, or sends it to other programs - over the network (NDI),
        or on this machine (Spout on Windows, Syphon on macOS) - or down a
        video card's cable (§71, §72): `card`. An input's kinds are the same
        numbers, a device on this machine - a card's input or a camera - being
        `device` (§72, APV). An unknown word is a display, as every output was
        before. */
    enum class OutputKind : std::uint32_t { display = 0, ndi = 1, spout = 2, syphon = 3, card = 4, device = 5 };

    /** The highest kind: what a reader holds a stored number to. */
    constexpr std::uint32_t lastOutputKind = static_cast<std::uint32_t> (OutputKind::device);

    inline OutputKind outputKindFrom (std::string_view word) noexcept
    {
        if (word == "ndi")       return OutputKind::ndi;
        if (word == "spout")     return OutputKind::spout;
        if (word == "syphon")    return OutputKind::syphon;
        if (word == "card")      return OutputKind::card;
        if (word == "device")    return OutputKind::device;
        return OutputKind::display;
    }

    inline OutputKind storedKind (std::uint32_t stored) noexcept
    {
        return static_cast<OutputKind> (std::min (stored, lastOutputKind));
    }

    /*  WHETHER A CARD OUTPUT KEYS (§71, APG), and how. */
    enum class CardKey : std::uint32_t { off = 0, external = 1, internal = 2 };

    inline CardKey cardKeyFrom (std::string_view word) noexcept
    {
        if (word == "external")  return CardKey::external;
        if (word == "internal")  return CardKey::internal;
        return CardKey::off;
    }

    inline Fit fitFrom (std::string_view word) noexcept
    {
        if (word == "fill")    return Fit::fill;
        if (word == "stretch") return Fit::stretch;
        return Fit::fit;
    }

    //==============================================================================
    /*  THE CLOCK (§35.4): where Go.dot's samples were when they were read, and
        when - nanoseconds of the machine's steady clock, which every process
        on it shares. Written as a pair under `seq` (odd while being written),
        so a reader never takes a sample from one write and a time from the
        next. */
    struct Clock
    {
        std::atomic<std::uint32_t> seq;
        std::atomic<std::int64_t> sample;
        std::atomic<std::int64_t> nanos;
        std::atomic<std::int32_t> sampleRate;

        //  The sample the show stands at while held (PRD §3.34), or -1.
        std::atomic<std::int64_t> heldAt;
    };

    struct Canvas
    {
        char id[idChars];
        std::atomic<std::int32_t> width;
        std::atomic<std::int32_t> height;
    };

    /*  A FURTHER CANVAS ON AN OUTPUT (namespace draft 40, WY): which canvas,
        how it lies on what is under it, how solid, and the warp that places it
        on the display - a mesh as the output's own. */
    struct Zone
    {
        char canvas[idChars];
        std::atomic<std::uint32_t> blend;
        std::atomic<float> opacity;
        std::atomic<std::int32_t> meshColumns;
        std::atomic<std::int32_t> meshRows;
        float meshX[Mesh::maxPoints * Mesh::maxPoints];
        float meshY[Mesh::maxPoints * Mesh::maxPoints];
    };

    struct Output
    {
        char id[idChars];
        char canvas[idChars];
        char name[nameChars];
        char display[nameChars];
        char displayId[nameChars];
        std::atomic<std::uint32_t> enabled;
        std::atomic<std::uint32_t> testPattern;

        /*  ITS ALIGNMENT GRID over the picture, bent through the same meshes
            (`videoOutput.grid`, namespace draft §68, ANX). */
        std::atomic<std::uint32_t> grid;

        /*  KEPT OFF ITS DISPLAY while the show is unlocked and the operator
            asked for the screen back (`video.hideProjectors`, §39). */
        std::atomic<std::uint32_t> hidden;

        /*  ITS MAPPING (Mapping.h): the mesh's size and points, and the
            calibration's ten numbers. */
        std::atomic<std::int32_t> meshColumns;
        std::atomic<std::int32_t> meshRows;
        float meshX[Mesh::maxPoints * Mesh::maxPoints];
        float meshY[Mesh::maxPoints * Mesh::maxPoints];
        double cdl[10];

        /*  AND ITS ZONES, bottom first, each over what is under it (40). */
        std::atomic<std::uint32_t> zoneCount;
        Zone zones[maxZones];

        /*  WHAT IT DOES WITH THE PICTURE (§44, YA): a display, or a sender -
            under which name, at how many frames a second. */
        std::atomic<std::uint32_t> kind;
        char sendName[nameChars];
        std::atomic<double> frameRate;

        /*  A CARD OUTPUT (§71): which card, at which format, whether it
            keys, and the sound it embeds - the show's logical output channel
            for each of the cable's channels in turn, -1 for silence. */
        char card[nameChars];
        char videoMode[idChars];
        std::atomic<std::uint32_t> key;
        std::atomic<std::uint32_t> soundCount;
        std::atomic<std::int32_t> sound[maxCardChannels];
    };

    /*  A VIDEO INPUT (namespace draft §44, YB): which, how it arrives - the
        output kinds' numbers, never a display - the name it is sent under, and
        whether it is taken in. */
    struct Input
    {
        char id[idChars];
        std::atomic<std::uint32_t> kind;
        char sender[nameChars];
        std::atomic<std::uint32_t> enabled;

        /** A card input's format: `auto`, or a format's word (§71, APM). */
        char videoMode[idChars];

        /** NDI's: whether its last picture stays when it is lost (§198, BYA). */
        std::atomic<std::uint32_t> holdLast;
    };

    /*  A VIDEO INSERT (§44, YE): how the picture goes and comes back, the
        name it is sent under and the name it comes back under. */
    struct Insert
    {
        char id[idChars];
        std::atomic<std::uint32_t> kind;
        char sendName[nameChars];
        char returnSender[nameChars];
    };

    /*  THE SHOW'S CANVASES AND OUTPUTS, rewritten whole when the show changes,
        under `seq` (odd while being written). */
    struct Config
    {
        std::atomic<std::uint32_t> seq;
        std::atomic<std::uint32_t> canvasCount;
        Canvas canvases[maxCanvases];
        std::atomic<std::uint32_t> outputCount;
        Output outputs[maxOutputs];
        std::atomic<std::uint32_t> inputCount;
        Input inputs[maxInputs];
        std::atomic<std::uint32_t> insertCount;
        Insert inserts[maxInserts];
    };

    /*  A CANVAS'S LEVEL (namespace draft §38, WT): how much of the composited
        canvas reaches its outputs, 1 all of it and 0 black - its own level
        times what its DCA leaves of it. By the canvas's identifier, under its
        own `seq`, written by the tick when it moves; read every frame. An
        identifier no slot names is at 1. */
    struct CanvasLevel
    {
        std::atomic<std::uint32_t> seq;
        char id[idChars];
        std::atomic<double> factor;
    };

    /*  ONE COLOUR FOR WHAT A LAYER OR A CANVAS SHOWS (namespace draft §38,
        WR): the average over it as 0xRRGGBB, written by the renderer about ten
        times a second under its own `seq`, by the layer's (the run's) or the
        canvas's identifier. An empty identifier is a slot nobody uses. */
    struct Tint
    {
        std::atomic<std::uint32_t> seq;
        char id[idChars];
        std::atomic<std::uint32_t> rgb;
    };

    /*  A CANVAS AS THE MONITOR SEES IT (namespace draft 40): its picture,
        small, as 8-bit RGB rows from the top-left, written by the renderer
        about ten times a second under its own `seq` while `previewWanted` is
        up, by the canvas's identifier. */
    struct Preview
    {
        std::atomic<std::uint32_t> seq;
        char id[idChars];
        std::atomic<std::int32_t> width;
        std::atomic<std::int32_t> height;
        std::atomic<std::int64_t> sample;
        std::uint8_t rgb[previewWidth * previewHeight * 3];
    };

    /*  THE PICKED CUE'S PICTURE, as the monitor sees it (namespace draft
        §47, AAH): 8-bit RGB rows from the top-left, in its canvas's shape. */
    struct Tile
    {
        std::atomic<std::uint32_t> seq;
        std::atomic<std::uint32_t> serial;
        std::atomic<std::int32_t> width;
        std::atomic<std::int32_t> height;
        std::uint8_t rgb[tileWidth * tileHeight * 3];
    };

    struct PointSlot
    {
        std::atomic<std::int64_t> sample;
        std::atomic<double> value;
    };

    /*  A value's points: appended under no lock, each whole before the count
        that publishes it. */
    struct PointRing
    {
        std::atomic<std::uint32_t> written;
        PointSlot points[pointsPerLayer];
    };

    /*  ONE VIDEO RUN. What it is - written under `seq` (odd while the engine
        writes it) when it comes up - and then only appended to: a point at a
        time, published by `pointsWritten` with release, and its removal. A
        slot is `used` from its show to the engine's letting it go, which is
        after its removal has passed. */
    struct Layer
    {
        std::atomic<std::uint32_t> seq;
        std::atomic<std::uint32_t> used;
        char id[idChars];
        char canvas[idChars];
        std::atomic<std::int32_t> layer;
        std::atomic<std::uint64_t> order;
        std::atomic<std::uint32_t> source;
        std::atomic<std::uint32_t> paint;
        std::atomic<std::uint32_t> blend;

        /*  A picture's whole path and its fit, and the geometry as the cue is
            written: where each moving value starts (§36). */
        char file[pathChars];
        std::atomic<std::uint32_t> fit;
        std::atomic<double> scale;
        std::atomic<double> offsetX;
        std::atomic<double> offsetY;
        std::atomic<double> rotation;
        std::atomic<std::uint32_t> flipH;
        std::atomic<std::uint32_t> flipV;

        /*  A blur cue's radius where its moving value starts (namespace draft 61). */
        std::atomic<double> blur;

        /*  Its grade, written with what it is: four numbers and the three
            baked tables (Grade.h). */
        std::atomic<double> contrast;
        std::atomic<double> saturation;
        std::atomic<double> gamma;
        std::atomic<double> hue;
        std::atomic<std::uint32_t> hasCurves;
        std::uint8_t tables[3][256];

        /*  Whether its own alpha is read, and its key (Key.h; namespace
            draft 61), written with what it is. */
        std::atomic<std::uint32_t> useAlpha;
        std::atomic<std::uint32_t> keyMode;
        std::atomic<std::uint32_t> keyColour;
        std::atomic<std::uint32_t> keyInvert;
        std::atomic<double> keyLevel;
        std::atomic<double> keySoftness;
        std::atomic<double> keySpill;

        /*  A TEXT CUE'S WORDS AND THEIR STYLE (TextLook.h; namespace draft 61),
            written with what it is: the words as shown, a slide's worth. */
        char words[wordsBytes];
        char font[nameChars];
        std::atomic<double> fontSize;
        std::atomic<double> lineSpacing;
        std::atomic<double> wrap;
        std::atomic<double> outline;
        std::atomic<double> outlineBlur;
        std::atomic<std::uint32_t> outlineColour;
        std::atomic<std::uint32_t> textStyle;    ///< bold 1, italic 2, align << 2, alignV << 4, embolden 64, slant 128

        /*  THE FACE FILE OF A FAMILY THE SHOW CARRIES (namespace draft §62,
            AKZ): drawn from the file itself, never found by name. */
        char fontFile[pathChars];
        std::atomic<std::int32_t> fontFace;

        /*  A mask's outline (Mask.h), written with what it is. */
        std::atomic<std::int32_t> shapeCount;
        std::atomic<float> shapeFeather;
        std::atomic<std::uint32_t> shapeInvert;
        float shapeX[mask::maxPoints];
        float shapeY[mask::maxPoints];

        /*  A CAPTURE'S VIDEO INPUT, by identifier (§44, YC), and the insert
            a cue's picture goes through, if any (YE). */
        char input[idChars];
        char insert[idChars];

        PointRing rings[propertyCount];
        std::atomic<std::int64_t> removeAt;
    };

    struct Display
    {
        char name[nameChars];
        char id[nameChars];
        std::atomic<std::int32_t> x;
        std::atomic<std::int32_t> y;
        std::atomic<std::int32_t> width;
        std::atomic<std::int32_t> height;
        std::atomic<float> refreshHz;
    };

    struct OutputState
    {
        std::atomic<std::uint32_t> seq;
        char outputId[idChars];
        std::atomic<std::uint32_t> bound;
        char problem[textChars];

        /*  WHICH DISPLAY IS ITS OWN, and the name it was asked for by: read by
            nobody but the next renderer, when this one has died in the middle of
            a show (second reading, 2026-12-28). */
        char display[nameChars];
        char unit[nameChars];
        std::atomic<std::uint32_t> unitHow;         // `DisplaySeats::Seat::how`

        std::atomic<std::uint64_t> framesPresented;
        std::atomic<std::uint64_t> framesLate;
        std::atomic<float> jitterMs;

        /*  A CARD OUTPUT'S (§71): how long the card holds a frame, how much
            faster its clock runs than the sound's, its reference (0 none, 1
            locked, 2 unlocked) and its sound dropped or late. */
        std::atomic<float> latencyMs;
        std::atomic<float> skewPpm;
        std::atomic<std::uint32_t> reference;
        std::atomic<std::uint64_t> soundLate;
        std::atomic<std::uint64_t> soundSent;
    };

    /*  WHAT A VIDEO INPUT IS DOING TONIGHT (§44, YB), the renderer's side:
        whether pictures arrive, their size and rate, and why not. */
    struct InputState
    {
        std::atomic<std::uint32_t> seq;
        char inputId[idChars];
        std::atomic<std::uint32_t> connected;
        std::atomic<std::int32_t> width;
        std::atomic<std::int32_t> height;
        std::atomic<float> frameRate;
        char problem[textChars];

        /** A card input's: the format arriving, as its word (§71). */
        char format[idChars];
    };

    /*  WHAT A VIDEO INSERT IS DOING TONIGHT (§44, YE, YH): whether what comes
        back arrives, how often, how long since the last, and why a cue shows
        black. */
    struct InsertState
    {
        std::atomic<std::uint32_t> seq;
        char insertId[idChars];
        std::atomic<std::uint32_t> connected;
        std::atomic<float> frameRate;
        std::atomic<float> returnAge;
        char problem[textChars];
    };

    /*  ONE FILE TO READ AHEAD (namespace draft §48), the engine's side: its
        whole path, whether it is a movie, and for a movie the second GO will
        start it at and which way it plays. */
    struct PreparedFile
    {
        char path[pathChars];
        std::atomic<std::uint32_t> movie;
        std::atomic<double> seconds;
        std::atomic<std::int32_t> direction;
    };

    /*  WHAT THE RENDERER HOLDS OF ONE, its side: being read, ready to show at
        once, or failed - and why, in a few words. */
    enum class HeldState : std::uint32_t
    {
        none = 0,
        reading = 1,
        ready = 2,
        failed = 3
    };

    struct HeldFile
    {
        char path[pathChars];
        std::atomic<std::uint32_t> state;
        char problem[textChars];
    };

    struct Region
    {
        std::atomic<std::uint32_t> magic;
        std::atomic<std::uint32_t> version;
        std::atomic<std::uint32_t> layoutHash;

        //==============================================================================
        /** Engine to renderer: 1, leave. */
        std::atomic<std::uint32_t> shouldExit;

        Clock clock;
        Config config;
        Layer layers[maxLayers];

        /** Engine to renderer: each canvas's level (WT), by identifier. */
        CanvasLevel canvasLevels[maxCanvases];

        /*  Engine to renderer: the stills and movies to read ahead of GO -
            what the next GO starts, the focused list's first - under
            `preparedSeq` (VX; namespace draft §48). */
        std::atomic<std::uint32_t> preparedSeq;
        std::atomic<std::uint32_t> preparedCount;
        PreparedFile prepared[maxPrepared];

        //==============================================================================
        /** Renderer to engine: up, its windows made for the outputs it could bind. */
        std::atomic<std::uint32_t> ready;

        /** Renderer to engine: it could not come up, and `problem` says why. */
        std::atomic<std::uint32_t> failed;
        char problem[textChars];

        /** Renderer to engine: counted up while it is alive and answering. */
        std::atomic<std::uint64_t> heartbeat;

        /*  The displays this machine has, by the names the system gives them,
            under `displaysSeq` (odd while being written). */
        std::atomic<std::uint32_t> displaysSeq;
        std::atomic<std::uint32_t> displayCount;
        Display displays[maxDisplays];

        /*  Per output, in the configuration's order, each under its own `seq`:
            the output it is about (by identifier, since the configuration may
            have moved on since), bound or why not, and its frames. */
        OutputState outputs[maxOutputs];

        /*  `--no-window` only: the colour at the middle of each canvas, as
            0xRRGGBB, in the configuration's order, and the sample it is for -
            what a test asks instead of looking at a screen. */
        std::atomic<std::uint32_t> probeSeq;
        std::atomic<std::int64_t> probeSample;
        std::atomic<std::uint32_t> probe[maxCanvases];

        /*  Renderer to engine: what each layer and each canvas shows, as one
            colour (namespace draft §38, WR) - a DCA strip's ring. */
        Tint layerTints[maxLayers];
        Tint canvasTints[maxCanvases];

        /** Engine to renderer: 1 while a monitor window wants the canvases drawn (40). */
        std::atomic<std::uint32_t> previewWanted;

        /** Renderer to engine: each canvas, small, while it is wanted (40). */
        Preview previews[maxCanvases];

        /*  Renderer to engine (§44): each video input, in the configuration's
            order; and what other programs offer now, under `availableSeq` -
            the kind, a tab, the name, a line each. */
        InputState inputs[maxInputs];
        std::atomic<std::uint32_t> availableSeq;
        char available[availableChars];

        /*  Renderer to engine (§71): the DeckLink cards found, under
            `cardsSeq`, a line each as `videoOutput/cards` says them. */
        std::atomic<std::uint32_t> cardsSeq;
        char cards[cardsChars];

        /*  Renderer to engine (§72): what brings a picture in - cards' inputs
            and cameras - under `devicesSeq`, as `videoInput/devices` says it. */
        std::atomic<std::uint32_t> devicesSeq;
        char devices[cardsChars];

        /** Renderer to engine (§44, YE): each video insert, in the configuration's order. */
        InsertState inserts[maxInserts];

        /*  Renderer to engine (namespace draft §48): what it holds of the list
            above, in its order, under ONE `heldSeq` for the whole table - and
            `heldAnswers`, the `preparedSeq` it is the answer to, so an answer
            to an older list is never read as this one's. A renderer started
            again begins with none. */
        std::atomic<std::uint32_t> heldSeq;
        std::atomic<std::uint32_t> heldAnswers;
        std::atomic<std::uint32_t> heldCount;
        HeldFile held[maxPrepared];

        /*  THE PICKED CUE'S TILE (namespace draft §47, AAH). Engine to
            renderer: whether the monitor wants it, and the cue as it would be
            put up - a layer like any other, under its own `seq`, its opacity
            and its playhead one point each - its `serial` bumped with each new
            request. Renderer to engine: the tile, under its own `seq`, saying
            which request it answers. */
        std::atomic<std::uint32_t> tileWanted;
        std::atomic<std::uint32_t> tileSerial;
        Layer tileLayer;
        Tile tile;
    };

    static_assert (std::atomic<std::uint32_t>::is_always_lock_free
                     && std::atomic<std::int32_t>::is_always_lock_free
                     && std::atomic<std::int64_t>::is_always_lock_free
                     && std::atomic<std::uint64_t>::is_always_lock_free
                     && std::atomic<float>::is_always_lock_free
                     && std::atomic<double>::is_always_lock_free,
                   "two processes share these: a locking atomic would lock nothing across them");

    static_assert ((pointsPerLayer & (pointsPerLayer - 1)) == 0, "the ring wraps with a mask");

    constexpr std::size_t regionBytes() noexcept
    {
        constexpr std::size_t page = 4096;
        return (sizeof (Region) + page - 1) / page * page;
    }

    /** FNV-1a over everything the layout depends on. */
    constexpr std::uint32_t layoutHash() noexcept
    {
        std::uint32_t hash = 2166136261u;

        const auto mix = [&hash] (std::uint32_t value)
        {
            for (int i = 0; i < 4; ++i)
            {
                hash ^= (value >> (8 * i)) & 0xffu;
                hash *= 16777619u;
            }
        };

        mix (version);
        mix (static_cast<std::uint32_t> (sizeof (Region)));
        mix (static_cast<std::uint32_t> (sizeof (Layer)));
        mix (static_cast<std::uint32_t> (sizeof (Config)));
        mix (static_cast<std::uint32_t> (sizeof (Display)));
        mix (static_cast<std::uint32_t> (sizeof (OutputState)));
        mix (static_cast<std::uint32_t> (maxLayers));
        mix (pointsPerLayer);
        mix (static_cast<std::uint32_t> (sizeof (CanvasLevel)));
        mix (static_cast<std::uint32_t> (sizeof (Tint)));
        mix (static_cast<std::uint32_t> (sizeof (Zone)));
        mix (static_cast<std::uint32_t> (sizeof (Preview)));
        mix (static_cast<std::uint32_t> (sizeof (Tile)));
        mix (static_cast<std::uint32_t> (maxPrepared));
        mix (static_cast<std::uint32_t> (sizeof (PreparedFile)));
        mix (static_cast<std::uint32_t> (sizeof (HeldFile)));
        return hash;
    }

    inline bool looksValid (const Region& r) noexcept
    {
        return r.magic.load (std::memory_order_relaxed) == magic
            && r.version.load (std::memory_order_relaxed) == version
            && r.layoutHash.load (std::memory_order_relaxed) == layoutHash();
    }

    /*  Stamps a freshly zeroed region as this build's, the hash last with
        release, so a reader that sees the hash sees the rest. */
    inline void stamp (Region& r) noexcept
    {
        r.magic.store (magic, std::memory_order_relaxed);
        r.version.store (version, std::memory_order_relaxed);

        for (auto& layer : r.layers)
            layer.removeAt.store (notRemoved, std::memory_order_relaxed);

        //  Not held: a zeroed field would read "held at nought".
        r.clock.heldAt.store (-1, std::memory_order_relaxed);

        r.layoutHash.store (layoutHash(), std::memory_order_release);
    }

    //==============================================================================
    /*  TEXT IN A FIXED FIELD, cut to fit and NUL-ended, and read back up to the
        NUL. A name longer than the field is cut, never overrun. */
    inline void writeText (char* into, std::size_t size, std::string_view text) noexcept
    {
        const auto n = std::min (text.size(), size - 1);
        std::memcpy (into, text.data(), n);
        std::memset (into + n, 0, size - n);
    }

    inline std::string readText (const char* from, std::size_t size)
    {
        const auto* end = static_cast<const char*> (std::memchr (from, 0, size));
        return std::string (from, end != nullptr ? static_cast<std::size_t> (end - from) : size);
    }

    template <std::size_t N>
    void writeText (char (&into)[N], std::string_view text) noexcept   { writeText (into, N, text); }

    template <std::size_t N>
    std::string readText (const char (&from)[N])                        { return readText (from, N); }

    /*  A SEQUENCE LOCK'S TWO ENDS. The writer makes the count odd, writes,
        makes it even; a reader copies between two reads of an even, equal
        count, or tries again. The writer never waits for a reader.

        ODD, AND THEN THE NEXT EVEN - NOT "ONE MORE" TWICE (audit 2026-12-24,
        A31; namespace draft §191, BXE). The region outlives a renderer: one
        that is killed is started again on the same file. A renderer killed
        between these two calls - about one crash in thirteen hundred, by the
        time it spends there - left the count odd, and "one more" then made
        every write of the next renderer begin on an even count and end on an
        odd one: readable only while it was being written, which is to say
        unreadable, for as long as the show stayed open. Made odd whatever it
        was, and ended on the even after it, a count a dead writer left is put
        right by the first write of the one that follows. Until that write a
        reader is refused, as it should be: what is there was half written. */
    inline void beginWrite (std::atomic<std::uint32_t>& seq) noexcept
    {
        seq.store (seq.load (std::memory_order_relaxed) | 1u, std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_release);
    }

    inline void endWrite (std::atomic<std::uint32_t>& seq) noexcept
    {
        seq.store ((seq.load (std::memory_order_relaxed) | 1u) + 1u, std::memory_order_release);
    }

    template <typename Copy>
    bool readConsistent (const std::atomic<std::uint32_t>& seq, Copy copy, int attempts = 64)
    {
        for (int n = 0; n < attempts; ++n)
        {
            const auto before = seq.load (std::memory_order_acquire);

            if ((before & 1u) != 0)
                continue;

            copy();
            std::atomic_thread_fence (std::memory_order_acquire);

            if (seq.load (std::memory_order_relaxed) == before)
                return true;
        }

        return false;
    }

    //==============================================================================
    /*  THE CLOCK PAIR, the engine's side and the renderer's. */
    inline void writeClock (Region& r, std::int64_t sample, std::int64_t nanos, int sampleRate,
                            std::int64_t heldAt = -1) noexcept
    {
        beginWrite (r.clock.seq);
        r.clock.sample.store (sample, std::memory_order_relaxed);
        r.clock.nanos.store (nanos, std::memory_order_relaxed);
        r.clock.sampleRate.store (sampleRate, std::memory_order_relaxed);
        r.clock.heldAt.store (heldAt, std::memory_order_relaxed);
        endWrite (r.clock.seq);
    }

    /*  THE CANVASES' LEVELS (WT), the engine's side: slot `n` names canvas
        `id` at `factor`; an empty id empties the slot. */
    inline void writeCanvasLevel (Region& r, std::size_t n, std::string_view id, double factor) noexcept
    {
        if (n >= static_cast<std::size_t> (maxCanvases))
            return;

        auto& slot = r.canvasLevels[n];
        beginWrite (slot.seq);
        writeText (slot.id, id);
        slot.factor.store (factor, std::memory_order_relaxed);
        endWrite (slot.seq);
    }

    /*  And the renderer's: the level of canvas `id`, 1 when no slot names it
        - a show from before levels, or a canvas nobody has moved. */
    inline double canvasLevelOf (const Region& r, std::string_view id)
    {
        for (const auto& slot : r.canvasLevels)
        {
            char named[idChars] {};
            double factor = 1.0;

            if (! readConsistent (slot.seq, [&]
                                  {
                                      std::memcpy (named, slot.id, idChars);
                                      factor = slot.factor.load (std::memory_order_relaxed);
                                  }))
                continue;

            if (readText (named) == id && ! id.empty())
                return std::clamp (factor, 0.0, 1.0);
        }

        return 1.0;
    }

    /*  THE TINTS, the renderer's side: slot `n` names `id` at `rgb`; an empty
        id empties it. */
    inline void writeTint (Tint& slot, std::string_view id, std::uint32_t rgb) noexcept
    {
        beginWrite (slot.seq);
        writeText (slot.id, id);
        slot.rgb.store (rgb, std::memory_order_relaxed);
        endWrite (slot.seq);
    }

    /*  And the engine's: every slot that names something, as (id, 0xRRGGBB). */
    template <std::size_t N>
    std::vector<std::pair<std::string, std::uint32_t>> readTints (const Tint (&slots)[N])
    {
        std::vector<std::pair<std::string, std::uint32_t>> out;

        for (const auto& slot : slots)
        {
            char named[idChars] {};
            std::uint32_t rgb = 0;

            if (! readConsistent (slot.seq, [&]
                                  {
                                      std::memcpy (named, slot.id, idChars);
                                      rgb = slot.rgb.load (std::memory_order_relaxed);
                                  }))
                continue;

            if (auto id = readText (named); ! id.empty())
                out.emplace_back (std::move (id), rgb);
        }

        return out;
    }

    struct ClockReading
    {
        std::int64_t sample = -1;
        std::int64_t nanos = 0;
        int sampleRate = 0;
        std::int64_t heldAt = -1;
    };

    inline ClockReading readClock (const Region& r)
    {
        ClockReading out;

        readConsistent (r.clock.seq, [&]
        {
            out.sample = r.clock.sample.load (std::memory_order_relaxed);
            out.nanos = r.clock.nanos.load (std::memory_order_relaxed);
            out.sampleRate = r.clock.sampleRate.load (std::memory_order_relaxed);
            out.heldAt = r.clock.heldAt.load (std::memory_order_relaxed);
        });

        return out;
    }

    //==============================================================================
    /*  A VALUE'S POINTS AS THE RENDERER READS THEM, oldest first. */
    struct RingReading
    {
        std::uint32_t count = 0;
        Point points[pointsPerLayer];

        const Point* begin() const noexcept  { return points; }
        const Point* end() const noexcept    { return points + count; }
    };

    /*  A LAYER AS THE RENDERER COPIES IT: what it is, its points in the order
        they were placed - the last `pointsPerLayer` of them - and when it goes. */
    struct LayerReading
    {
        std::string id;
        std::string canvas;
        int layer = 0;
        std::uint64_t order = 0;
        Source source = Source::fill;
        std::uint32_t paint = 0;
        Blend blend = Blend::normal;
        std::string file;
        Fit fit = Fit::fit;
        double scale = 100.0;
        double offsetX = 0.0;
        double offsetY = 0.0;
        double rotation = 0.0;
        bool flipH = false;
        bool flipV = false;
        double blur = 20.0;
        Grade grade;
        bool useAlpha = true;
        Key key;
        TextLook text;
        mask::Shape shape;
        std::string input;
        std::string insert;
        std::int64_t removeAt = notRemoved;
        RingReading rings[propertyCount];

        const RingReading& ring (Property property) const noexcept
        {
            return rings[static_cast<std::size_t> (property)];
        }
    };

    /*  False for a free slot, or one the engine was rewriting all the while. */
    inline bool readLayer (const Layer& slot, LayerReading& out)
    {
        bool used = false;

        const auto consistent = readConsistent (slot.seq, [&]
        {
            used = slot.used.load (std::memory_order_relaxed) != 0;

            if (! used)
                return;

            out.id = readText (slot.id);
            out.canvas = readText (slot.canvas);
            out.layer = slot.layer.load (std::memory_order_relaxed);
            out.order = slot.order.load (std::memory_order_relaxed);
            out.source = static_cast<Source> (slot.source.load (std::memory_order_relaxed));
            out.paint = slot.paint.load (std::memory_order_relaxed);
            out.blend = static_cast<Blend> (slot.blend.load (std::memory_order_relaxed));
            out.file = readText (slot.file);
            out.fit = static_cast<Fit> (slot.fit.load (std::memory_order_relaxed));
            out.scale = slot.scale.load (std::memory_order_relaxed);
            out.offsetX = slot.offsetX.load (std::memory_order_relaxed);
            out.offsetY = slot.offsetY.load (std::memory_order_relaxed);
            out.rotation = slot.rotation.load (std::memory_order_relaxed);
            out.flipH = slot.flipH.load (std::memory_order_relaxed) != 0;
            out.flipV = slot.flipV.load (std::memory_order_relaxed) != 0;
            out.blur = slot.blur.load (std::memory_order_relaxed);
            out.grade.contrast = slot.contrast.load (std::memory_order_relaxed);
            out.grade.saturation = slot.saturation.load (std::memory_order_relaxed);
            out.grade.gamma = slot.gamma.load (std::memory_order_relaxed);
            out.grade.hue = slot.hue.load (std::memory_order_relaxed);
            out.grade.hasCurves = slot.hasCurves.load (std::memory_order_relaxed) != 0;

            for (std::size_t channel = 0; channel < 3; ++channel)
                std::memcpy (out.grade.tables[channel].data(), slot.tables[channel], 256);

            out.useAlpha = slot.useAlpha.load (std::memory_order_relaxed) != 0;
            out.key.mode = static_cast<KeyMode> (std::min (slot.keyMode.load (std::memory_order_relaxed), 3u));
            out.key.colour = slot.keyColour.load (std::memory_order_relaxed);
            out.key.invert = slot.keyInvert.load (std::memory_order_relaxed) != 0;
            out.key.level = slot.keyLevel.load (std::memory_order_relaxed);
            out.key.softness = slot.keySoftness.load (std::memory_order_relaxed);
            out.key.spill = slot.keySpill.load (std::memory_order_relaxed);

            out.text.words = readText (slot.words);
            out.text.font = readText (slot.font);
            out.text.fontSize = slot.fontSize.load (std::memory_order_relaxed);
            out.text.lineSpacing = slot.lineSpacing.load (std::memory_order_relaxed);
            out.text.wrap = slot.wrap.load (std::memory_order_relaxed);
            out.text.outline = slot.outline.load (std::memory_order_relaxed);
            out.text.outlineBlur = slot.outlineBlur.load (std::memory_order_relaxed);
            out.text.outlineColour = slot.outlineColour.load (std::memory_order_relaxed);

            const auto style = slot.textStyle.load (std::memory_order_relaxed);
            out.text.bold = (style & 1u) != 0;
            out.text.italic = (style & 2u) != 0;
            out.text.align = static_cast<TextAlign> (std::min ((style >> 2) & 3u, 2u));
            out.text.alignV = static_cast<TextAlignV> (std::min ((style >> 4) & 3u, 2u));
            out.text.embolden = (style & 64u) != 0;
            out.text.slant = (style & 128u) != 0;
            out.text.fontFile = readText (slot.fontFile);
            out.text.fontFace = std::max (0, slot.fontFace.load (std::memory_order_relaxed));

            out.shape.count = std::clamp (slot.shapeCount.load (std::memory_order_relaxed), 0, mask::maxPoints);
            out.shape.feather = slot.shapeFeather.load (std::memory_order_relaxed);
            out.shape.invert = slot.shapeInvert.load (std::memory_order_relaxed) != 0;
            std::memcpy (out.shape.x, slot.shapeX, sizeof (slot.shapeX));
            std::memcpy (out.shape.y, slot.shapeY, sizeof (slot.shapeY));
            out.input = readText (slot.input);
            out.insert = readText (slot.insert);
        });

        if (! consistent || ! used)
            return false;

        /*  THE POINTS, AFTER WHAT IT IS, a value at a time: each ring's last
            worth, oldest first. */
        for (int property = 0; property < propertyCount; ++property)
        {
            const auto& ring = slot.rings[property];
            auto& into = out.rings[property];

            const auto written = ring.written.load (std::memory_order_acquire);
            const auto count = std::min (written, pointsPerLayer);
            const auto first = written - count;

            for (std::uint32_t n = 0; n < count; ++n)
            {
                const auto& point = ring.points[(first + n) & (pointsPerLayer - 1)];
                into.points[n].sample = point.sample.load (std::memory_order_relaxed);
                into.points[n].value = point.value.load (std::memory_order_relaxed);
            }

            into.count = count;
        }

        out.removeAt = slot.removeAt.load (std::memory_order_acquire);
        return true;
    }

    /*  A SLOT AS ONE READER GOES ON SEEING IT: the last layer it read there whole,
        while the engine is writing the slot (proofread 2026-12-28, 03-pictures 6;
        the settings have had it since B124). A reading that fell inside a write
        was taken for no layer, and a still whose colour a hand was dragging was
        let go of, black until its file had been read again.

        THE SAME CUE'S ALONE. A slot let go of has no identifier left
        (`RegionSink::letGo`), so one that another cue is being written into, of
        this show or the next, is never taken for the one that was there; and it
        is forgotten once it is seen free. One a reader's thread, and a renderer
        started again starts with none. */
    class LayerKeeper
    {
    public:
        /** The layer there now, or null: a free slot, or one being written that holds nothing known. */
        const LayerReading* read (const Layer& slot)
        {
            if (slot.used.load (std::memory_order_acquire) != 0)
            {
                if (spare == nullptr)
                    spare = std::make_unique<LayerReading>();

                if (readLayer (slot, *spare))
                {
                    std::swap (last, spare);
                    return last.get();
                }

                if (last != nullptr && slot.used.load (std::memory_order_acquire) != 0 && readText (slot.id) == last->id)
                    return last.get();
            }

            last.reset();
            return nullptr;
        }

    private:
        std::unique_ptr<LayerReading> last, spare;
    };

    //==============================================================================
    /*  THE CONFIGURATION AS THE RENDERER COPIES IT. */
    struct CanvasReading
    {
        std::string id;
        int width = 1920;
        int height = 1080;
    };

    struct ZoneReading
    {
        std::string canvas;
        Blend blend = Blend::normal;
        double opacity = 1.0;       ///< 0..1
        Mesh mesh;
    };

    struct OutputReading
    {
        std::string id;
        std::string canvas;
        std::string name;
        std::string display;
        std::string displayId;
        bool enabled = true;
        bool testPattern = false;
        Mesh mesh;
        Cdl cdl;
        std::vector<ZoneReading> zones {};
        bool hidden = false;
        OutputKind kind = OutputKind::display;
        std::string sendName {};
        double frameRate = 60.0;

        /*  ITS ALIGNMENT GRID drawn over the picture (`videoOutput.grid`,
            §68, ANX): tonight's, as the test pattern is. Last, so the
            readings built in order above stay as they were. */
        bool grid = false;

        /*  A CARD OUTPUT'S (§71), after the grid for the same reason: the
            card, its format, its key, and the logical output channel each of
            the cable's channels carries, -1 for silence. */
        std::string card {};
        std::string videoMode = "1080p50";
        CardKey key = CardKey::off;
        std::vector<int> sound {};

        /*  Sent to other programs; and sent down a card's cable. */
        bool sends() const noexcept  { return kind != OutputKind::display && kind != OutputKind::card && kind != OutputKind::device; }
        bool toCard() const noexcept { return kind == OutputKind::card; }
    };

    struct InputReading
    {
        std::string id;
        OutputKind kind = OutputKind::ndi;
        std::string sender;
        bool enabled = true;
        std::string videoMode = "auto";
        bool holdLast = true;
    };

    /*  WHETHER AN INPUT'S NEWEST PICTURE IS DRAWN: always, but an NDI one that is
        lost and told not to keep its last (§198, BYA). The other kinds let go of
        theirs as they are lost. */
    inline bool inputDrawn (const InputReading& input, bool arriving) noexcept
    {
        return arriving || input.holdLast || input.kind != OutputKind::ndi;
    }

    struct InsertReading
    {
        std::string id;
        OutputKind kind = OutputKind::spout;
        std::string sendName;
        std::string returnSender;
    };

    struct ConfigReading
    {
        std::uint32_t seq = 0;
        std::vector<CanvasReading> canvases;
        std::vector<OutputReading> outputs;
        std::vector<InputReading> inputs {};
        std::vector<InsertReading> inserts {};
    };

    /*  THE FILES TO HAVE READY (namespace draft §48), the engine's side: the
        list, in its order, cut at the region's room. */
    inline void writePrepared (Region& r, const std::vector<Preload>& items) noexcept
    {
        beginWrite (r.preparedSeq);
        const auto count = std::min<std::size_t> (items.size(), maxPrepared);

        for (std::size_t n = 0; n < count; ++n)
        {
            auto& slot = r.prepared[n];
            writeText (slot.path, items[n].path);
            slot.movie.store (items[n].movie ? 1u : 0u, std::memory_order_relaxed);
            slot.seconds.store (items[n].seconds, std::memory_order_relaxed);
            slot.direction.store (items[n].direction < 0 ? -1 : 1, std::memory_order_relaxed);
        }

        r.preparedCount.store (static_cast<std::uint32_t> (count), std::memory_order_relaxed);
        endWrite (r.preparedSeq);
    }

    /*  And the renderer's: the list, and the `preparedSeq` it was read under -
        what the answer below names as its question. False where every try fell
        inside a write, and then both are left as they were, to be asked again
        (proofread 2026-12-28, 03-pictures 6): taken for an empty list, it had
        everything read ahead let go of. */
    inline bool readPrepared (const Region& r, std::vector<Preload>& items, std::uint32_t& readUnder)
    {
        std::vector<Preload> out;
        std::uint32_t under = 0;

        const auto whole = readConsistent (r.preparedSeq, [&]
        {
            out.clear();
            under = r.preparedSeq.load (std::memory_order_relaxed);
            const auto count = std::min<std::uint32_t> (r.preparedCount.load (std::memory_order_relaxed), maxPrepared);

            for (std::uint32_t n = 0; n < count; ++n)
            {
                const auto& slot = r.prepared[n];
                Preload item;
                item.path = readText (slot.path);
                item.movie = slot.movie.load (std::memory_order_relaxed) != 0;
                item.seconds = slot.seconds.load (std::memory_order_relaxed);
                item.direction = slot.direction.load (std::memory_order_relaxed) < 0 ? -1 : 1;
                out.push_back (std::move (item));
            }
        });

        if (! whole)
            return false;

        items = std::move (out);
        readUnder = under;
        return true;
    }

    /** The same, empty where it could not be read. */
    inline std::vector<Preload> readPrepared (const Region& r, std::uint32_t* readUnder = nullptr)
    {
        std::vector<Preload> items;
        std::uint32_t under = 0;
        readPrepared (r, items, under);

        if (readUnder != nullptr)
            *readUnder = under;

        return items;
    }

    /*  WHAT THE RENDERER HOLDS (namespace draft §48), both sides: a path, its
        state, and why when it failed. */
    struct HeldReading
    {
        std::string path;
        HeldState state = HeldState::none;
        std::string problem {};
    };

    inline void writeHeld (Region& r, std::uint32_t answers, const std::vector<HeldReading>& held) noexcept
    {
        beginWrite (r.heldSeq);
        const auto count = std::min<std::size_t> (held.size(), maxPrepared);

        for (std::size_t n = 0; n < count; ++n)
        {
            writeText (r.held[n].path, held[n].path);
            r.held[n].state.store (static_cast<std::uint32_t> (held[n].state), std::memory_order_relaxed);
            writeText (r.held[n].problem, held[n].problem);
        }

        r.heldCount.store (static_cast<std::uint32_t> (count), std::memory_order_relaxed);
        r.heldAnswers.store (answers, std::memory_order_relaxed);
        endWrite (r.heldSeq);
    }

    /*  The engine's: false when the table could not be read whole. */
    inline bool readHeld (const Region& r, std::vector<HeldReading>& out, std::uint32_t& answers)
    {
        return readConsistent (r.heldSeq, [&]
        {
            out.clear();
            answers = r.heldAnswers.load (std::memory_order_relaxed);
            const auto count = std::min<std::uint32_t> (r.heldCount.load (std::memory_order_relaxed), maxPrepared);

            for (std::uint32_t n = 0; n < count; ++n)
            {
                const auto state = r.held[n].state.load (std::memory_order_relaxed);

                out.push_back ({ readText (r.held[n].path),
                                 state <= static_cast<std::uint32_t> (HeldState::failed) ? static_cast<HeldState> (state)
                                                                                        : HeldState::none,
                                 readText (r.held[n].problem) });
            }
        });
    }

    inline bool readConfig (const Region& r, ConfigReading& out)
    {
        return readConsistent (r.config.seq, [&]
        {
            out.seq = r.config.seq.load (std::memory_order_relaxed);
            out.canvases.clear();
            out.outputs.clear();

            const auto canvases = std::min<std::uint32_t> (r.config.canvasCount.load (std::memory_order_relaxed),
                                                           maxCanvases);

            for (std::uint32_t n = 0; n < canvases; ++n)
            {
                const auto& c = r.config.canvases[n];
                out.canvases.push_back ({ readText (c.id), c.width.load (std::memory_order_relaxed),
                                          c.height.load (std::memory_order_relaxed) });
            }

            const auto outputs = std::min<std::uint32_t> (r.config.outputCount.load (std::memory_order_relaxed),
                                                          maxOutputs);

            for (std::uint32_t n = 0; n < outputs; ++n)
            {
                const auto& o = r.config.outputs[n];
                OutputReading entry { readText (o.id), readText (o.canvas), readText (o.name),
                                      readText (o.display), readText (o.displayId),
                                      o.enabled.load (std::memory_order_relaxed) != 0,
                                      o.testPattern.load (std::memory_order_relaxed) != 0, {}, {}, {},
                                      o.hidden.load (std::memory_order_relaxed) != 0 };

                entry.grid = o.grid.load (std::memory_order_relaxed) != 0;
                entry.mesh.columns = std::clamp (static_cast<int> (o.meshColumns.load (std::memory_order_relaxed)), 2, Mesh::maxPoints);
                entry.mesh.rows = std::clamp (static_cast<int> (o.meshRows.load (std::memory_order_relaxed)), 2, Mesh::maxPoints);
                const auto points = static_cast<std::size_t> (entry.mesh.columns * entry.mesh.rows);
                entry.mesh.x.assign (o.meshX, o.meshX + points);
                entry.mesh.y.assign (o.meshY, o.meshY + points);
                entry.cdl = Cdl::from (std::vector<double> (o.cdl, o.cdl + 10));
                entry.kind = storedKind (o.kind.load (std::memory_order_relaxed));
                entry.sendName = readText (o.sendName);
                entry.frameRate = std::clamp (o.frameRate.load (std::memory_order_relaxed), 1.0, 240.0);
                entry.card = readText (o.card);
                entry.videoMode = readText (o.videoMode);
                entry.key = static_cast<CardKey> (std::min<std::uint32_t> (o.key.load (std::memory_order_relaxed), 2u));

                const auto channels = std::min<std::uint32_t> (o.soundCount.load (std::memory_order_relaxed), maxCardChannels);

                for (std::uint32_t c = 0; c < channels; ++c)
                    entry.sound.push_back (o.sound[c].load (std::memory_order_relaxed));

                const auto zones = std::min<std::uint32_t> (o.zoneCount.load (std::memory_order_relaxed), maxZones);

                for (std::uint32_t z = 0; z < zones; ++z)
                {
                    const auto& in = o.zones[z];
                    ZoneReading zone;
                    zone.canvas = readText (in.canvas);
                    zone.blend = static_cast<Blend> (std::min<std::uint32_t> (in.blend.load (std::memory_order_relaxed), 3u));
                    zone.opacity = std::clamp (static_cast<double> (in.opacity.load (std::memory_order_relaxed)), 0.0, 1.0);
                    zone.mesh.columns = std::clamp (static_cast<int> (in.meshColumns.load (std::memory_order_relaxed)), 2, Mesh::maxPoints);
                    zone.mesh.rows = std::clamp (static_cast<int> (in.meshRows.load (std::memory_order_relaxed)), 2, Mesh::maxPoints);
                    const auto count = static_cast<std::size_t> (zone.mesh.columns * zone.mesh.rows);
                    zone.mesh.x.assign (in.meshX, in.meshX + count);
                    zone.mesh.y.assign (in.meshY, in.meshY + count);
                    entry.zones.push_back (std::move (zone));
                }

                out.outputs.push_back (std::move (entry));
            }

            out.inputs.clear();
            const auto inputs = std::min<std::uint32_t> (r.config.inputCount.load (std::memory_order_relaxed), maxInputs);

            for (std::uint32_t n = 0; n < inputs; ++n)
            {
                const auto& in = r.config.inputs[n];
                InputReading entry;
                entry.id = readText (in.id);
                entry.kind = storedKind (in.kind.load (std::memory_order_relaxed));
                entry.sender = readText (in.sender);
                entry.enabled = in.enabled.load (std::memory_order_relaxed) != 0;
                entry.videoMode = readText (in.videoMode);
                entry.holdLast = in.holdLast.load (std::memory_order_relaxed) != 0;
                out.inputs.push_back (std::move (entry));
            }

            out.inserts.clear();
            const auto inserts = std::min<std::uint32_t> (r.config.insertCount.load (std::memory_order_relaxed), maxInserts);

            for (std::uint32_t n = 0; n < inserts; ++n)
            {
                const auto& in = r.config.inserts[n];
                InsertReading entry;
                entry.id = readText (in.id);
                entry.kind = storedKind (in.kind.load (std::memory_order_relaxed));
                entry.sendName = readText (in.sendName);
                entry.returnSender = readText (in.returnSender);
                out.inserts.push_back (std::move (entry));
            }
        });
    }

    /*  THE ENGINE'S SIDE: the whole configuration, rewritten under the lock. */
    inline void writeConfig (Region& r, const std::vector<CanvasReading>& canvases,
                             const std::vector<OutputReading>& outputs,
                             const std::vector<InputReading>& inputs = {},
                             const std::vector<InsertReading>& inserts = {}) noexcept
    {
        beginWrite (r.config.seq);

        const auto canvasCount = std::min<std::size_t> (canvases.size(), maxCanvases);

        for (std::size_t n = 0; n < canvasCount; ++n)
        {
            auto& c = r.config.canvases[n];
            writeText (c.id, canvases[n].id);
            c.width.store (canvases[n].width, std::memory_order_relaxed);
            c.height.store (canvases[n].height, std::memory_order_relaxed);
        }

        r.config.canvasCount.store (static_cast<std::uint32_t> (canvasCount), std::memory_order_relaxed);

        const auto outputCount = std::min<std::size_t> (outputs.size(), maxOutputs);

        for (std::size_t n = 0; n < outputCount; ++n)
        {
            auto& o = r.config.outputs[n];
            writeText (o.id, outputs[n].id);
            writeText (o.canvas, outputs[n].canvas);
            writeText (o.name, outputs[n].name);
            writeText (o.display, outputs[n].display);
            writeText (o.displayId, outputs[n].displayId);
            o.enabled.store (outputs[n].enabled ? 1u : 0u, std::memory_order_relaxed);
            o.testPattern.store (outputs[n].testPattern ? 1u : 0u, std::memory_order_relaxed);
            o.grid.store (outputs[n].grid ? 1u : 0u, std::memory_order_relaxed);
            o.hidden.store (outputs[n].hidden ? 1u : 0u, std::memory_order_relaxed);
            o.kind.store (static_cast<std::uint32_t> (outputs[n].kind), std::memory_order_relaxed);
            writeText (o.sendName, outputs[n].sendName);
            o.frameRate.store (std::clamp (outputs[n].frameRate, 1.0, 240.0), std::memory_order_relaxed);
            writeText (o.card, outputs[n].card);
            writeText (o.videoMode, outputs[n].videoMode);
            o.key.store (static_cast<std::uint32_t> (outputs[n].key), std::memory_order_relaxed);

            const auto channels = std::min<std::size_t> (outputs[n].sound.size(), maxCardChannels);

            for (std::size_t c = 0; c < channels; ++c)
                o.sound[c].store (outputs[n].sound[c], std::memory_order_relaxed);

            o.soundCount.store (static_cast<std::uint32_t> (channels), std::memory_order_relaxed);

            /*  THE MESH, the identity when the show's is not a full grid. */
            const auto mesh = outputs[n].mesh.isValid() ? outputs[n].mesh : Mesh::identity();
            o.meshColumns.store (mesh.columns, std::memory_order_relaxed);
            o.meshRows.store (mesh.rows, std::memory_order_relaxed);
            std::copy (mesh.x.begin(), mesh.x.end(), o.meshX);
            std::copy (mesh.y.begin(), mesh.y.end(), o.meshY);

            const auto& cdl = outputs[n].cdl;

            for (int c = 0; c < 3; ++c)
            {
                o.cdl[c] = cdl.slope[c];
                o.cdl[3 + c] = cdl.offset[c];
                o.cdl[6 + c] = cdl.power[c];
            }

            o.cdl[9] = cdl.saturation;

            const auto zoneCount = std::min<std::size_t> (outputs[n].zones.size(), maxZones);

            for (std::size_t z = 0; z < zoneCount; ++z)
            {
                const auto& from = outputs[n].zones[z];
                auto& into = o.zones[z];
                writeText (into.canvas, from.canvas);
                into.blend.store (static_cast<std::uint32_t> (from.blend), std::memory_order_relaxed);
                into.opacity.store (static_cast<float> (std::clamp (from.opacity, 0.0, 1.0)), std::memory_order_relaxed);

                const auto zoneMesh = from.mesh.isValid() ? from.mesh : Mesh::identity();
                into.meshColumns.store (zoneMesh.columns, std::memory_order_relaxed);
                into.meshRows.store (zoneMesh.rows, std::memory_order_relaxed);
                std::copy (zoneMesh.x.begin(), zoneMesh.x.end(), into.meshX);
                std::copy (zoneMesh.y.begin(), zoneMesh.y.end(), into.meshY);
            }

            o.zoneCount.store (static_cast<std::uint32_t> (zoneCount), std::memory_order_relaxed);
        }

        r.config.outputCount.store (static_cast<std::uint32_t> (outputCount), std::memory_order_relaxed);

        const auto inputCount = std::min<std::size_t> (inputs.size(), maxInputs);

        for (std::size_t n = 0; n < inputCount; ++n)
        {
            auto& in = r.config.inputs[n];
            writeText (in.id, inputs[n].id);
            in.kind.store (static_cast<std::uint32_t> (inputs[n].kind), std::memory_order_relaxed);
            writeText (in.sender, inputs[n].sender);
            in.enabled.store (inputs[n].enabled ? 1u : 0u, std::memory_order_relaxed);
            writeText (in.videoMode, inputs[n].videoMode);
            in.holdLast.store (inputs[n].holdLast ? 1u : 0u, std::memory_order_relaxed);
        }

        r.config.inputCount.store (static_cast<std::uint32_t> (inputCount), std::memory_order_relaxed);

        const auto insertCount = std::min<std::size_t> (inserts.size(), maxInserts);

        for (std::size_t n = 0; n < insertCount; ++n)
        {
            auto& in = r.config.inserts[n];
            writeText (in.id, inserts[n].id);
            in.kind.store (static_cast<std::uint32_t> (inserts[n].kind), std::memory_order_relaxed);
            writeText (in.sendName, inserts[n].sendName);
            writeText (in.returnSender, inserts[n].returnSender);
        }

        r.config.insertCount.store (static_cast<std::uint32_t> (insertCount), std::memory_order_relaxed);
        endWrite (r.config.seq);
    }

    /*  THE RENDERER'S SIDE OF AN INSERT (§44, YE): slot `n` names `id`. */
    inline void writeInsertState (Region& r, std::size_t n, std::string_view id, bool connected, double frameRate,
                                  double returnAge, std::string_view problem) noexcept
    {
        if (n >= static_cast<std::size_t> (maxInserts))
            return;

        auto& state = r.inserts[n];
        beginWrite (state.seq);
        writeText (state.insertId, id);
        state.connected.store (connected ? 1u : 0u, std::memory_order_relaxed);
        state.frameRate.store (static_cast<float> (frameRate), std::memory_order_relaxed);
        state.returnAge.store (static_cast<float> (returnAge), std::memory_order_relaxed);
        writeText (state.problem, problem);
        endWrite (state.seq);
    }

    /*  THE RENDERER'S SIDE OF AN INPUT (§44, YB): slot `n` names `id`, and
        whether pictures arrive, their size and rate, and why not. */
    inline void writeInputState (Region& r, std::size_t n, std::string_view id, bool connected,
                                 int width, int height, double frameRate, std::string_view problem,
                                 std::string_view format = {}) noexcept
    {
        if (n >= static_cast<std::size_t> (maxInputs))
            return;

        auto& state = r.inputs[n];
        beginWrite (state.seq);
        writeText (state.inputId, id);
        state.connected.store (connected ? 1u : 0u, std::memory_order_relaxed);
        state.width.store (width, std::memory_order_relaxed);
        state.height.store (height, std::memory_order_relaxed);
        state.frameRate.store (static_cast<float> (frameRate), std::memory_order_relaxed);
        writeText (state.problem, problem);
        writeText (state.format, format);
        endWrite (state.seq);
    }

    /*  WHAT OTHER PROGRAMS OFFER (§44, YB): the kind, a tab, the name, a line
        each, cut at the region's room. */
    inline void writeAvailable (Region& r, std::string_view lines) noexcept
    {
        beginWrite (r.availableSeq);
        writeText (r.available, lines);
        endWrite (r.availableSeq);
    }

    inline std::string readAvailable (const Region& r)
    {
        std::string out;
        readConsistent (r.availableSeq, [&] { out = readText (r.available); });
        return out;
    }

    /*  THE DECKLINK CARDS FOUND (§71), as `videoOutput/cards` says them. */
    inline void writeCards (Region& r, std::string_view lines) noexcept
    {
        beginWrite (r.cardsSeq);
        writeText (r.cards, lines);
        endWrite (r.cardsSeq);
    }

    inline std::string readCards (const Region& r)
    {
        std::string out;
        readConsistent (r.cardsSeq, [&] { out = readText (r.cards); });
        return out;
    }

    /*  WHAT BRINGS A PICTURE IN (§72), as `videoInput/devices` says it. */
    inline void writeDevices (Region& r, std::string_view lines) noexcept
    {
        beginWrite (r.devicesSeq);
        writeText (r.devices, lines);
        endWrite (r.devicesSeq);
    }

    inline std::string readDevices (const Region& r)
    {
        std::string out;
        readConsistent (r.devicesSeq, [&] { out = readText (r.devices); });
        return out;
    }

    /*  A CARD OUTPUT'S STATE (§71), the renderer's side, slot `n`: written
        under the slot's own `seq` beside its frames. */
    inline void writeCardState (Region& r, std::size_t n, double latencyMs, double skewPpm, std::uint32_t reference,
                                std::uint64_t soundLate, std::uint64_t soundSent = 0) noexcept
    {
        if (n >= static_cast<std::size_t> (maxOutputs))
            return;

        auto& state = r.outputs[n];
        beginWrite (state.seq);
        state.latencyMs.store (static_cast<float> (latencyMs), std::memory_order_relaxed);
        state.skewPpm.store (static_cast<float> (skewPpm), std::memory_order_relaxed);
        state.reference.store (std::min (reference, 2u), std::memory_order_relaxed);
        state.soundLate.store (soundLate, std::memory_order_relaxed);
        state.soundSent.store (soundSent, std::memory_order_relaxed);
        endWrite (state.seq);
    }
}

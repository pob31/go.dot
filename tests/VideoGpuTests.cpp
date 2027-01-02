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

/*  THE RENDERER ON EACH SYSTEM'S OWN GRAPHICS (namespace draft §44, R.1): the
    pixels the GPU draws, read back and held to the reference compositor
    (Compositor.h) - so the rules of the picture stay written once, in
    arithmetic, and the shaders are checked against them rather than trusted.

    Drawn on the system's software rasteriser - WARP on Windows, llvmpipe on
    Linux - so CI's machines, which have no graphics card, draw what a booth's
    would. macOS has none: there the cases run where a Metal device is, and say
    so where it is not. On Windows a device is required, since WARP always is.
*/

#include <3rd_party/doctest/tracktion_doctest.hpp>

#include <wfg/engine/video/Compositor.h>
#include <wfg/engine/video/Grade.h>
#include <wfg/engine/video/Key.h>
#include <wfg/engine/video/Mapping.h>
#include <wfg/engine/video/VideoRegion.h>
#include <wfg/engine/video/render/Card.h>
#include <wfg/engine/video/render/Gpu.h>
#include <wfg/engine/video/render/Painter.h>

#include <juce_cryptography/juce_cryptography.h>
#include <juce_graphics/juce_graphics.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <thread>
#include <vector>

using namespace wfg;

namespace
{
    namespace region = video::region;

    /*  THE DEVICE FOR ONE CASE, let go at its end - or none, said, where the
        system has nothing to draw with. */
    struct Device
    {
        Device()
        {
            /*  WFG_GPU_HARDWARE=1 draws on the machine's own card instead -
                how a booth's driver is checked against the reference. */
            video::gpu::OpenOptions options;
            options.software = juce::SystemStats::getEnvironmentVariable ("WFG_GPU_HARDWARE", {}) != "1";

           #if JUCE_WINDOWS
            open = video::gpu::open (options, why);

            if (open)
                MESSAGE ("drawing on " << video::gpu::describe());

            REQUIRE_MESSAGE (open, why);
           #else
            /*  A HOSTED RUNNER HAS NO DEVICE TO DRAW ON (2026-10-08, CI run
                37767336164): Mesa's llvmpipe on the GitHub Linux runner runs out
                of memory as the first case starts ("LLVM ERROR: out of memory",
                "Buffer allocation failed", in a process of its own - so the
                runner, not the run), and the macOS runner's "Apple Paravirtual
                device" will not compile the shaders
                (METAL_SHADER_COMPILATION_FAILED). Neither is a booth's device,
                and both aborted the case. On a hosted runner the cases are
                passed over, said, as on a machine with nothing to draw on; WARP
                on Windows is drawn on there as everywhere, and a machine of
                somebody's own - the NUC with llvmpipe included - still draws. */
            if (juce::SystemStats::getEnvironmentVariable ("GITHUB_ACTIONS", {}) == "true")
                why = "a hosted runner, whose software and virtual devices cannot compile the shaders";
            else
                open = video::gpu::open (options, why);

            if (open)
                MESSAGE ("drawing on " << video::gpu::describe());
            else
                MESSAGE ("no device to draw on here (" << why << "): the GPU's pixels are not checked on this machine");
           #endif
        }

        ~Device()
        {
            video::gpu::close();
        }

        bool open = false;
        std::string why;
    };

    /*  A TEST'S PICTURES AND FRAMES, made up, and the same pictures as the
        reference compositor reads them - nearest pixel, straight colour, as
        the renderer's own sampler does. */
    struct Pictures final : video::render::Sources, video::PictureSampler
    {
        juce::Image picture (const std::string& path, std::uint64_t& version) const override
        {
            const auto found = images.find (path);
            version = 1;
            return found != images.end() ? found->second : juce::Image {};
        }

        std::shared_ptr<const video::render::MovieFrame> movieFrame (const std::string& path, double) const override
        {
            const auto found = frames.find (path);
            return found != frames.end() ? found->second : nullptr;
        }

        bool sizeOf (const std::string& path, int& width, int& height) const override
        {
            const auto found = images.find (path);

            if (found == images.end())
                return false;

            width = found->second.getWidth();
            height = found->second.getHeight();
            return true;
        }

        bool colourAt (const std::string& path, double u, double v,
                       double& red, double& green, double& blue, double& alpha) const override
        {
            const auto found = images.find (path);

            if (found == images.end())
                return false;

            const auto& image = found->second;
            const auto x = std::clamp (static_cast<int> (u * image.getWidth()), 0, image.getWidth() - 1);
            const auto y = std::clamp (static_cast<int> ((1.0 - v) * image.getHeight()), 0, image.getHeight() - 1);
            const auto colour = image.getPixelAt (x, y);
            red = colour.getRed();
            green = colour.getGreen();
            blue = colour.getBlue();
            alpha = colour.getFloatAlpha();
            return true;
        }

        /*  A TEXT LAYER'S WORDS (namespace draft 61), made up, by layer: the
            same drawing both sides read, the reference nearest pixel. */
        video::render::TextPicture text (const std::string& layerId) const override
        {
            const auto found = texts.find (layerId);
            return found != texts.end() ? found->second : video::render::TextPicture {};
        }

        bool textAt (const region::LayerReading& layer, double u, double v,
                     double& red, double& green, double& blue, double& alpha) const override
        {
            const auto found = texts.find (layer.id);

            if (found == texts.end() || ! found->second.image.isValid())
                return false;

            const auto& shown = found->second;
            const auto fx = u, fy = 1.0 - v;

            if (fx < shown.x0 || fx >= shown.x1 || fy < shown.y0 || fy >= shown.y1)
                return false;

            const auto& image = shown.image;
            const auto x = std::clamp (static_cast<int> ((fx - shown.x0) / (shown.x1 - shown.x0) * image.getWidth()),
                                       0, image.getWidth() - 1);
            const auto y = std::clamp (static_cast<int> ((fy - shown.y0) / (shown.y1 - shown.y0) * image.getHeight()),
                                       0, image.getHeight() - 1);
            const auto colour = image.getPixelAt (x, y);
            red = colour.getRed();
            green = colour.getGreen();
            blue = colour.getBlue();
            alpha = colour.getFloatAlpha();
            return true;
        }

        std::map<std::string, juce::Image> images;
        std::map<std::string, std::shared_ptr<const video::render::MovieFrame>> frames;
        std::map<std::string, video::render::TextPicture> texts;
    };

    region::LayerReading layerOf (const std::string& id, region::Source source, double opacity, std::uint64_t order)
    {
        region::LayerReading layer;
        layer.id = id;
        layer.canvas = "C1";
        layer.order = order;
        layer.source = source;
        layer.rings[static_cast<int> (video::Property::opacity)].count = 1;
        layer.rings[static_cast<int> (video::Property::opacity)].points[0] = { 0, opacity };
        return layer;
    }

    /*  A GENTLE PICTURE: a gradient, so the GPU's smooth sampling and the
        reference's nearest pixel differ by less than a step anywhere - and a
        see-through corner. */
    juce::Image gradientPicture (int width, int height)
    {
        juce::Image image (juce::Image::ARGB, width, height, true, juce::SoftwareImageType());

        for (int y = 0; y < height; ++y)
            for (int x = 0; x < width; ++x)
            {
                const auto alpha = x < width / 4 && y < height / 4 ? 0.5f : 1.0f;
                image.setPixelAt (x, y, juce::Colour (static_cast<std::uint8_t> (60 + 3 * x),
                                                      static_cast<std::uint8_t> (200 - 2 * y),
                                                      static_cast<std::uint8_t> (90 + x + y), alpha));
            }

        return image;
    }

    struct Comparison
    {
        int pixels = 0;
        int far = 0;            ///< pixels off by more than the tolerance
        double worst = 0.0;
        double mean = 0.0;
    };

    /*  THE GPU'S PICTURE (floats 0..1, rows from the top) against what
        `expected` says each pixel's middle is, in 0..255. */
    template <typename Expected>
    Comparison compare (const std::vector<float>& rgba, int width, int height, double tolerance, Expected&& expected)
    {
        Comparison result;
        double total = 0.0;

        for (int row = 0; row < height; ++row)
            for (int column = 0; column < width; ++column)
            {
                const auto want = expected (column, row);
                const auto* got = rgba.data() + 4 * (static_cast<std::size_t> (row) * static_cast<std::size_t> (width)
                                                     + static_cast<std::size_t> (column));
                double off = 0.0;

                for (int channel = 0; channel < 3; ++channel)
                {
                    const auto wanted = static_cast<double> ((want >> (16 - 8 * channel)) & 0xffu);
                    off = std::max (off, std::abs (static_cast<double> (got[channel]) * 255.0 - wanted));
                }

                ++result.pixels;
                total += off;
                result.worst = std::max (result.worst, off);

                if (off > tolerance)
                    ++result.far;
            }

        result.mean = total / std::max (1, result.pixels);
        return result;
    }

    /*  `layers` composited on the GPU and by the reference, pixel by pixel. */
    Comparison drawAndCompare (const Pictures& pictures, const std::vector<region::LayerReading>& layers, double level)
    {
        constexpr int width = 160, height = 90;
        constexpr std::int64_t sample = 1000;

        region::ConfigReading config;
        config.canvases.push_back ({ "C1", width, height });

        std::vector<float> rgba;
        int readWidth = 0, readHeight = 0;

        {
            video::render::Painter painter (pictures);
            std::string why;
            REQUIRE_MESSAGE (painter.make (why), why);

            painter.beginFrame (config, layers, [level] (const std::string&) { return level; });
            CHECK (painter.canvas ("C1", sample).id != SG_INVALID_ID);
            CHECK (painter.canvas ("nowhere", sample).id == SG_INVALID_ID);
            sg_commit();

            REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, readWidth, readHeight));
            painter.endFrame();
        }

        REQUIRE (readWidth == width);
        REQUIRE (readHeight == height);

        std::vector<const region::LayerReading*> stack;

        for (const auto& layer : layers)
            stack.push_back (&layer);

        return compare (rgba, width, height, 6.0, [&] (int column, int row)
        {
            const auto x = (column + 0.5) - width / 2.0;
            const auto y = height / 2.0 - (row + 0.5);
            return video::scaledColour (video::colourAt (stack, sample, width, height, x, y, &pictures), level);
        });
    }

    /*  `layers` composited on the GPU and by the reference drawn whole
        (`compositeInto`) - which a blur cue needs (namespace draft 61). */
    Comparison drawAndCompareWhole (const Pictures& pictures, const std::vector<region::LayerReading>& layers)
    {
        constexpr int width = 160, height = 90;
        constexpr std::int64_t sample = 1000;

        region::ConfigReading config;
        config.canvases.push_back ({ "C1", width, height });

        std::vector<float> rgba;
        int readWidth = 0, readHeight = 0;

        {
            video::render::Painter painter (pictures);
            std::string why;
            REQUIRE_MESSAGE (painter.make (why), why);

            painter.beginFrame (config, layers, [] (const std::string&) { return 1.0; });
            CHECK (painter.canvas ("C1", sample).id != SG_INVALID_ID);
            sg_commit();

            REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, readWidth, readHeight));
            painter.endFrame();
        }

        REQUIRE (readWidth == width);
        REQUIRE (readHeight == height);

        std::vector<const region::LayerReading*> stack;

        for (const auto& layer : layers)
            stack.push_back (&layer);

        std::vector<double> whole;
        video::compositeInto (stack, sample, width, height, width, height, &pictures, whole);

        return compare (rgba, width, height, 6.0, [&] (int column, int row)
        {
            return video::colourIn (whole, column, row, width, 1.0);
        });
    }

    std::uint32_t rgbOf (const float* pixel) noexcept
    {
        const auto channel = [] (float value)
        {
            return static_cast<std::uint32_t> (std::clamp (std::lround (value * 255.0f), 0L, 255L));
        };

        return (channel (pixel[0]) << 16) | (channel (pixel[1]) << 8) | channel (pixel[2]);
    }
}

TEST_CASE ("video: the shader header was made from the shader source")
{
    /*  scripts/generate-shaders.py stamps the header with the SHA-256 of the
        source it translated: a shader edited and not translated again would
        otherwise build and draw the old one. */
    const juce::File root { juce::String (std::string (WFG_REPO_ROOT)) };
    const auto shaders = root.getChildFile ("src/wfg/engine/video/render/shaders");
    const auto source = shaders.getChildFile ("video.glsl").loadFileAsString().replace ("\r\n", "\n");
    const auto header = shaders.getChildFile ("video.glsl.h").loadFileAsString();

    REQUIRE (source.isNotEmpty());
    const auto bytes = source.toStdString();
    const auto hash = juce::SHA256 (bytes.data(), bytes.size()).toHexString().toStdString();
    const auto stamp = header.upToFirstOccurrenceOf ("\n", false, false).trim().toStdString();

    CHECK (stamp == "// source-sha256: " + hash);
}

TEST_CASE ("video gpu: each program and each way of laying draws alone, said as it goes")
{
    /*  ONE DRAW AT A TIME, each committed and read back before the next, and
        each said on the error stream before it is tried - so a driver that
        falls over on one of them (Mesa's llvmpipe ran out of memory on the
        Linux runner, 2026-10-08) is named by the line before the fall. */
    Device device;

    if (! device.open)
        return;

    const auto say = [] (const std::string& what)
    {
        std::fprintf (stderr, "video gpu: drawing %s\n", what.c_str());
        std::fflush (stderr);
    };

    say ("on " + video::gpu::describe());

    Pictures pictures;
    pictures.images["picture.png"] = gradientPicture (8, 6);

    video::render::Painter painter (pictures);
    std::string why;
    say ("nothing: the shaders made");
    REQUIRE_MESSAGE (painter.make (why), why);

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 16, 16 });

    std::vector<std::pair<std::string, region::LayerReading>> draws;

    for (const auto& [word, blend] : std::vector<std::pair<std::string, region::Blend>> {
             { "normal", region::Blend::normal }, { "add", region::Blend::add },
             { "screen", region::Blend::screen }, { "multiply", region::Blend::multiply } })
    {
        auto fill = layerOf ("L1", region::Source::fill, 1.0, 1);
        fill.paint = 0x808080u;
        fill.blend = blend;
        draws.push_back ({ "a fill, " + word, fill });
    }

    auto shown = layerOf ("L2", region::Source::picture, 1.0, 1);
    shown.file = "picture.png";
    draws.push_back ({ "a picture", shown });

    auto graded = shown;
    graded.grade.contrast = 120.0;
    draws.push_back ({ "a picture, graded", graded });

    auto shape = layerOf ("L3", region::Source::mask, 1.0, 1);
    shape.shape.count = 3;
    shape.shape.x[0] = 0.1f; shape.shape.y[0] = 0.1f;
    shape.shape.x[1] = 0.9f; shape.shape.y[1] = 0.1f;
    shape.shape.x[2] = 0.5f; shape.shape.y[2] = 0.9f;
    draws.push_back ({ "a mask", shape });

    std::int64_t sample = 100;

    for (const auto& [what, layer] : draws)
    {
        say (what);
        painter.beginFrame (config, { layer }, {});
        painter.canvas ("C1", ++sample);
        sg_commit();

        std::vector<float> rgba;
        int w = 0, h = 0;
        CHECK (video::gpu::readBack (painter.canvasImage ("C1"), rgba, w, h));
        painter.endFrame();
    }

    region::OutputReading output;
    output.id = "O1";
    output.canvas = "C1";
    output.cdl.slope[0] = 0.5;
    say ("an output through its warp, calibrated");
    painter.beginFrame (config, { draws.front().second }, {});
    painter.drawOutput (output, ++sample, painter.offscreenTarget ("O1", 16, 16, SG_PIXELFORMAT_RGBA8));
    sg_commit();
    std::vector<float> rgba;
    int w = 0, h = 0;
    CHECK (video::gpu::readBack (painter.offscreenImage ("O1"), rgba, w, h));
    painter.endFrame();
    say ("everything");
}

TEST_CASE ("video gpu: the GPU composites a canvas as the reference compositor says (R.1)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;
    pictures.images["picture.png"] = gradientPicture (40, 30);

    std::vector<region::LayerReading> layers;

    //  A ground.
    auto ground = layerOf ("L1", region::Source::fill, 1.0, 1);
    ground.paint = 0x204080u;
    layers.push_back (ground);

    //  A panel, scaled, moved and turned, see-through.
    auto panel = layerOf ("L2", region::Source::fill, 0.6, 2);
    panel.paint = 0xC03010u;
    panel.scale = 50.0;
    panel.offsetX = 20.0;
    panel.offsetY = -10.0;
    panel.rotation = 30.0;
    layers.push_back (panel);

    //  A picture, fitted, scaled, turned, screened, graded.
    auto shown = layerOf ("L3", region::Source::picture, 0.8, 3);
    shown.file = "picture.png";
    shown.scale = 80.0;
    shown.rotation = -15.0;
    shown.blend = region::Blend::screen;
    shown.grade.contrast = 120.0;
    shown.grade.saturation = 80.0;
    shown.grade.gamma = 1.2;
    shown.grade.hue = 20.0;
    layers.push_back (shown);

    //  A feathered triangle, added.
    auto triangle = layerOf ("L4", region::Source::mask, 0.5, 4);
    triangle.paint = 0x00FF00u;
    triangle.blend = region::Blend::add;
    triangle.shape.count = 3;
    triangle.shape.x[0] = 0.1f; triangle.shape.y[0] = 0.2f;
    triangle.shape.x[1] = 0.6f; triangle.shape.y[1] = 0.9f;
    triangle.shape.x[2] = 0.3f; triangle.shape.y[2] = 0.8f;
    triangle.shape.feather = 4.0f;
    layers.push_back (triangle);

    //  And one multiplied over all of it, half the canvas, flipped.
    auto gel = layerOf ("L5", region::Source::fill, 0.7, 5);
    gel.paint = 0xFFC080u;
    gel.blend = region::Blend::multiply;
    gel.fit = region::Fit::stretch;
    gel.scale = 60.0;
    gel.flipH = true;
    layers.push_back (gel);

    /*  EACH LAYER ALONE, then all of them: a fault is named by the layer
        that has it. */
    std::vector<std::pair<std::string, std::vector<region::LayerReading>>> scenes;

    //  Each over the ground: a blend over black would hide a layer not drawn.
    for (const auto& layer : layers)
        scenes.push_back ({ layer.id, layer.id == ground.id ? std::vector<region::LayerReading> { layer }
                                                            : std::vector<region::LayerReading> { ground, layer } });

    //  The picture plain - laid normally, ungraded - and graded alone.
    auto plain = shown;
    plain.blend = region::Blend::normal;
    plain.grade = video::Grade {};
    scenes.push_back ({ "the picture, plain", { ground, plain } });

    auto graded = shown;
    graded.blend = region::Blend::normal;
    scenes.push_back ({ "the picture, graded", { ground, graded } });

    scenes.push_back ({ "all, at a level of 0.9", layers });

    for (const auto& [name, scene] : scenes)
    {
        const auto level = scene.size() > 2 ? 0.9 : 1.0;
        const auto result = drawAndCompare (pictures, scene, level);

        /*  EDGES ASIDE: a pixel whose middle lies on a shape's very edge may
            fall either side on either; everywhere else the two agree within a
            few steps of 255 - the GPU's sampling is smooth where the
            reference's is the nearest pixel. */
        INFO (name << ": worst " << result.worst << ", mean " << result.mean << ", " << result.far
              << " of " << result.pixels << " pixels off by more than 6 on " << video::gpu::describe());
        CHECK (result.far * 100 <= result.pixels);
        CHECK (result.mean < 1.5);
    }
}

TEST_CASE ("video gpu: a picture keyed by brightness, as a shape and by a colour, and its alpha switched off, as the reference compositor says (§61)")
{
    Device device;

    if (! device.open)
        return;

    /*  A SCREEN BEHIND A SUBJECT, smooth everywhere so the GPU's smooth
        sampling and the reference's nearest pixel differ by less than a step:
        green on the left, warming to a skin tone on the right. */
    juce::Image screen (juce::Image::ARGB, 40, 30, true, juce::SoftwareImageType());

    for (int y = 0; y < 30; ++y)
        for (int x = 0; x < 40; ++x)
            screen.setPixelAt (x, y, juce::Colour (static_cast<std::uint8_t> (std::min (255, 6 * x)),
                                                   static_cast<std::uint8_t> (230 - 3 * x),
                                                   static_cast<std::uint8_t> (40 + 2 * y)));

    Pictures pictures;
    pictures.images["picture.png"] = gradientPicture (40, 30);
    pictures.images["screen.png"] = screen;

    auto ground = layerOf ("L1", region::Source::fill, 1.0, 1);
    ground.paint = 0x204080u;

    const auto picture = [] (const char* file)
    {
        auto layer = layerOf ("L2", region::Source::picture, 1.0, 2);
        layer.file = file;
        return layer;
    };

    std::vector<std::pair<std::string, region::LayerReading>> scenes;

    auto luma = picture ("picture.png");
    luma.key.mode = video::KeyMode::luma;
    scenes.push_back ({ "brightness, at its defaults", luma });

    auto turned = luma;
    turned.key.invert = true;
    turned.key.level = 40.0;
    turned.key.softness = 60.0;
    scenes.push_back ({ "brightness turned round, narrower", turned });

    auto graded = luma;
    graded.grade.contrast = 130.0;
    graded.grade.hue = 40.0;
    scenes.push_back ({ "brightness, then graded", graded });

    auto matte = picture ("picture.png");
    matte.key.mode = video::KeyMode::matte;
    matte.paint = 0xFF8000u;
    matte.grade.saturation = 0.0;       // a matte is not graded
    scenes.push_back ({ "a matte in its paint", matte });

    auto green = picture ("screen.png");
    green.key.mode = video::KeyMode::colour;
    scenes.push_back ({ "a green screen, at its defaults", green });

    auto tight = green;
    tight.key.level = 40.0;
    tight.key.softness = 30.0;
    tight.key.spill = 90.0;
    scenes.push_back ({ "a green screen, tighter, its spill taken off", tight });

    auto blue = picture ("screen.png");
    blue.key.mode = video::KeyMode::colour;
    blue.key.colour = 0x0000FFu;
    blue.key.spill = 70.0;
    scenes.push_back ({ "a blue key", blue });

    auto solid = picture ("picture.png");
    solid.useAlpha = false;
    scenes.push_back ({ "its alpha switched off", solid });

    for (const auto& [name, layer] : scenes)
    {
        const auto result = drawAndCompare (pictures, { ground, layer }, 1.0);

        INFO (name << ": worst " << result.worst << ", mean " << result.mean << ", " << result.far
              << " of " << result.pixels << " pixels off by more than 6 on " << video::gpu::describe());
        CHECK (result.far * 100 <= result.pixels);
        CHECK (result.mean < 1.5);
    }
}

TEST_CASE ("video gpu: a text cue's words drawn where they lie on the canvas's frame, moved, turned and flipped as a fill, as the reference says (§61)")
{
    Device device;

    if (! device.open)
        return;

    //  A drawing as the renderer makes one: a gradient, see-through at one end.
    Pictures pictures;
    pictures.texts["L2"] = video::render::TextPicture { gradientPicture (40, 30), 1, 0.2, 0.3, 0.7, 0.6 };

    auto ground = layerOf ("L1", region::Source::fill, 1.0, 1);
    ground.paint = 0x204080u;

    auto words = layerOf ("L2", region::Source::text, 0.9, 2);
    words.paint = 0xFFFFFFu;

    std::vector<std::pair<std::string, region::LayerReading>> scenes;
    scenes.push_back ({ "as drawn", words });

    auto moved = words;
    moved.offsetX = 15.0;
    moved.offsetY = -10.0;
    moved.scale = 80.0;
    scenes.push_back ({ "moved and scaled", moved });

    auto turned = words;
    turned.rotation = 25.0;
    scenes.push_back ({ "turned", turned });

    auto flipped = words;
    flipped.flipH = true;
    scenes.push_back ({ "flipped", flipped });

    for (const auto& [name, layer] : scenes)
    {
        const auto result = drawAndCompare (pictures, { ground, layer }, 1.0);

        INFO (name << ": worst " << result.worst << ", mean " << result.mean << ", " << result.far
              << " of " << result.pixels << " pixels off by more than 6 on " << video::gpu::describe());
        CHECK (result.far * 100 <= result.pixels);
        CHECK (result.mean < 1.5);
    }

    //  Not drawn yet: nothing, the ground showing.
    const auto none = drawAndCompare (Pictures {}, { ground, layerOf ("L3", region::Source::text, 1.0, 2) }, 1.0);
    CHECK (none.far == 0);
}

TEST_CASE ("video gpu: a blur cue blurs what lies beneath it as the reference says - its radii either side of each halving, its outline, its opacity, two of them, a layer above (§61, AKN, AKO)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;
    pictures.images["picture.png"] = gradientPicture (40, 30);

    //  BENEATH: a picture with a see-through corner, and a white triangle's hard edges over it.
    auto ground = layerOf ("L1", region::Source::fill, 1.0, 1);
    ground.paint = 0x204080u;

    auto shown = layerOf ("L2", region::Source::picture, 1.0, 2);
    shown.file = "picture.png";
    shown.scale = 80.0;

    auto triangle = layerOf ("L3", region::Source::mask, 1.0, 3);
    triangle.paint = 0xFFFFFFu;
    triangle.shape.count = 3;
    triangle.shape.x[0] = 0.1f; triangle.shape.y[0] = 0.2f;
    triangle.shape.x[1] = 0.6f; triangle.shape.y[1] = 0.9f;
    triangle.shape.x[2] = 0.3f; triangle.shape.y[2] = 0.8f;

    const auto blurOf = [] (const char* id, double radius, double opacity, std::uint64_t order)
    {
        auto blur = layerOf (id, region::Source::blur, opacity, order);
        blur.layer = 1;
        blur.blur = radius;
        return blur;
    };

    std::vector<std::pair<std::string, std::vector<region::LayerReading>>> scenes;

    //  Radii whose spreads (a third) sit either side of the halvings at 8 and 16 points.
    for (const auto radius : { 4.5, 12.0, 23.0, 26.0, 47.0, 50.0, 120.0 })
        scenes.push_back ({ "radius " + std::to_string (radius), { ground, shown, triangle, blurOf ("B1", radius, 1.0, 4) } });

    auto outlined = blurOf ("B1", 30.0, 1.0, 4);
    outlined.shape.count = 4;
    outlined.shape.x[0] = 0.2f; outlined.shape.y[0] = 0.1f;
    outlined.shape.x[1] = 0.8f; outlined.shape.y[1] = 0.1f;
    outlined.shape.x[2] = 0.8f; outlined.shape.y[2] = 0.6f;
    outlined.shape.x[3] = 0.2f; outlined.shape.y[3] = 0.6f;
    outlined.shape.feather = 6.0f;
    scenes.push_back ({ "inside a feathered outline", { ground, shown, triangle, outlined } });

    auto inverted = outlined;
    inverted.shape.invert = true;
    inverted.scale = 70.0;
    inverted.rotation = 20.0;
    scenes.push_back ({ "outside it, the outline moved and turned", { ground, shown, triangle, inverted } });

    scenes.push_back ({ "at half its opacity", { ground, shown, triangle, blurOf ("B1", 30.0, 0.5, 4) } });
    scenes.push_back ({ "two of them", { ground, shown, triangle, blurOf ("B1", 15.0, 1.0, 4), blurOf ("B2", 21.0, 1.0, 5) } });

    auto above = triangle;
    above.id = "L4";
    above.layer = 2;
    above.order = 6;
    above.paint = 0xC03010u;
    scenes.push_back ({ "a sharp layer above it", { ground, shown, triangle, blurOf ("B1", 30.0, 1.0, 4), above } });

    for (const auto& [name, layers] : scenes)
    {
        const auto result = drawAndCompareWhole (pictures, layers);

        INFO (name << ": worst " << result.worst << ", mean " << result.mean << ", " << result.far
              << " of " << result.pixels << " pixels off by more than 6 on " << video::gpu::describe());
        CHECK (result.far * 100 <= result.pixels);
        CHECK (result.mean < 1.5);
    }
}

TEST_CASE ("video gpu: an inverted mask moved and shrunk covers outside its moved frame too, as the reference does (§61, AKP)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;

    auto ground = layerOf ("L1", region::Source::fill, 1.0, 1);
    ground.paint = 0x204080u;

    auto spill = layerOf ("L2", region::Source::mask, 1.0, 2);
    spill.paint = 0xFFFFFFu;
    spill.shape.invert = true;
    spill.shape.count = 4;
    spill.shape.x[0] = 0.3f; spill.shape.y[0] = 0.3f;
    spill.shape.x[1] = 0.7f; spill.shape.y[1] = 0.3f;
    spill.shape.x[2] = 0.7f; spill.shape.y[2] = 0.7f;
    spill.shape.x[3] = 0.3f; spill.shape.y[3] = 0.7f;
    spill.scale = 50.0;
    spill.offsetX = 20.0;
    spill.rotation = 15.0;

    const auto result = drawAndCompare (pictures, { ground, spill }, 1.0);
    INFO ("worst " << result.worst << ", mean " << result.mean << ", " << result.far << " of " << result.pixels
          << " pixels off by more than 6 on " << video::gpu::describe());
    CHECK (result.far * 100 <= result.pixels);
    CHECK (result.mean < 1.5);
}

TEST_CASE ("video gpu: a movie's frame keyed by its green, and its alpha read or not (§61)")
{
    Device device;

    if (! device.open)
        return;

    //  Two preview frames, straight RGBA: all green; and a colour whose alpha is nought.
    const auto frameOf = [] (std::uint8_t r, std::uint8_t g, std::uint8_t b, std::uint8_t a)
    {
        auto frame = std::make_shared<video::render::MovieFrame>();
        frame->width = 6;
        frame->height = 4;
        frame->index = 0;

        for (int n = 0; n < 6 * 4; ++n)
            frame->rgba.insert (frame->rgba.end(), { r, g, b, a });

        return frame;
    };

    Pictures pictures;
    pictures.frames["green.mp4"] = frameOf (0, 255, 0, 255);
    pictures.frames["clear.mp4"] = frameOf (200, 100, 50, 0);

    std::vector<region::LayerReading> layers;

    const auto add = [&layers] (const char* canvas, const char* file, std::uint64_t order)
    {
        auto ground = layerOf (std::string ("G") + canvas, region::Source::fill, 1.0, order);
        ground.canvas = canvas;
        ground.paint = 0x0000FFu;
        layers.push_back (ground);

        auto movie = layerOf (std::string ("M") + canvas, region::Source::movie, 1.0, order + 1);
        movie.canvas = canvas;
        movie.file = file;
        movie.fit = region::Fit::stretch;
        layers.push_back (movie);
        return layers.size() - 1;
    };

    layers.reserve (6);
    layers[add ("C1", "green.mp4", 1)].key.mode = video::KeyMode::colour;
    add ("C2", "clear.mp4", 3);
    layers[add ("C3", "clear.mp4", 5)].useAlpha = false;

    region::ConfigReading config;

    for (const auto* canvas : { "C1", "C2", "C3" })
        config.canvases.push_back ({ canvas, 16, 16 });

    std::vector<float> keyed, clear, solid;
    int w = 0, h = 0;

    {
        video::render::Painter painter (pictures);
        std::string why;
        REQUIRE_MESSAGE (painter.make (why), why);

        painter.beginFrame (config, layers, {});

        for (const auto* canvas : { "C1", "C2", "C3" })
            painter.canvas (canvas, 100);

        sg_commit();

        REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), keyed, w, h));
        REQUIRE (video::gpu::readBack (painter.canvasImage ("C2"), clear, w, h));
        REQUIRE (video::gpu::readBack (painter.canvasImage ("C3"), solid, w, h));
        painter.endFrame();
    }

    const auto middleOf = [&w, &h] (const std::vector<float>& rgba)
    {
        return rgbOf (rgba.data() + 4 * (static_cast<std::size_t> (h / 2) * static_cast<std::size_t> (w)
                                         + static_cast<std::size_t> (w / 2)));
    };

    INFO ("keyed " << middleOf (keyed) << ", clear " << middleOf (clear) << ", solid " << middleOf (solid));
    CHECK (middleOf (keyed) == 0x0000FFu);      // the green keyed out to the blue beneath
    CHECK (middleOf (clear) == 0x0000FFu);      // its alpha read: nothing of it
    CHECK (middleOf (solid) == 0xC86432u);      // its alpha not read: its colour, solid
}

TEST_CASE ("video gpu: a playing picture's curves edited are drawn at once, its table made again (§47)")
{
    /*  A PLAYING CUE'S CURVES EDITED (namespace draft §47, AAE): the same
        layer, the same painter, two frames - its table uploaded for the first
        curve, and made again for the second. Each frame is held to the
        reference compositor, so a table kept from the first frame fails the
        second. */
    Device device;

    if (! device.open)
        return;

    Pictures pictures;
    pictures.images["picture.png"] = gradientPicture (40, 30);

    auto ground = layerOf ("L1", region::Source::fill, 1.0, 1);
    ground.paint = 0x204080u;

    auto shown = layerOf ("L2", region::Source::picture, 1.0, 2);
    shown.file = "picture.png";

    constexpr int width = 160, height = 90;
    constexpr std::int64_t sample = 1000;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", width, height });

    video::render::Painter painter (pictures);
    std::string why;
    REQUIRE_MESSAGE (painter.make (why), why);

    const auto frameWith = [&] (const std::vector<std::pair<double, double>>& red)
    {
        video::bakeCurves (shown.grade, {}, { red, {}, {} });

        const std::vector<region::LayerReading> layers { ground, shown };
        painter.beginFrame (config, layers, [] (const std::string&) { return 1.0; });
        CHECK (painter.canvas ("C1", sample).id != SG_INVALID_ID);
        sg_commit();

        std::vector<float> rgba;
        int readWidth = 0, readHeight = 0;
        REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, readWidth, readHeight));
        painter.endFrame();

        std::vector<const region::LayerReading*> stack { &layers[0], &layers[1] };

        return compare (rgba, width, height, 6.0, [&] (int column, int row)
        {
            const auto x = (column + 0.5) - width / 2.0;
            const auto y = height / 2.0 - (row + 0.5);
            return video::colourAt (stack, sample, width, height, x, y, &pictures);
        });
    };

    const auto halved = frameWith ({ { 0.0, 0.0 }, { 1.0, 0.5 } });
    INFO ("red halved: worst " << halved.worst << ", mean " << halved.mean);
    CHECK (halved.mean < 1.5);

    const auto inverted = frameWith ({ { 0.0, 1.0 }, { 1.0, 0.0 } });
    INFO ("red inverted: worst " << inverted.worst << ", mean " << inverted.mean);
    CHECK (inverted.mean < 1.5);
    CHECK (inverted.far * 100 <= inverted.pixels);
}

TEST_CASE ("video gpu: an output warps and calibrates the canvas once composited, and lays its zones (R.1)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;

    auto red = layerOf ("L1", region::Source::fill, 1.0, 1);
    red.paint = 0xC04020u;

    auto blue = layerOf ("L2", region::Source::fill, 1.0, 2);
    blue.canvas = "C2";
    blue.paint = 0x2060E0u;

    constexpr int width = 120, height = 60;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 64, 36 });
    config.canvases.push_back ({ "C2", 64, 36 });

    /*  THE OUTPUT: its canvas squeezed into the middle half across by its
        mesh, and calibrated - red's slope halved. */
    region::OutputReading output;
    output.id = "O1";
    output.canvas = "C1";
    output.mesh = video::Mesh::identity();
    output.mesh.x = { 0.25f, 0.75f, 0.25f, 0.75f };
    output.cdl.slope[0] = 0.5;

    /*  A SECOND OUTPUT with a zone: C2 over the left half, on top of C1. */
    region::OutputReading zoned;
    zoned.id = "O2";
    zoned.canvas = "C1";
    zoned.mesh = video::Mesh::identity();
    region::ZoneReading zone;
    zone.canvas = "C2";
    zone.mesh = video::Mesh::identity();
    zone.mesh.x = { 0.0f, 0.5f, 0.0f, 0.5f };
    zoned.zones.push_back (zone);

    std::vector<float> squeezed, laid;
    int w = 0, h = 0;

    {
        video::render::Painter painter (pictures);
        std::string why;
        REQUIRE_MESSAGE (painter.make (why), why);

        painter.beginFrame (config, { red, blue }, {});
        painter.drawOutput (output, 100, painter.offscreenTarget ("O1", width, height, SG_PIXELFORMAT_RGBA8));
        painter.drawOutput (zoned, 100, painter.offscreenTarget ("O2", width, height, SG_PIXELFORMAT_RGBA8));
        sg_commit();

        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O1"), squeezed, w, h));
        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O2"), laid, w, h));
        painter.endFrame();
    }

    REQUIRE (w == width);
    REQUIRE (h == height);

    const auto at = [stride = static_cast<std::size_t> (w)] (const std::vector<float>& rgba, int column, int row)
    {
        return rgbOf (rgba.data() + 4 * (static_cast<std::size_t> (row) * stride + static_cast<std::size_t> (column)));
    };

    const auto near = [] (std::uint32_t got, std::uint32_t want)
    {
        for (int shift : { 16, 8, 0 })
            if (std::abs (static_cast<int> ((got >> shift) & 0xffu) - static_cast<int> ((want >> shift) & 0xffu)) > 2)
                return false;

        return true;
    };

    //  Outside the middle half, nothing; inside it, the canvas, its red halved.
    CHECK (at (squeezed, 5, height / 2) == 0u);
    CHECK (at (squeezed, width - 5, height / 2) == 0u);
    INFO ("the middle reads " << at (squeezed, width / 2, height / 2));
    CHECK (near (at (squeezed, width / 2, height / 2), 0x604020u));

    //  The zone covers the left half; its own canvas shows on the right.
    CHECK (near (at (laid, 10, height / 2), 0x2060E0u));
    CHECK (near (at (laid, width - 10, height / 2), 0xC04020u));
}

TEST_CASE ("video gpu: an output packed as a card takes 10-bit YUV is the reference's, sample for sample (§71, DL.4)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;

    auto red = layerOf ("L1", region::Source::fill, 1.0, 1);
    red.paint = 0xC04020u;

    //  Not a multiple of six across, so a row ends inside a group of words.
    constexpr int width = 100, height = 6;
    const auto rowBytes = video::card::rowBytesFor (video::card::PixelFormat::yuv10, width);

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 64, 36 });

    //  The canvas squeezed into the middle half: black either side, so the
    //  chroma pairs straddle an edge somewhere.
    region::OutputReading output;
    output.id = "O1";
    output.canvas = "C1";
    output.mesh = video::Mesh::identity();
    output.mesh.x = { 0.25f, 0.75f, 0.25f, 0.75f };

    std::vector<float> rgba;
    std::vector<std::uint8_t> packed;
    int w = 0, h = 0, packedW = 0, packedH = 0;
    auto packedFormat = SG_PIXELFORMAT_NONE;

    {
        video::render::Painter painter (pictures);
        std::string why;
        REQUIRE_MESSAGE (painter.make (why), why);

        painter.beginFrame (config, { red }, {});
        painter.drawOutput (output, 100, painter.offscreenTarget ("O1", width, height, SG_PIXELFORMAT_RGBA16));
        REQUIRE (painter.packV210 ("O1", "V1", rowBytes / 4).id != SG_INVALID_ID);
        sg_commit();

        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O1"), rgba, w, h));
        REQUIRE (video::gpu::readBackBytes (painter.offscreenImage ("V1"), packed, packedW, packedH, packedFormat));
        painter.endFrame();
    }

    REQUIRE (w == width);
    REQUIRE (h == height);
    CHECK (packedW == rowBytes / 4);
    CHECK (packedH == height);
    CHECK (packedFormat == SG_PIXELFORMAT_RGBA8);

    //  The GPU's words against the CPU's from the same pixels: a 10-bit step
    //  at most, where the two round a half differently.
    const auto reference = video::card::packV210 (rgba.data(), w, h, rowBytes);
    REQUIRE (packed.size() == reference.size());

    int worst = 0;

    for (int y = 0; y < height; ++y)
        for (int i = 0; i < rowBytes / 4 * 3; ++i)
            worst = std::max (worst, std::abs (video::card::v210Sample (packed, rowBytes, y, i)
                                                - video::card::v210Sample (reference, rowBytes, y, i)));

    CHECK (worst <= 1);

    //  Black at the left edge, legal: Y 64, chroma at its middle, 512.
    CHECK (video::card::v210Sample (packed, rowBytes, 0, 1) == 64);
    CHECK (std::abs (video::card::v210Sample (packed, rowBytes, 0, 0) - 512) <= 1);

    //  The fill in the middle: pixel 50 is the third of the ninth group of
    //  six, its luma sample the group's sixth (Cb Y Cr Y Cb [Y]).
    const auto luma = 0.2126 * 192.0 / 255.0 + 0.7152 * 64.0 / 255.0 + 0.0722 * 32.0 / 255.0;
    CHECK (std::abs (video::card::v210Sample (packed, rowBytes, 3, 8 * 12 + 5) - static_cast<int> (std::floor (64.0 + 876.0 * luma + 0.5))) <= 2);
}

TEST_CASE ("video gpu: a keyed card output keeps its canvas's alpha, premultiplied, its level taking key and fill down together; a display's picture is as it was (§71, DL.5)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;

    //  A red fill at half its opacity, squeezed into the middle half across.
    auto red = layerOf ("L1", region::Source::fill, 0.5, 1);
    red.paint = 0xC04020u;

    constexpr int width = 80, height = 8;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 64, 36 });

    region::OutputReading display;
    display.id = "O1";
    display.canvas = "C1";
    display.mesh = video::Mesh::identity();
    display.mesh.x = { 0.25f, 0.75f, 0.25f, 0.75f };

    auto keyed = display;
    keyed.id = "O2";
    keyed.kind = region::OutputKind::card;
    keyed.key = region::CardKey::external;

    std::vector<float> shown, sent, dimmed;
    int w = 0, h = 0;

    {
        video::render::Painter painter (pictures);
        std::string why;
        REQUIRE_MESSAGE (painter.make (why), why);

        painter.beginFrame (config, { red }, {});
        painter.drawOutput (display, 100, painter.offscreenTarget ("O1", width, height, SG_PIXELFORMAT_RGBA8));
        painter.drawOutput (keyed, 100, painter.offscreenTarget ("O2", width, height, SG_PIXELFORMAT_RGBA8));
        sg_commit();
        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O1"), shown, w, h));
        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O2"), sent, w, h));
        painter.endFrame();

        //  The canvas at half its level (§38): the key goes down with the fill.
        painter.beginFrame (config, { red }, [] (const std::string&) { return 0.5; });
        painter.drawOutput (keyed, 100, painter.offscreenTarget ("O3", width, height, SG_PIXELFORMAT_RGBA8));
        sg_commit();
        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O3"), dimmed, w, h));
        painter.endFrame();
    }

    const auto at = [w] (const std::vector<float>& rgba, int x, int y, int c)
    {
        return rgba[(static_cast<std::size_t> (y) * static_cast<std::size_t> (w) + static_cast<std::size_t> (x)) * 4 + static_cast<std::size_t> (c)];
    };

    constexpr float step = 2.5f / 255.0f;
    const auto mid = width / 2, edge = 2, row = height / 2;

    //  THE DISPLAY: half the red over black, solid, black either side - as
    //  every display showed it before canvases were cleared see-through.
    CHECK (at (shown, mid, row, 0) == doctest::Approx (0.5f * 192.0f / 255.0f).epsilon (0.02));
    CHECK (at (shown, mid, row, 3) == doctest::Approx (1.0f));
    CHECK (at (shown, edge, row, 0) < step);
    CHECK (at (shown, edge, row, 3) == doctest::Approx (1.0f));

    //  THE KEY: the same colour, premultiplied, its alpha the fill's half;
    //  nothing either side - see-through, not black.
    for (int c = 0; c < 3; ++c)
        CHECK (std::abs (at (sent, mid, row, c) - at (shown, mid, row, c)) < step);

    CHECK (at (sent, mid, row, 3) == doctest::Approx (0.5f).epsilon (0.02));
    CHECK (at (sent, edge, row, 3) < step);
    CHECK (at (sent, edge, row, 0) < step);

    //  HALF THE LEVEL: a quarter's alpha, and the colour halved with it.
    CHECK (at (dimmed, mid, row, 3) == doctest::Approx (0.25f).epsilon (0.04));
    CHECK (at (dimmed, mid, row, 0) == doctest::Approx (0.5f * at (sent, mid, row, 0)).epsilon (0.04));
}

TEST_CASE ("video gpu: an output's alignment grid drawn white over its picture in the canvas's space, bent by its mesh and by each zone's (§68, ANX)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;

    auto dim = layerOf ("L1", region::Source::fill, 1.0, 1);
    dim.paint = 0x402010u;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 64, 36 });
    config.canvases.push_back ({ "C2", 64, 36 });

    /*  A 64 BY 36 CANVAS: lines a pixel wide, sixteen columns four pixels
        apart and nine rows - the first column at x 4, a cell's middle at 2. */
    region::OutputReading plain;
    plain.id = "O1";
    plain.canvas = "C1";
    plain.mesh = video::Mesh::identity();

    auto gridded = plain;
    gridded.id = "O2";
    gridded.grid = true;

    //  Squeezed into the middle half of a display twice as wide: the canvas at 32..96, a pixel to a pixel.
    auto squeezed = gridded;
    squeezed.id = "O3";
    squeezed.mesh.x = { 0.25f, 0.75f, 0.25f, 0.75f };

    //  A zone over the left half of a display twice as wide, its canvas a pixel to a pixel there.
    auto zoned = gridded;
    zoned.id = "O4";
    region::ZoneReading zone;
    zone.canvas = "C2";
    zone.mesh = video::Mesh::identity();
    zone.mesh.x = { 0.0f, 0.5f, 0.0f, 0.5f };
    zoned.zones.push_back (zone);

    std::vector<float> none, lined, bent, laid;
    int w = 0, h = 0, wideW = 0, wideH = 0;

    {
        video::render::Painter painter (pictures);
        std::string why;
        REQUIRE_MESSAGE (painter.make (why), why);

        painter.beginFrame (config, { dim }, {});
        painter.drawOutput (plain, 100, painter.offscreenTarget ("O1", 64, 36, SG_PIXELFORMAT_RGBA8));
        painter.drawOutput (gridded, 100, painter.offscreenTarget ("O2", 64, 36, SG_PIXELFORMAT_RGBA8));
        painter.drawOutput (squeezed, 100, painter.offscreenTarget ("O3", 128, 36, SG_PIXELFORMAT_RGBA8));
        painter.drawOutput (zoned, 100, painter.offscreenTarget ("O4", 128, 36, SG_PIXELFORMAT_RGBA8));
        sg_commit();

        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O1"), none, w, h));
        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O2"), lined, w, h));
        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O3"), bent, wideW, wideH));
        REQUIRE (video::gpu::readBack (painter.offscreenImage ("O4"), laid, wideW, wideH));
        painter.endFrame();
    }

    REQUIRE (w == 64);
    REQUIRE (h == 36);
    REQUIRE (wideW == 128);
    REQUIRE (wideH == 36);

    const auto at = [] (const std::vector<float>& rgba, int stride, int column, int row)
    {
        return rgbOf (rgba.data() + 4 * (static_cast<std::size_t> (row) * static_cast<std::size_t> (stride)
                                         + static_cast<std::size_t> (column)));
    };

    const auto near = [] (std::uint32_t got, std::uint32_t want)
    {
        for (int shift : { 16, 8, 0 })
            if (std::abs (static_cast<int> ((got >> shift) & 0xffu) - static_cast<int> ((want >> shift) & 0xffu)) > 4)
                return false;

        return true;
    };

    //  Off, the picture alone; on, a white line where the grid falls and the picture between.
    INFO ("off reads " << at (none, 64, 4, 6) << ", on " << at (lined, 64, 4, 6) << " and " << at (lined, 64, 2, 6));
    CHECK (near (at (none, 64, 4, 6), 0x402010u));
    CHECK (near (at (lined, 64, 4, 6), 0xFFFFFFu));
    CHECK (near (at (lined, 64, 0, 6), 0xFFFFFFu));
    CHECK (near (at (lined, 64, 2, 6), 0x402010u));

    //  Bent by the mesh: the outline and the first column moved with the canvas; nothing outside it.
    INFO ("squeezed reads " << at (bent, 128, 32, 6) << ", " << at (bent, 128, 36, 6) << ", " << at (bent, 128, 4, 6));
    CHECK (near (at (bent, 128, 32, 6), 0xFFFFFFu));
    CHECK (near (at (bent, 128, 36, 6), 0xFFFFFFu));
    CHECK (near (at (bent, 128, 34, 6), 0x402010u));
    CHECK (near (at (bent, 128, 4, 6), 0u));

    /*  ZONED: the zone's canvas grid through the zone's mesh - its first
        column at x 4 of the left half, where the output's own grid, stretched
        twice as wide, has none - and the own grid on the right. */
    INFO ("zoned reads " << at (laid, 128, 4, 6) << ", " << at (laid, 128, 6, 6) << ", " << at (laid, 128, 127, 6));
    CHECK (near (at (laid, 128, 4, 6), 0xFFFFFFu));
    CHECK (near (at (laid, 128, 6, 6), 0u));
    CHECK (near (at (laid, 128, 127, 6), 0xFFFFFFu));
}

TEST_CASE ("video gpu: a HAP frame is drawn still compressed, one upload for every output (R.1)")
{
    Device device;

    if (! device.open)
        return;

    /*  AN 8 BY 8 DXT1 FRAME of pure orange-red, 565: both block colours the
        same, every index nought. */
    auto frame = std::make_shared<video::render::MovieFrame>();
    frame->texture = video::hap::Texture::dxt1;
    frame->width = 8;
    frame->height = 8;
    frame->index = 0;

    const std::uint16_t colour565 = static_cast<std::uint16_t> ((31u << 11) | (16u << 5) | 0u);

    for (int block = 0; block < 4; ++block)
    {
        const std::uint8_t bytes[8] { static_cast<std::uint8_t> (colour565 & 0xffu), static_cast<std::uint8_t> (colour565 >> 8),
                                      static_cast<std::uint8_t> (colour565 & 0xffu), static_cast<std::uint8_t> (colour565 >> 8),
                                      0, 0, 0, 0 };
        frame->blocks.insert (frame->blocks.end(), bytes, bytes + 8);
    }

    Pictures pictures;
    pictures.frames["movie.mov"] = frame;

    auto shown = layerOf ("L1", region::Source::movie, 1.0, 1);
    shown.file = "movie.mov";
    shown.fit = region::Fit::stretch;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 32, 32 });

    std::vector<float> rgba;
    int w = 0, h = 0;

    {
        video::render::Painter painter (pictures);
        std::string why;
        REQUIRE_MESSAGE (painter.make (why), why);

        painter.beginFrame (config, { shown }, {});
        painter.canvas ("C1", 100);
        sg_commit();

        REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, w, h));
        painter.endFrame();
    }

    //  565's 16 of 63 green is 65 of 255.
    const auto middle = rgbOf (rgba.data() + 4 * (static_cast<std::size_t> (h / 2) * static_cast<std::size_t> (w)
                                                  + static_cast<std::size_t> (w / 2)));
    INFO ("the middle reads " << middle);
    CHECK (((middle >> 16) & 0xffu) >= 253u);
    CHECK (std::abs (static_cast<int> ((middle >> 8) & 0xffu) - 65) <= 2);
    CHECK ((middle & 0xffu) <= 2u);
}

namespace
{
    //  An 8 by 8 plain Hap frame, every block these eight bytes.
    std::shared_ptr<video::render::MovieFrame> dxt1Frame (int index, const std::array<std::uint8_t, 8>& block)
    {
        auto frame = std::make_shared<video::render::MovieFrame>();
        frame->texture = video::hap::Texture::dxt1;
        frame->width = 8;
        frame->height = 8;
        frame->index = index;

        for (int n = 0; n < 4; ++n)
            frame->blocks.insert (frame->blocks.end(), block.begin(), block.end());

        return frame;
    }

    //  Both colours 565's pure red, every index nought.
    constexpr std::array<std::uint8_t, 8> redBlock { 0x00, 0xF8, 0x00, 0xF8, 0, 0, 0, 0 };
}

TEST_CASE ("video previews: a movie whose next frame is not read yet keeps its layer's last, and no other layer's (proofread 2026-12-28, 03-pictures 7)")
{
    //  No device: what the monitor and the tints read from.
    video::render::LastFrames shown;
    const std::shared_ptr<const video::render::MovieFrame> none;
    const std::shared_ptr<const video::render::MovieFrame> first = dxt1Frame (50, redBlock);
    const std::shared_ptr<const video::render::MovieFrame> next = dxt1Frame (51, redBlock);
    const std::shared_ptr<const video::render::MovieFrame> unread = std::make_shared<video::render::MovieFrame>();    // there, and not to be drawn
    const auto held = [] (const std::string&) { return true; };
    const auto give = [&shown] (const char* layer, const char* path, const std::shared_ptr<const video::render::MovieFrame>& now)
    { return shown.give (layer, path, now).get(); };

    CHECK (give ("L1", "movie.mov", none) == nullptr);              // has shown nothing yet
    CHECK (give ("L1", "movie.mov", first) == first.get());
    CHECK (give ("L1", "movie.mov", none) == first.get());          // the jump back
    CHECK (give ("L1", "movie.mov", unread) == first.get());
    CHECK (give ("L1", "movie.mov", next) == next.get());

    CHECK (give ("L2", "movie.mov", none) == nullptr);              // another cue on the same file
    CHECK (give ("L1", "other.mov", none) == nullptr);              // another file
    CHECK (give ("L1", "movie.mov", none) == nullptr);

    //  Kept while its file is held and somebody asks.
    CHECK (give ("L1", "movie.mov", next) == next.get());
    shown.trim (held);
    CHECK (give ("L1", "movie.mov", none) == next.get());

    for (std::uint64_t n = 0; n <= video::render::LastFrames::keptFor; ++n)
        shown.trim (held);

    CHECK (give ("L1", "movie.mov", none) == nullptr);

    CHECK (give ("L1", "movie.mov", next) == next.get());
    shown.trim ([] (const std::string& path) { return path != "movie.mov"; });
    CHECK (give ("L1", "movie.mov", none) == nullptr);
}

TEST_CASE ("video gpu: a movie whose next frame is not read yet goes on showing its last, on the canvas and through an insert at its own size (audit 2026-12-27, gpu-1, gpu-9)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;
    pictures.frames["movie.mov"] = dxt1Frame (50, redBlock);

    auto ground = layerOf ("G", region::Source::fill, 1.0, 1);
    ground.paint = 0x0000FFu;

    auto shown = layerOf ("L1", region::Source::movie, 1.0, 2);
    shown.file = "movie.mov";
    shown.fit = region::Fit::stretch;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 32, 32 });

    video::render::Painter painter (pictures);
    std::string why;
    REQUIRE_MESSAGE (painter.make (why), why);

    const auto pass = [&] (const region::LayerReading& layer)
    {
        painter.beginFrame (config, { ground, layer }, {});
        painter.canvas ("C1", 100);
        sg_commit();

        std::vector<float> rgba;
        int w = 0, h = 0;
        REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, w, h));
        painter.endFrame();
        return rgbOf (rgba.data() + 4 * (static_cast<std::size_t> (h / 2) * static_cast<std::size_t> (w) + static_cast<std::size_t> (w / 2)));
    };

    CHECK (pass (shown) == 0xFF0000u);

    //  THE JUMP BACK to a Range's in point: the store holds only later frames, for a pass or two.
    pictures.frames.erase ("movie.mov");
    CHECK (pass (shown) == 0xFF0000u);
    CHECK (pass (shown) == 0xFF0000u);

    //  Another cue on the same file has shown nothing yet, and waits.
    auto other = shown;
    other.id = "L2";
    CHECK (pass (other) == 0x0000FFu);

    //  THROUGH AN INSERT, at the movie's size and not the canvas's.
    pictures.frames["movie.mov"] = dxt1Frame (51, redBlock);
    shown.insert = "IS1";

    for (const auto read : { true, false, false })
    {
        CAPTURE (read);

        if (! read)
            pictures.frames.erase ("movie.mov");

        painter.beginFrame (config, { ground, shown }, {});
        CHECK (painter.drawInsertPicture ("IS1", 100, SG_PIXELFORMAT_RGBA8));
        sg_commit();
        CHECK (sg_query_image_width (painter.insertImage ("IS1")) == 8);
        CHECK (sg_query_image_height (painter.insertImage ("IS1")) == 8);
        painter.endFrame();
    }
}

TEST_CASE ("video gpu: one movie shown by two cues on two canvases is on both through a loop point (audit 2027-01-02, C39)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;
    pictures.frames["movie.mov"] = dxt1Frame (50, redBlock);

    std::vector<region::LayerReading> both;

    for (const auto* canvas : { "C1", "C2" })
    {
        auto layer = layerOf (canvas == std::string ("C1") ? "L1" : "L2", region::Source::movie, 1.0, 2);
        layer.file = "movie.mov";
        layer.fit = region::Fit::stretch;
        layer.canvas = canvas;
        both.push_back (layer);
    }

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 32, 32 });
    config.canvases.push_back ({ "C2", 32, 32 });

    video::render::Painter painter (pictures);
    std::string why;
    REQUIRE_MESSAGE (painter.make (why), why);

    const auto pass = [&]
    {
        painter.beginFrame (config, both, {});
        painter.canvas ("C1", 100);
        painter.canvas ("C2", 100);
        sg_commit();

        std::vector<std::uint32_t> out;

        for (const auto* canvas : { "C1", "C2" })
        {
            std::vector<float> rgba;
            int w = 0, h = 0;
            REQUIRE (video::gpu::readBack (painter.canvasImage (canvas), rgba, w, h));
            out.push_back (rgbOf (rgba.data() + 4 * (static_cast<std::size_t> (h / 2) * static_cast<std::size_t> (w) + static_cast<std::size_t> (w / 2))));
        }

        painter.endFrame();
        return out;
    };

    const std::vector<std::uint32_t> red { 0xFF0000u, 0xFF0000u };
    CHECK (pass() == red);
    pictures.frames.erase ("movie.mov");        // the jump back: nothing read at the in point yet
    CHECK (pass() == red);
    CHECK (pass() == red);
    pictures.frames["movie.mov"] = dxt1Frame (10, redBlock);
    CHECK (pass() == red);
}

TEST_CASE ("video gpu: a plain Hap movie's black written as DXT1's fourth code is black on the canvas (audit 2026-12-27, gpu-5)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;
    pictures.frames["movie.mov"] = dxt1Frame (0, { 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF });

    auto ground = layerOf ("G", region::Source::fill, 1.0, 1);
    ground.paint = 0xFF8000u;

    auto shown = layerOf ("L1", region::Source::movie, 1.0, 2);
    shown.file = "movie.mov";
    shown.fit = region::Fit::stretch;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 32, 32 });

    video::render::Painter painter (pictures);
    std::string why;
    REQUIRE_MESSAGE (painter.make (why), why);
    painter.beginFrame (config, { ground, shown }, {});
    painter.canvas ("C1", 100);
    sg_commit();

    std::vector<float> rgba;
    int w = 0, h = 0;
    REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, w, h));
    painter.endFrame();
    CHECK (rgbOf (rgba.data() + 4 * (static_cast<std::size_t> (h / 2) * static_cast<std::size_t> (w) + static_cast<std::size_t> (w / 2))) == 0x000000u);
}

TEST_CASE ("video gpu: stills read ahead go onto the device before a layer draws them, one a frame, within their budget (§48)")
{
    Device device;

    if (! device.open)
        return;

    Pictures pictures;

    for (const auto* path : { "a.png", "b.png", "c.png" })
        pictures.images[path] = gradientPicture (64, 32);

    constexpr std::size_t onePicture = 64 * 32 * 4;
    constexpr std::size_t plenty = std::size_t { 512 } * 1024 * 1024;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 160, 90 });

    video::render::Painter painter (pictures);
    std::string why;
    REQUIRE_MESSAGE (painter.make (why), why);

    std::int64_t sample = 1000;

    const auto frame = [&] (const std::vector<std::string>& keep, std::size_t budget,
                            std::vector<region::LayerReading> layers = {})
    {
        painter.beginFrame (config, std::move (layers), [] (const std::string&) { return 1.0; });
        painter.keepPictures (keep, budget);
        painter.canvas ("C1", ++sample);
        sg_commit();
        painter.endFrame();
    };

    const std::vector<std::string> all { "a.png", "b.png", "c.png" };

    /*  ONE A FRAME, in the list's order: the first frame puts the first on the
        device, and three frames all three - before any layer has drawn one. */
    frame (all, plenty);
    CHECK (painter.uploadsAhead() == 1);
    CHECK (painter.settledAhead ("a.png"));
    CHECK_FALSE (painter.settledAhead ("b.png"));

    frame (all, plenty);
    frame (all, plenty);
    CHECK (painter.uploadsAhead() == 3);
    CHECK (painter.settledAhead ("c.png"));

    /*  KEPT, NOT MADE AGAIN: another frame, and one drawing the first on a
        layer, upload nothing. */
    frame (all, plenty);

    auto shown = layerOf ("RUN00001", region::Source::picture, 1.0, 1);
    shown.file = "a.png";
    frame (all, plenty, { shown });
    CHECK (painter.uploadsAhead() == 3);

    /*  DROPPED FROM THE LIST, let go of a quarter of a second on (audit
        2026-12-26, B39: a picture two cues share is not made again between
        them): named again after that, it is uploaded again. */
    const auto letGo = [&]
    {
        frame ({ "a.png" }, plenty);
        std::this_thread::sleep_for (std::chrono::milliseconds (300));
        frame ({ "a.png" }, plenty);
    };

    letGo();
    frame (all, plenty);
    CHECK (painter.uploadsAhead() == 4);

    /*  THE BUDGET: room for two - the third is settled as read, and left to be
        uploaded when it is drawn. */
    letGo();
    const auto before = painter.uploadsAhead();
    frame (all, onePicture * 2);
    frame (all, onePicture * 2);
    frame (all, onePicture * 2);
    CHECK (painter.uploadsAhead() == before + 1);
    CHECK (painter.settledAhead ("b.png"));
    CHECK (painter.settledAhead ("c.png"));
}

/*  M54b (namespace draft §48): THE FRAME GO SHOWS A 4K STILL ON, with the
    still on the device ahead against one only decoded - whose upload falls in
    that frame. Timed to the device's own finish (a read-back), on the bench
    only: WFG_VIDEO_BENCH=1, and WFG_GPU_HARDWARE=1 for the machine's own card
    rather than the software rasteriser. Opens no window. */
TEST_CASE ("video gpu: M54b, the frame a 4K still comes up on, kept on the device ahead or uploaded in it")
{
    if (juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_BENCH", {}).isEmpty())
        return;

    Device device;

    if (! device.open)
        return;

    const auto still = [] (juce::Colour colour)
    {
        juce::Image image (juce::Image::ARGB, 3840, 2160, true, juce::SoftwareImageType());
        juce::Graphics g (image);
        g.fillAll (colour);
        g.setColour (colour.contrasting());

        for (int n = 0; n < 40; ++n)
            g.fillRect (n * 96, n * 54, 64, 64);

        return image;
    };

    Pictures pictures;
    pictures.images["decoded.png"] = still (juce::Colours::darkred);
    pictures.images["ahead.png"] = still (juce::Colours::darkblue);

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 1920, 1080 });

    video::render::Painter painter (pictures);
    std::string why;
    REQUIRE_MESSAGE (painter.make (why), why);

    std::int64_t sample = 1000;
    std::vector<float> rgba;
    int readWidth = 0, readHeight = 0;

    //  One frame, from its start to the device's finish, in milliseconds.
    const auto frame = [&] (const std::vector<std::string>& keep, std::vector<region::LayerReading> layers)
    {
        const auto began = std::chrono::steady_clock::now();
        painter.beginFrame (config, std::move (layers), [] (const std::string&) { return 1.0; });
        painter.keepPictures (keep, std::size_t { 512 } * 1024 * 1024);
        painter.canvas ("C1", ++sample);
        sg_commit();
        REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, readWidth, readHeight));
        painter.endFrame();
        return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - began).count();
    };

    const auto layerShowing = [] (const char* file)
    {
        auto layer = layerOf ("RUN00001", region::Source::picture, 1.0, 1);
        layer.file = file;
        return layer;
    };

    //  The pipelines made, and the device warm.
    for (int n = 0; n < 5; ++n)
        frame ({}, {});

    const auto empty = frame ({}, {});

    //  Only decoded: its upload falls in the frame it comes up on.
    const auto uploadedAtGo = frame ({}, { layerShowing ("decoded.png") });

    //  Read ahead: uploaded in a frame before GO, then shown.
    const auto keptBefore = frame ({ "ahead.png" }, {});
    const auto aheadAtGo = frame ({ "ahead.png" }, { layerShowing ("ahead.png") });

    MESSAGE ("M54b on " << video::gpu::describe() << ", 3840x2160 still: a frame with nothing "
             << empty << " ms; GO on one only decoded " << uploadedAtGo << " ms; the frame before GO that put one on the device "
             << keptBefore << " ms, and GO on it " << aheadAtGo << " ms");

    CHECK (painter.settledAhead ("ahead.png"));
}

TEST_CASE ("video gpu: a Hap Q frame turned back from YCoCg, and a preview's straight RGBA (R.1)")
{
    Device device;

    if (! device.open)
        return;

    /*  AN 8 BY 8 HAP Q FRAME: every block's alpha (Y) 128, its colour 565
        (16, 32, 0) - which decodes to Co 132, Cg 130 and no scale - so the
        shader's arithmetic gives (130, 130, 122). */
    auto q = std::make_shared<video::render::MovieFrame>();
    q->texture = video::hap::Texture::ycocgDxt5;
    q->width = 8;
    q->height = 8;
    q->index = 0;

    const std::uint16_t colour565 = static_cast<std::uint16_t> ((16u << 11) | (32u << 5));

    for (int block = 0; block < 4; ++block)
    {
        const std::uint8_t bytes[16] { 128, 128, 0, 0, 0, 0, 0, 0,
                                       static_cast<std::uint8_t> (colour565 & 0xffu), static_cast<std::uint8_t> (colour565 >> 8),
                                       static_cast<std::uint8_t> (colour565 & 0xffu), static_cast<std::uint8_t> (colour565 >> 8),
                                       0, 0, 0, 0 };
        q->blocks.insert (q->blocks.end(), bytes, bytes + 16);
    }

    //  A preview's frame: 6 by 4, straight RGBA, every pixel (200, 100, 50, 255).
    auto preview = std::make_shared<video::render::MovieFrame>();
    preview->width = 6;
    preview->height = 4;
    preview->index = 0;

    for (int n = 0; n < 6 * 4; ++n)
        preview->rgba.insert (preview->rgba.end(), { 200, 100, 50, 255 });

    Pictures pictures;
    pictures.frames["q.mov"] = q;
    pictures.frames["preview.mp4"] = preview;

    auto left = layerOf ("L1", region::Source::movie, 1.0, 1);
    left.file = "q.mov";
    left.canvas = "C1";
    left.fit = region::Fit::stretch;

    auto right = layerOf ("L2", region::Source::movie, 1.0, 1);
    right.file = "preview.mp4";
    right.canvas = "C2";
    right.fit = region::Fit::stretch;

    region::ConfigReading config;
    config.canvases.push_back ({ "C1", 16, 16 });
    config.canvases.push_back ({ "C2", 16, 16 });

    std::vector<float> fromQ, fromPreview;
    int w = 0, h = 0;

    {
        video::render::Painter painter (pictures);
        std::string why;
        REQUIRE_MESSAGE (painter.make (why), why);

        painter.beginFrame (config, { left, right }, {});
        painter.canvas ("C1", 100);
        painter.canvas ("C2", 100);
        sg_commit();

        REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), fromQ, w, h));
        REQUIRE (video::gpu::readBack (painter.canvasImage ("C2"), fromPreview, w, h));
        painter.endFrame();
    }

    const auto middleOf = [&w, &h] (const std::vector<float>& rgba)
    {
        return rgbOf (rgba.data() + 4 * (static_cast<std::size_t> (h / 2) * static_cast<std::size_t> (w)
                                         + static_cast<std::size_t> (w / 2)));
    };

    const auto near = [] (std::uint32_t got, std::uint32_t want)
    {
        for (int shift : { 16, 8, 0 })
            if (std::abs (static_cast<int> ((got >> shift) & 0xffu) - static_cast<int> ((want >> shift) & 0xffu)) > 2)
                return false;

        return true;
    };

    INFO ("Hap Q reads " << middleOf (fromQ) << ", the preview " << middleOf (fromPreview));
    CHECK (near (middleOf (fromQ), 0x82827Au));
    CHECK (near (middleOf (fromPreview), 0xC86432u));
}

namespace
{
    /*  A CANVAS COMPOSITED `frames` TIMES, each at a sample of its own so it
        is drawn again, and waited for once at the end (a read back): the
        milliseconds a frame, the device's work included. */
    double millisecondsAFrame (const Pictures& pictures, const std::vector<region::LayerReading>& layers,
                               int width, int height, int frames)
    {
        region::ConfigReading config;
        config.canvases.push_back ({ "C1", width, height });

        video::render::Painter painter (pictures);
        std::string why;
        REQUIRE_MESSAGE (painter.make (why), why);

        const auto frame = [&] (std::int64_t sample)
        {
            painter.beginFrame (config, layers, [] (const std::string&) { return 1.0; });
            painter.canvas ("C1", sample);
            sg_commit();
            painter.endFrame();
        };

        std::vector<float> rgba;
        int w = 0, h = 0;

        for (int n = 0; n < 3; ++n)
            frame (100 + n);

        REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, w, h));

        const auto began = std::chrono::steady_clock::now();

        for (int n = 0; n < frames; ++n)
            frame (1000 + n);

        REQUIRE (video::gpu::readBack (painter.canvasImage ("C1"), rgba, w, h));
        return std::chrono::duration<double, std::milli> (std::chrono::steady_clock::now() - began).count() / frames;
    }
}

TEST_CASE ("video gpu: M66, what a blur cue costs the renderer - a canvas of 1080p and of 4K, radii of 5 to 400, one blur cue and three (bench, §61)")
{
    /*  A MEASUREMENT, NOT A CHECK: run with WFG_VIDEO_BENCH set, on the card
        with WFG_GPU_HARDWARE=1 as well. The cost of a blur is the frame with
        it less the same frame without; the monitor's share, the processor's,
        is its own case in VideoHostTests. */
    if (juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_BENCH", {}).isEmpty())
        return;

    Device device;

    if (! device.open)
        return;

    Pictures pictures;
    pictures.images["picture.png"] = gradientPicture (40, 30);

    auto ground = layerOf ("L1", region::Source::fill, 1.0, 1);
    ground.paint = 0x204080u;
    auto shown = layerOf ("L2", region::Source::picture, 1.0, 2);
    shown.file = "picture.png";

    const auto blurOf = [] (const std::string& id, double radius, std::uint64_t order)
    {
        auto blur = layerOf (id, region::Source::blur, 1.0, order);
        blur.layer = 1;
        blur.blur = radius;
        return blur;
    };

    for (const auto& [width, height] : { std::pair { 1920, 1080 }, std::pair { 3840, 2160 } })
    {
        const auto plain = millisecondsAFrame (pictures, { ground, shown }, width, height, 30);
        MESSAGE ("M66 " << width << "x" << height << " on " << video::gpu::describe() << ": no blur " << plain << " ms a frame");

        for (const auto radius : { 5.0, 20.0, 100.0, 400.0 })
        {
            const auto one = millisecondsAFrame (pictures, { ground, shown, blurOf ("B1", radius, 3) }, width, height, 30);
            const auto three = millisecondsAFrame (pictures, { ground, shown, blurOf ("B1", radius, 3), blurOf ("B2", radius, 4),
                                                               blurOf ("B3", radius, 5) }, width, height, 30);
            MESSAGE ("M66 " << width << "x" << height << ", radius " << radius << " px: one blur cue +" << (one - plain)
                     << " ms, three +" << (three - plain) << " ms");
        }
    }
}

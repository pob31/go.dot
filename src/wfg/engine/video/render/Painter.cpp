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

#include <wfg/engine/video/render/Painter.h>

#include <wfg/engine/video/Blur.h>
#include <wfg/engine/video/Compositor.h>
#include <wfg/engine/video/Geometry.h>
#include <wfg/engine/video/render/Gpu.h>

#include <sokol/sokol_gfx.h>
#include <wfg/engine/video/render/shaders/video.glsl.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <set>
#include <tuple>

namespace wfg::video::render
{
    namespace
    {
        enum class Program : int { fill = 0, picture, movie, movieQ, mask, warp, down, blur, blurMix, v210, count };

        /*  HOW A DRAW IS LAID ON WHAT IS UNDER IT: the layers' four (VD) on
            premultiplied colour - the compositor's formulas as equations - and
            none, for a pass that covers everything. */
        enum class Lay : int { none = 0, normal, add, screen, multiply, dim };

        Lay layOf (region::Blend blend) noexcept
        {
            switch (blend)
            {
                case region::Blend::add:      return Lay::add;
                case region::Blend::screen:   return Lay::screen;
                case region::Blend::multiply: return Lay::multiply;
                case region::Blend::normal:   break;
            }

            return Lay::normal;
        }

        sg_blend_state blendOf (Lay lay) noexcept
        {
            sg_blend_state state {};
            state.enabled = lay != Lay::none;

            switch (lay)
            {
                case Lay::add:      state.src_factor_rgb = SG_BLENDFACTOR_ONE;       state.dst_factor_rgb = SG_BLENDFACTOR_ONE; break;
                case Lay::screen:   state.src_factor_rgb = SG_BLENDFACTOR_ONE;       state.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_COLOR; break;
                case Lay::multiply: state.src_factor_rgb = SG_BLENDFACTOR_DST_COLOR; state.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA; break;
                case Lay::normal:   state.src_factor_rgb = SG_BLENDFACTOR_ONE;       state.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA; break;
                case Lay::dim:      state.src_factor_rgb = SG_BLENDFACTOR_ZERO;      state.dst_factor_rgb = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA; break;
                case Lay::none:     break;
            }

            /*  DIM (namespace draft §71, APG): what is there taken towards
                nothing by the source's alpha, its colour and its alpha alike -
                a canvas's level, so a keyed card output's key goes down with
                its picture. The colour is what a black laid normally made. */
            if (lay == Lay::dim)
            {
                state.src_factor_alpha = SG_BLENDFACTOR_ZERO;
                state.dst_factor_alpha = SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
                return state;
            }

            /*  ALPHA LAID NORMALLY whatever the colour does: Direct3D 11 takes
                no colour factor for alpha (screen's and multiply's would leave
                the pipeline unmade and the layer undrawn), and nothing reads a
                canvas's alpha - the warp takes its colour. */
            state.src_factor_alpha = SG_BLENDFACTOR_ONE;
            state.dst_factor_alpha = lay == Lay::add ? SG_BLENDFACTOR_ONE : SG_BLENDFACTOR_ONE_MINUS_SRC_ALPHA;
            return state;
        }

        constexpr int meshSteps = 64;

        /*  A QUAD'S UNIFORMS: four corners as the target's coordinates, -1..1
            with y up, and the texel each shows - bottom-left, bottom-right,
            top-left, top-right. */
        video_corners_t quadFor (const double x[4], const double y[4], const double u[4], const double v[4]) noexcept
        {
            video_corners_t quad {};

            for (int n = 0; n < 2; ++n)
            {
                quad.corner_xy01[2 * n] = static_cast<float> (x[n]);
                quad.corner_xy01[2 * n + 1] = static_cast<float> (y[n]);
                quad.corner_xy23[2 * n] = static_cast<float> (x[n + 2]);
                quad.corner_xy23[2 * n + 1] = static_cast<float> (y[n + 2]);
                quad.corner_uv01[2 * n] = static_cast<float> (u[n]);
                quad.corner_uv01[2 * n + 1] = static_cast<float> (v[n]);
                quad.corner_uv23[2 * n] = static_cast<float> (u[n + 2]);
                quad.corner_uv23[2 * n + 1] = static_cast<float> (v[n + 2]);
            }

            return quad;
        }

        /*  A LAYER'S QUAD (the OpenGL renderer's drawQuad): its four corners on
            the canvas, with the texture's - `uMax` across, and `tBottom`, `tTop`
            where the picture's bottom and top rows are in its texture. */
        video_corners_t quadOf (const Placement& place, double uMax, double tBottom, double tTop) noexcept
        {
            constexpr double corners[4][2] { { -1.0, -1.0 }, { 1.0, -1.0 }, { -1.0, 1.0 }, { 1.0, 1.0 } };
            double x[4], y[4], u[4], v[4];

            for (int n = 0; n < 4; ++n)
            {
                double cx = 0.0, cy = 0.0;
                place.toCanvas (corners[n][0], corners[n][1], cx, cy);

                const auto across = (place.flipH ? -corners[n][0] : corners[n][0]) * 0.5 + 0.5;
                const auto up = (place.flipV ? -corners[n][1] : corners[n][1]) * 0.5 + 0.5;

                x[n] = cx / (0.5 * place.canvasWidth);
                y[n] = cy / (0.5 * place.canvasHeight);
                u[n] = across * uMax;
                v[n] = tBottom + up * (tTop - tBottom);
            }

            return quadFor (x, y, u, v);
        }

        /*  PART OF A FRAME: the rectangle `x0`..`x1`, `y0`..`y1` of a placed
            frame, 0..1 from its top-left, showing a whole picture whose rows
            run from the top - a text cue's words where they were drawn on the
            canvas's frame (namespace draft 61, AKJ). A flip mirrors where the
            part lies in the frame, and so the picture with it. */
        video_corners_t quadOfPart (const Placement& place, double x0, double y0, double x1, double y1) noexcept
        {
            //  Bottom-left, bottom-right, top-left, top-right: the frame's -1..1, y up.
            const double frameX[4] { 2.0 * x0 - 1.0, 2.0 * x1 - 1.0, 2.0 * x0 - 1.0, 2.0 * x1 - 1.0 };
            const double frameY[4] { 1.0 - 2.0 * y1, 1.0 - 2.0 * y1, 1.0 - 2.0 * y0, 1.0 - 2.0 * y0 };
            const double u[4] { 0.0, 1.0, 0.0, 1.0 };
            const double v[4] { 1.0, 1.0, 0.0, 0.0 };
            double x[4], y[4];

            for (int n = 0; n < 4; ++n)
            {
                double cx = 0.0, cy = 0.0;
                place.toCanvas (place.flipH ? -frameX[n] : frameX[n], place.flipV ? -frameY[n] : frameY[n], cx, cy);
                x[n] = cx / (0.5 * place.canvasWidth);
                y[n] = cy / (0.5 * place.canvasHeight);
            }

            return quadFor (x, y, u, v);
        }

        /*  A rectangle of the target, -1..1 with y up, showing nothing in
            particular: a fill's, the test pattern's bars. */
        video_corners_t rectangle (double left, double bottom, double right, double top) noexcept
        {
            const double x[4] { left, right, left, right };
            const double y[4] { bottom, bottom, top, top };
            const double u[4] { 0.0, 1.0, 0.0, 1.0 };
            const double v[4] { 0.0, 0.0, 1.0, 1.0 };
            return quadFor (x, y, u, v);
        }

        sg_range rangeOf (const void* data, std::size_t size) noexcept
        {
            sg_range range {};
            range.ptr = data;
            range.size = size;
            return range;
        }

        template <typename Uniforms>
        void apply (int slot, const Uniforms& uniforms) noexcept
        {
            sg_apply_uniforms (slot, rangeOf (&uniforms, sizeof (uniforms)));
        }

        void release (sg_view& view) noexcept
        {
            if (view.id != SG_INVALID_ID)
                sg_destroy_view (view);

            view = {};
        }

        void release (sg_image& image) noexcept
        {
            if (image.id != SG_INVALID_ID)
                sg_destroy_image (image);

            image = {};
        }

        sg_view textureView (sg_image image) noexcept
        {
            sg_view_desc desc {};
            desc.texture.image = image;
            return sg_make_view (desc);
        }
    }

    //==============================================================================
    struct Painter::Impl
    {
        explicit Impl (const Sources& sourcesToRead) : sources (sourcesToRead) {}

        ~Impl()
        {
            if (! gpu::isOpen())
                return;

            for (auto& [key, held] : pictures)       { release (held.view); release (held.image); }
            for (auto& [key, held] : movies)         { release (held.view); release (held.image); }
            for (auto& [key, held] : tables)         { release (held.view); release (held.image); }
            for (auto& [key, held] : targets)        { release (held.texture); release (held.colour); release (held.image); }
            for (auto& [key, held] : meshes)         if (held.buffer.id != SG_INVALID_ID) sg_destroy_buffer (held.buffer);
            for (auto& [key, made] : pipelines)      sg_destroy_pipeline (made);

            release (identityTableView);
            release (identityTable);

            if (meshIndices.id != SG_INVALID_ID)  sg_destroy_buffer (meshIndices);
            if (linear.id != SG_INVALID_ID)       sg_destroy_sampler (linear);
            if (nearest.id != SG_INVALID_ID)      sg_destroy_sampler (nearest);

            for (auto& shader : shaders)
                if (shader.id != SG_INVALID_ID)
                    sg_destroy_shader (shader);
        }

        //==============================================================================
        bool make (std::string& why)
        {
            const auto backend = sg_query_backend();
            const sg_shader_desc* descs[] { video_fill_shader_desc (backend), video_picture_shader_desc (backend),
                                            video_movie_shader_desc (backend), video_movie_q_shader_desc (backend),
                                            video_mask_shader_desc (backend), video_warp_shader_desc (backend),
                                            video_down_shader_desc (backend), video_blur_shader_desc (backend),
                                            video_blur_mix_shader_desc (backend), video_v210_shader_desc (backend) };
            const char* names[] { "fill", "picture", "movie", "movie_q", "mask", "warp", "down", "blur", "blur_mix", "v210" };

            for (std::size_t n = 0; n < shaders.size(); ++n)
            {
                if (descs[n] == nullptr)
                {
                    why = "no shader for " + gpu::describe();
                    return false;
                }

                shaders[n] = sg_make_shader (descs[n]);

                if (sg_query_shader_state (shaders[n]) != SG_RESOURCESTATE_VALID)
                {
                    why = "the " + std::string (names[n]) + " shader would not compile on " + gpu::describe() + ": "
                        + gpu::lastMessage();
                    return false;
                }
            }

            sg_sampler_desc smooth {};
            smooth.min_filter = SG_FILTER_LINEAR;
            smooth.mag_filter = SG_FILTER_LINEAR;
            smooth.wrap_u = SG_WRAP_CLAMP_TO_EDGE;
            smooth.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
            linear = sg_make_sampler (smooth);

            sg_sampler_desc exact {};
            exact.min_filter = SG_FILTER_NEAREST;
            exact.mag_filter = SG_FILTER_NEAREST;
            exact.wrap_u = SG_WRAP_CLAMP_TO_EDGE;
            exact.wrap_v = SG_WRAP_CLAMP_TO_EDGE;
            nearest = sg_make_sampler (exact);

            /*  THE TABLES A GRADE WITHOUT CURVES BINDS: the shader declares
                them whether it reads them or not. */
            std::uint8_t identity[256 * 4];

            for (std::size_t step = 0; step < 256; ++step)
                for (std::size_t channel = 0; channel < 4; ++channel)
                    identity[step * 4 + channel] = channel == 3 ? 255 : static_cast<std::uint8_t> (step);

            identityTable = makeTable (identity);
            identityTableView = textureView (identityTable);

            /*  THE MESH'S TRIANGLES, two a cell of a 64 by 64 grid, shared by
                every warp. */
            std::vector<std::uint32_t> indices;
            constexpr auto across = static_cast<std::uint32_t> (meshSteps) + 1u;

            for (std::uint32_t row = 0; row + 1u < across; ++row)
                for (std::uint32_t column = 0; column + 1u < across; ++column)
                {
                    const auto at = row * across + column;
                    indices.insert (indices.end(), { at, at + 1u, at + across, at + 1u, at + across + 1u, at + across });
                }

            sg_buffer_desc indexDesc {};
            indexDesc.usage.index_buffer = true;
            indexDesc.data = rangeOf (indices.data(), indices.size() * sizeof (std::uint32_t));
            meshIndices = sg_make_buffer (indexDesc);

            originTopLeft = gpu::originTopLeft();
            dxtReady = sg_query_pixelformat (SG_PIXELFORMAT_BC1_RGBA).sample && sg_query_pixelformat (SG_PIXELFORMAT_BC3_RGBA).sample;

            /*  A CANVAS IS SIXTEEN BITS A CHANNEL, 0..1: as fine as a slow fade
                to black needs before the dither takes it to eight, and clamped
                at white as a display is - so an added light saturates where the
                compositor says it does (VD). Half-floats, which do not clamp,
                only on a device that will not blend the other. */
            const auto unorm = sg_query_pixelformat (SG_PIXELFORMAT_RGBA16);
            canvasFormat = unorm.render && unorm.blend ? SG_PIXELFORMAT_RGBA16 : SG_PIXELFORMAT_RGBA16F;
            bgraReady = sg_query_pixelformat (SG_PIXELFORMAT_BGRA8).sample;
            return true;
        }

        sg_image makeTable (const std::uint8_t* texels)
        {
            sg_image_desc desc {};
            desc.width = 256;
            desc.height = 1;
            desc.pixel_format = SG_PIXELFORMAT_RGBA8;
            desc.data.mip_levels[0] = rangeOf (texels, 256 * 4);
            return sg_make_image (desc);
        }

        //==============================================================================
        /*  A PIPELINE: one program, one way of laying, one target format -
            made the first time it is asked for. */
        sg_pipeline pipeline (Program program, Lay lay, sg_pixel_format format)
        {
            const auto key = std::make_tuple (static_cast<int> (program), static_cast<int> (lay), static_cast<int> (format));

            if (const auto found = pipelines.find (key); found != pipelines.end())
                return found->second;

            sg_pipeline_desc desc {};
            desc.shader = shaders[static_cast<std::size_t> (program)];
            desc.colors[0].pixel_format = format;
            desc.colors[0].blend = blendOf (lay);
            desc.depth.pixel_format = SG_PIXELFORMAT_NONE;
            desc.sample_count = 1;
            desc.cull_mode = SG_CULLMODE_NONE;

            if (program == Program::warp)
            {
                desc.layout.attrs[ATTR_video_warp_position].format = SG_VERTEXFORMAT_FLOAT2;
                desc.layout.attrs[ATTR_video_warp_texel].format = SG_VERTEXFORMAT_FLOAT2;
                desc.index_type = SG_INDEXTYPE_UINT32;
                desc.primitive_type = SG_PRIMITIVETYPE_TRIANGLES;
            }
            else
            {
                //  A quad with no buffer: four vertices, a strip.
                desc.primitive_type = SG_PRIMITIVETYPE_TRIANGLE_STRIP;
            }

            const auto made = sg_make_pipeline (desc);
            pipelines[key] = made;
            return made;
        }

        //==============================================================================
        /*  AN OFFSCREEN PICTURE under `key`: its image, the view a pass draws
            into and the view a shader reads - made again at a new size. */
        struct Offscreen
        {
            sg_image image {};
            sg_view colour {};
            sg_view texture {};
            int width = 0;
            int height = 0;
            sg_pixel_format format = SG_PIXELFORMAT_NONE;
            std::chrono::steady_clock::time_point lastUsed {};
        };

        Offscreen& offscreen (const std::string& key, int width, int height, sg_pixel_format format)
        {
            auto& held = targets[key];

            if (held.image.id != SG_INVALID_ID && held.width == width && held.height == height && held.format == format)
                return held;

            release (held.texture);
            release (held.colour);
            release (held.image);

            sg_image_desc desc {};
            desc.usage.color_attachment = true;
            desc.width = width;
            desc.height = height;
            desc.pixel_format = format;
            desc.sample_count = 1;
            held.image = sg_make_image (desc);

            sg_view_desc colourDesc {};
            colourDesc.color_attachment.image = held.image;
            held.colour = sg_make_view (colourDesc);
            held.texture = textureView (held.image);
            held.width = width;
            held.height = height;
            held.format = format;
            return held;
        }

        static sg_pass passInto (sg_view colour)
        {
            sg_pass pass {};
            pass.attachments.colors[0] = colour;
            pass.action.colors[0].load_action = SG_LOADACTION_CLEAR;
            pass.action.colors[0].clear_value = { 0.0f, 0.0f, 0.0f, 1.0f };
            return pass;
        }

        /*  A PASS BEGUN SEE-THROUGH (namespace draft §71, APG): a canvas, and
            a keyed card output - black, with nothing there. */
        static sg_pass passClear (sg_view colour)
        {
            auto pass = passInto (colour);
            pass.action.colors[0].clear_value = { 0.0f, 0.0f, 0.0f, 0.0f };
            return pass;
        }

        /*  A PASS THAT KEEPS WHAT THE TARGET HOLDS: the canvas taken up again
            after a blur cue has read it (namespace draft 61). */
        static sg_pass passLoading (sg_view colour)
        {
            sg_pass pass {};
            pass.attachments.colors[0] = colour;
            pass.action.colors[0].load_action = SG_LOADACTION_LOAD;
            return pass;
        }

        static sg_pass passInto (const Target& into)
        {
            if (into.colour.id != SG_INVALID_ID)
                return passInto (into.colour);

            sg_pass pass {};
            pass.swapchain = into.swapchain;
            pass.swapchain.width = into.width;
            pass.swapchain.height = into.height;
            pass.swapchain.color_format = into.format;
            pass.swapchain.depth_format = SG_PIXELFORMAT_NONE;
            pass.swapchain.sample_count = 1;
            pass.action.colors[0].load_action = SG_LOADACTION_CLEAR;
            pass.action.colors[0].clear_value = { 0.0f, 0.0f, 0.0f, 1.0f };
            return pass;
        }

        //==============================================================================
        /*  A PICTURE ON THE DEVICE, made or made again when the store has a
            newer reading: its rows as they are, BGRA where the device reads it
            (Direct3D, Metal), turned to RGBA where it does not (OpenGL). */
        struct HeldPicture
        {
            sg_image image {};
            sg_view view {};
            std::uint64_t version = 0;
            int width = 0;
            int height = 0;
            bool used = false;
            std::chrono::steady_clock::time_point lastUsed {};
        };

        HeldPicture* picture (const std::string& path)
        {
            std::uint64_t version = 0;
            const auto image = sources.picture (path, version);
            return upload (path, image, version);
        }

        /*  A TEXT LAYER'S WORDS ON THE DEVICE (namespace draft 61), under a key
            of their own beside the pictures', let go when not drawn. */
        HeldPicture* text (const std::string& layerId, const TextPicture& shown)
        {
            return upload ("text:" + layerId, shown.image, shown.version);
        }

        /*  ANY SOFTWARE ARGB IMAGE ON THE DEVICE under `key`, made again when
            `version` moves. */
        HeldPicture* upload (const std::string& key, const juce::Image& image, std::uint64_t version)
        {
            if (! image.isValid() || image.getFormat() != juce::Image::ARGB)
                return nullptr;

            auto& held = pictures[key];

            if (held.image.id == SG_INVALID_ID || held.version != version)
            {
                release (held.view);
                release (held.image);

                /*  NO LARGER THAN THE CARD TAKES (audit 2026-12-26, B126), 16384 a
                    side on most: past it the card made no picture, the layer
                    drew nothing, and the cue read ready. Scaled down to fit,
                    its place on the canvas unchanged - here only on a card that
                    takes less than most: a picture past that is scaled as it is
                    read, on the thread that reads it (audit 2026-12-27, gpu-6). */
                const auto most = std::max (1, sg_query_limits().max_image_size_2d);
                const auto fits = image.getWidth() <= most && image.getHeight() <= most;
                const auto shrunk = fits ? 1.0 : std::min (static_cast<double> (most) / image.getWidth(),
                                                           static_cast<double> (most) / image.getHeight());
                const auto drawable = fits ? image
                                           : image.rescaled (std::clamp (juce::roundToInt (image.getWidth() * shrunk), 1, most),
                                                             std::clamp (juce::roundToInt (image.getHeight() * shrunk), 1, most));

                const auto width = drawable.getWidth();
                const auto height = drawable.getHeight();
                const juce::Image::BitmapData bitmap (drawable, juce::Image::BitmapData::readOnly);
                std::vector<std::uint8_t> texels (static_cast<std::size_t> (width) * static_cast<std::size_t> (height) * 4);

                for (int y = 0; y < height; ++y)
                {
                    const auto* row = bitmap.getLinePointer (y);
                    auto* out = texels.data() + static_cast<std::size_t> (y) * static_cast<std::size_t> (width) * 4;

                    if (bgraReady)
                    {
                        std::memcpy (out, row, static_cast<std::size_t> (width) * 4);
                        continue;
                    }

                    for (int x = 0; x < width; ++x)
                    {
                        const auto* bgra = row + 4 * x;
                        out[4 * x + 0] = bgra[2];
                        out[4 * x + 1] = bgra[1];
                        out[4 * x + 2] = bgra[0];
                        out[4 * x + 3] = bgra[3];
                    }
                }

                sg_image_desc desc {};
                desc.width = width;
                desc.height = height;
                desc.pixel_format = bgraReady ? SG_PIXELFORMAT_BGRA8 : SG_PIXELFORMAT_RGBA8;
                desc.data.mip_levels[0] = rangeOf (texels.data(), texels.size());
                held.image = sg_make_image (desc);
                held.view = textureView (held.image);
                held.version = version;
                held.width = width;
                held.height = height;
            }

            held.used = true;
            return &held;
        }

        /*  THE READ-AHEAD'S STILLS (namespace draft §48, AAT): kept, and one
            more put on the device a frame, within the budget. */
        void keepPictures (const std::vector<std::string>& paths, std::size_t budget)
        {
            settled.clear();
            std::size_t heldBytes = 0;
            auto uploaded = false;

            for (const auto& path : paths)
            {
                std::uint64_t version = 0;
                const auto image = sources.picture (path, version);

                //  Not read yet: nothing to put on the device.
                if (! image.isValid() || image.getFormat() != juce::Image::ARGB)
                    continue;

                const auto bytes = static_cast<std::size_t> (image.getWidth()) * static_cast<std::size_t> (image.getHeight()) * 4;

                //  Past the budget: drawn, it is uploaded then - settled as read.
                if (heldBytes + bytes > budget)
                {
                    settled.insert (path);
                    continue;
                }

                if (const auto found = pictures.find (path);
                    found != pictures.end() && found->second.image.id != SG_INVALID_ID && found->second.version == version)
                {
                    found->second.used = true;
                    heldBytes += bytes;
                    settled.insert (path);
                    continue;
                }

                if (uploaded)
                    continue;

                if (picture (path) != nullptr)
                {
                    uploaded = true;
                    ++uploadedAhead;
                    heldBytes += bytes;
                    settled.insert (path);
                }
            }
        }

        std::set<std::string> settled;
        std::uint64_t uploadedAhead = 0;

        /*  A MOVIE'S FRAME ON THE DEVICE, uploaded still compressed when it is
            not the one already there - one upload a frame of the movie, however
            many outputs show it. */
        struct HeldMovie
        {
            sg_image image {};
            sg_view view {};
            int index = -1;
            int width = 0;
            int height = 0;
            int paddedWidth = 0;
            int paddedHeight = 0;
            bool raw = false;
            bool q = false;
            bool opaque = false;        ///< plain Hap, whose alpha is not read (audit 2026-12-26, B129)

            /*  The layers drawn from this very frame: what each goes on showing while
                its next one is read (B35). ALL OF THEM (audit 2027-01-02, C39): with one
                name kept, two cues on one file each took it from the other at every
                refresh, and the first of them was black at every loop point. */
            std::set<std::string> shownBy;
            bool used = false;
            std::chrono::steady_clock::time_point lastUsed {};
        };

        HeldMovie* movie (const std::string& path, const MovieFrame& frame)
        {
            auto& held = movies[path];
            held.used = true;

            const auto raw = ! frame.rgba.empty();

            if (held.image.id != SG_INVALID_ID && held.index == frame.index && held.width == frame.width && held.raw == raw)
                return &held;

            if (! raw && ! dxtReady)
                return nullptr;

            release (held.view);
            release (held.image);
            held.shownBy.clear();

            const auto paddedWidth = raw ? frame.width : (frame.width + 3) / 4 * 4;
            const auto paddedHeight = raw ? frame.height : (frame.height + 3) / 4 * 4;
            const auto format = raw ? SG_PIXELFORMAT_RGBA8
                                    : (frame.texture == hap::Texture::dxt1 ? SG_PIXELFORMAT_BC1_RGBA : SG_PIXELFORMAT_BC3_RGBA);
            const auto& bytes = raw ? frame.rgba : frame.blocks;
            const auto expected = static_cast<std::size_t> (sg_query_surface_pitch (format, paddedWidth, paddedHeight, 1));

            if (bytes.size() < expected)
                return nullptr;

            sg_image_desc desc {};
            desc.width = paddedWidth;
            desc.height = paddedHeight;
            desc.pixel_format = format;
            desc.data.mip_levels[0] = rangeOf (bytes.data(), expected);
            held.image = sg_make_image (desc);
            held.view = textureView (held.image);
            held.index = frame.index;
            held.width = frame.width;
            held.height = frame.height;
            held.paddedWidth = paddedWidth;
            held.paddedHeight = paddedHeight;
            held.raw = raw;
            held.opaque = ! raw && frame.texture == hap::Texture::dxt1;
            held.q = ! raw && frame.texture == hap::Texture::ycocgDxt5;
            return &held;
        }

        /*  WHAT A MOVIE'S LAYER SHOWS NOW, on a canvas or through an insert: its
            frame - or A FRAME LATE RATHER THAN BLACK (audits 2026-12-26, B35, and
            2026-12-27, gpu-1). At the jump back to a range's in point nothing read
            is at or before the new frame, and the layer went black until it was.
            The last one it showed stays; a layer that has shown nothing yet still
            waits, and never shows another's. */
        const HeldMovie* lastShown (const region::LayerReading& layer) const
        {
            const auto last = movies.find (layer.file);
            return last != movies.end() && last->second.shownBy.count (layer.id) > 0 && last->second.view.id != SG_INVALID_ID
                     ? &last->second : nullptr;
        }

        const HeldMovie* movieShown (const region::LayerReading& layer, std::int64_t sample)
        {
            const auto frame = sources.movieFrame (layer.file, valueOf (layer, Property::time, sample, 0.0));

            if (frame != nullptr && frame->drawable() && frame->width > 0 && frame->height > 0)
                if (auto* held = movie (layer.file, *frame))
                {
                    held->shownBy.insert (layer.id);
                    return held;
                }

            const auto* last = lastShown (layer);

            if (last != nullptr)
                movies[layer.file].used = true;

            return last;
        }

        /*  PLAIN HAP HAS NO TRANSPARENCY, and DXT1's fourth code reads as some
            (audits 2026-12-26, B129, and 2026-12-27, gpu-5): an encoder that writes
            black with it showed the layer below through the black. */
        static video_grade_t movieGrade (const region::LayerReading& layer, std::int64_t sample, double opacity,
                                         const HeldMovie& held)
        {
            auto grade = gradeOf (layer, sample, opacity);

            if (held.opaque)
                grade.grade_b[3] = 1.0f;

            return grade;
        }

        /*  A LAYER'S CURVES, baked on its side and uploaded here (VV): made
            again when the bytes change - a playing cue's curves edited (§47,
            AAE) - and never otherwise. */
        struct HeldTable
        {
            sg_image image {};
            sg_view view {};
            std::array<std::uint8_t, 256 * 4> texels {};
            bool used = false;
            std::chrono::steady_clock::time_point lastUsed {};
        };

        sg_view tableFor (const region::LayerReading& layer)
        {
            if (! layer.grade.hasCurves)
                return identityTableView;

            auto& held = tables[layer.id];
            held.used = true;

            std::array<std::uint8_t, 256 * 4> texels {};

            for (std::size_t step = 0; step < 256; ++step)
            {
                for (std::size_t channel = 0; channel < 3; ++channel)
                    texels[step * 4 + channel] = layer.grade.tables[channel][step];

                texels[step * 4 + 3] = 255;
            }

            if (held.image.id == SG_INVALID_ID || texels != held.texels)
            {
                release (held.view);
                release (held.image);
                held.image = makeTable (texels.data());
                held.view = textureView (held.image);
                held.texels = texels;
            }

            return held.view;
        }

        /*  NO GRADE AND NO KEY: an insert's return, drawn opaque; a text cue's
            words, whose alpha is the letters (namespace draft 61). */
        static video_grade_t neutralGrade (double opacity, bool readAlpha = false) noexcept
        {
            video_grade_t uniforms {};
            uniforms.grade_a[0] = 1.0f;
            uniforms.grade_a[1] = 1.0f;
            uniforms.grade_a[2] = 1.0f;
            uniforms.grade_b[0] = 1.0f;
            uniforms.grade_b[2] = static_cast<float> (opacity);
            uniforms.grade_b[3] = readAlpha ? 0.0f : 1.0f;
            return uniforms;
        }

        /*  A LAYER'S PICTURE'S OWN SIZE: a picture's, a movie frame's, an
            input's - and a fill's or a mask's, its canvas's. What an insert
            sends it at, and where black stands for it. */
        void sourceSizeOf (const region::LayerReading& layer, std::int64_t sample, int& width, int& height)
        {
            width = 0;
            height = 0;

            if (layer.source == region::Source::picture)
            {
                if (const auto* held = picture (layer.file))
                {
                    width = held->width;
                    height = held->height;
                }
            }
            else if (layer.source == region::Source::movie)
            {
                if (const auto frame = sources.movieFrame (layer.file, valueOf (layer, Property::time, sample, 0.0)))
                {
                    width = frame->width;
                    height = frame->height;
                }
                else if (const auto* last = lastShown (layer))
                {
                    //  The one it goes on showing (audit 2026-12-27, gpu-9): a sender that changes size at every loop.
                    width = last->width;
                    height = last->height;
                }
            }
            else if (layer.source == region::Source::capture)
            {
                if (const auto found = inputs.find (layer.input); found != inputs.end())
                {
                    width = found->second.width;
                    height = found->second.height;
                }
            }

            if (width <= 0 || height <= 0)
                for (const auto& canvasReading : config.canvases)
                    if (canvasReading.id == layer.canvas)
                    {
                        width = std::max (1, canvasReading.width);
                        height = std::max (1, canvasReading.height);
                    }

            width = std::max (1, width);
            height = std::max (1, height);
        }

        /*  THE CUE'S PICTURE ALONE (YF), filling `width` by `height`: its
            source, graded, at full opacity - no geometry, no blend. */
        bool drawAlone (const region::LayerReading& layer, std::int64_t sample, Offscreen& into)
        {
            const auto format = into.format;
            const auto width = static_cast<double> (into.width);
            const auto height = static_cast<double> (into.height);

            Placement whole;
            whole.canvasWidth = whole.pictureWidth = width;
            whole.canvasHeight = whole.pictureHeight = height;
            whole.fit = static_cast<int> (region::Fit::stretch);

            sg_begin_pass (passInto (into.colour));
            auto drawn = true;

            if (layer.source == region::Source::fill || layer.source == region::Source::mask)
            {
                const auto paint = paintAt (layer, sample);
                const auto colour = [paint] (float* into4)
                {
                    into4[0] = static_cast<float> ((paint >> 16) & 0xffu) / 255.0f;
                    into4[1] = static_cast<float> ((paint >> 8) & 0xffu) / 255.0f;
                    into4[2] = static_cast<float> (paint & 0xffu) / 255.0f;
                    into4[3] = 1.0f;
                };

                if (layer.source == region::Source::fill)
                {
                    sg_apply_pipeline (pipeline (Program::fill, Lay::none, format));
                    apply (UB_video_corners, quadOf (whole, 1.0, 0.0, 1.0));
                    video_fill_t fill {};
                    colour (fill.colour);
                    apply (UB_video_fill, fill);
                }
                else
                {
                    sg_apply_pipeline (pipeline (Program::mask, Lay::normal, format));
                    apply (UB_video_corners, rectangle (-1.0, -1.0, 1.0, 1.0));
                    video_mask_t uniforms {};
                    colour (uniforms.colour);
                    apply (UB_video_mask, uniforms);
                    apply (UB_video_cover, coverOf (layer.shape, whole, false));
                }

                sg_draw (0, 4, 1);
            }
            else if (layer.source == region::Source::picture)
            {
                auto* held = picture (layer.file);
                drawn = held != nullptr;

                if (drawn)
                {
                    sg_apply_pipeline (pipeline (Program::picture, Lay::normal, format));
                    bindPicture (held->view, layer);
                    apply (UB_video_corners, quadOf (whole, 1.0, 1.0, 0.0));
                    apply (UB_video_grade, gradeOf (layer, sample, 1.0));
                    sg_draw (0, 4, 1);
                }
            }
            else if (layer.source == region::Source::movie)
            {
                const auto* held = movieShown (layer, sample);
                drawn = held != nullptr;

                if (drawn)
                {
                    sg_apply_pipeline (pipeline (held->q ? Program::movieQ : Program::movie, Lay::normal, format));
                    bindPicture (held->view, layer);
                    apply (UB_video_corners, quadOf (whole, static_cast<double> (held->width) / held->paddedWidth,
                                                  static_cast<double> (held->height) / held->paddedHeight, 0.0));
                    apply (UB_video_grade, movieGrade (layer, sample, 1.0, *held));
                    sg_draw (0, 4, 1);
                }
            }
            else if (layer.source == region::Source::text)
            {
                const auto shown = sources.text (layer.id);
                auto* held = text (layer.id, shown);
                drawn = held != nullptr;

                if (drawn)
                {
                    sg_apply_pipeline (pipeline (Program::picture, Lay::normal, format));
                    bindPicture (held->view, layer);
                    apply (UB_video_corners, quadOfPart (whole, shown.x0, shown.y0, shown.x1, shown.y1));
                    apply (UB_video_grade, neutralGrade (1.0, true));
                    sg_draw (0, 4, 1);
                }
            }
            else if (layer.source == region::Source::capture)
            {
                const auto found = inputs.find (layer.input);
                drawn = found != inputs.end() && found->second.view.id != SG_INVALID_ID;

                if (drawn)
                {
                    sg_apply_pipeline (pipeline (Program::movie, Lay::normal, format));
                    bindPicture (found->second.view, layer);
                    apply (UB_video_corners, quadOf (whole, 1.0, 1.0, 0.0));
                    apply (UB_video_grade, gradeOf (layer, sample, 1.0));
                    sg_draw (0, 4, 1);
                }
            }

            sg_end_pass();
            return drawn;
        }

        /*  A PICTURE'S, A MOVIE'S OR A CAPTURE'S GRADE, its alpha switch and
            its key (namespace draft 61): its own alpha unread when the switch
            is off - a capture's already folded with its input's by the engine
            (AKF) - and the key's numbers 0..1, a matte's colour its paint. */
        static video_grade_t gradeOf (const region::LayerReading& layer, std::int64_t sample, double opacity) noexcept
        {
            const auto grade = gradeAt (layer, sample);
            const auto turn = grade.hue * 3.14159265358979323846 / 180.0;

            video_grade_t uniforms {};
            uniforms.grade_a[0] = static_cast<float> (std::max (0.01, grade.gamma));
            uniforms.grade_a[1] = static_cast<float> (grade.contrast / 100.0);
            uniforms.grade_a[2] = static_cast<float> (grade.saturation / 100.0);
            uniforms.grade_a[3] = grade.hasCurves ? 1.0f : 0.0f;
            uniforms.grade_b[0] = static_cast<float> (std::cos (turn));
            uniforms.grade_b[1] = static_cast<float> (std::sin (turn));
            uniforms.grade_b[2] = static_cast<float> (opacity);
            uniforms.grade_b[3] = layer.useAlpha ? 0.0f : 1.0f;

            const auto& key = layer.key;
            const auto shown = key.mode == KeyMode::matte ? layer.paint : key.colour;
            uniforms.key_a[0] = static_cast<float> (key.mode);
            uniforms.key_a[1] = static_cast<float> (key.level / 100.0);
            uniforms.key_a[2] = static_cast<float> (key.softness / 100.0);
            uniforms.key_a[3] = key.invert ? 1.0f : 0.0f;
            uniforms.key_b[0] = static_cast<float> ((shown >> 16) & 0xffu) / 255.0f;
            uniforms.key_b[1] = static_cast<float> ((shown >> 8) & 0xffu) / 255.0f;
            uniforms.key_b[2] = static_cast<float> (shown & 0xffu) / 255.0f;
            uniforms.key_b[3] = static_cast<float> (key.spill / 100.0);
            return uniforms;
        }

        //==============================================================================
        /*  AN OUTLINE'S COVER as the shaders' cover block reads it (namespace
            draft 61): the shape, the target's size, and the frame `place` puts
            on the target carried back by an affine map - `Placement::toTexture`
            as two rows, the flips in them - with whether the target's rows run
            down. `whole`: a blur cue's, which with no outline covers all. */
        video_cover_t coverOf (const mask::Shape& shape, const Placement& place, bool whole) const noexcept
        {
            video_cover_t uniforms {};
            uniforms.cover_shape[0] = static_cast<float> (place.canvasWidth);
            uniforms.cover_shape[1] = static_cast<float> (place.canvasHeight);
            uniforms.cover_shape[2] = shape.feather;
            uniforms.cover_shape[3] = shape.invert ? 1.0f : 0.0f;
            uniforms.cover_count[0] = static_cast<float> (std::clamp (shape.count, 0, mask::maxPoints));
            uniforms.cover_count[1] = whole && shape.count < 3 ? 1.0f : 0.0f;
            uniforms.cover_count[2] = originTopLeft ? 1.0f : 0.0f;

            double halfWidth = 0.0, halfHeight = 0.0;
            place.halfSize (halfWidth, halfHeight);

            if (halfWidth > 0.0 && halfHeight > 0.0)
            {
                const auto turn = place.rotation * 3.14159265358979323846 / 180.0;
                const auto c = std::cos (turn), s = std::sin (turn);
                const auto ox = place.offsetX / 100.0 * place.canvasWidth;
                const auto oy = place.offsetY / 100.0 * place.canvasHeight;
                const auto ku = (place.flipH ? -0.5 : 0.5) / halfWidth;
                const auto kv = (place.flipV ? -0.5 : 0.5) / halfHeight;

                uniforms.cover_u[0] = static_cast<float> (ku * c);
                uniforms.cover_u[1] = static_cast<float> (-ku * s);
                uniforms.cover_u[2] = static_cast<float> (0.5 - ku * (c * ox - s * oy));
                uniforms.cover_v[0] = static_cast<float> (kv * s);
                uniforms.cover_v[1] = static_cast<float> (kv * c);
                uniforms.cover_v[2] = static_cast<float> (0.5 - kv * (s * ox + c * oy));
            }
            else
            {
                uniforms.cover_u[2] = -1.0f;        // no frame: every point off it
            }

            for (int n = 0; n < shape.count && n < mask::maxPoints; ++n)
            {
                uniforms.cover_corners[n / 2][(n % 2) * 2] = shape.x[n];
                uniforms.cover_corners[n / 2][(n % 2) * 2 + 1] = shape.y[n];
            }

            return uniforms;
        }

        /*  THE CANVAS SO FAR, BLURRED APART (Blur.h's pyramid, namespace draft
            61, AKO): halved `plan.halvings` times, then a pass across and one
            down - into pictures of their own, kept while drawn - leaving the
            blurred level, its size, for the mix to read. */
        struct Blurred
        {
            sg_view view {};
            int width = 0;
            int height = 0;
        };

        Blurred blurCanvas (const std::string& canvasId, const Offscreen& canvas, const pyramid::Plan& plan, int reach)
        {
            sg_view source = canvas.texture;
            auto width = canvas.width, height = canvas.height;

            const auto bindLevel = [this] (sg_view view)
            {
                sg_bindings bindings {};
                bindings.views[VIEW_video_level] = view;
                bindings.samplers[SMP_video_level_smp] = nearest;
                sg_apply_bindings (bindings);
            };

            for (int k = 0; k < plan.halvings; ++k)
            {
                const auto key = "blur:" + canvasId + ":" + std::to_string (k);
                auto& half = offscreen (key, (width + 1) / 2, (height + 1) / 2, canvasFormat);
                usedTargets.insert (key);

                sg_begin_pass (passInto (half.colour));
                sg_apply_pipeline (pipeline (Program::down, Lay::none, canvasFormat));
                bindLevel (source);
                apply (UB_video_corners, rectangle (-1.0, -1.0, 1.0, 1.0));
                video_down_t uniforms {};
                uniforms.down_size[0] = static_cast<float> (width);
                uniforms.down_size[1] = static_cast<float> (height);
                apply (UB_video_down, uniforms);
                sg_draw (0, 4, 1);
                sg_end_pass();

                source = half.texture;
                width = half.width;
                height = half.height;
            }

            if (reach > 0)
            {
                for (const auto across : { true, false })
                {
                    const auto key = "blur:" + canvasId + (across ? ":across" : ":down");
                    auto& passed = offscreen (key, width, height, canvasFormat);
                    usedTargets.insert (key);

                    sg_begin_pass (passInto (passed.colour));
                    sg_apply_pipeline (pipeline (Program::blur, Lay::none, canvasFormat));
                    bindLevel (source);
                    apply (UB_video_corners, rectangle (-1.0, -1.0, 1.0, 1.0));
                    video_blur_t uniforms {};
                    uniforms.blur_step[0] = across ? 1.0f : 0.0f;
                    uniforms.blur_step[1] = across ? 0.0f : 1.0f;
                    uniforms.blur_step[2] = static_cast<float> (plan.spread);
                    uniforms.blur_step[3] = static_cast<float> (reach);
                    uniforms.blur_size[0] = static_cast<float> (width);
                    uniforms.blur_size[1] = static_cast<float> (height);
                    apply (UB_video_blur, uniforms);
                    sg_draw (0, 4, 1);
                    sg_end_pass();

                    source = passed.texture;
                }
            }

            return { source, width, height };
        }

        //==============================================================================
        /*  ONE CANVAS'S LAYERS, bottom first, into its own picture. */
        void composite (const std::string& canvasId, const region::CanvasReading& canvas, std::int64_t sample, Offscreen& into)
        {
            const auto canvasWidth = static_cast<double> (std::max (1, canvas.width));
            const auto canvasHeight = static_cast<double> (std::max (1, canvas.height));
            const auto format = canvasFormat;

            /*  CLEARED SEE-THROUGH (§71, APG): a canvas's alpha is what its
                layers laid, read by a keyed card output alone - every other
                output takes its colour, the same either way. */
            sg_begin_pass (passClear (into.colour));

            for (const auto* layer : sample < 0 ? std::vector<const region::LayerReading*> {} : stackOf (layers, canvasId))
            {
                const auto a = opacityOf (*layer, sample);

                if (! (a > 0.0))
                    continue;

                const auto lay = layOf (layer->blend);

                /*  A BLUR CUE (namespace draft 61, AKN, AKO): the canvas so far
                    blurred apart - the pass ends, the pyramid runs - and laid
                    back through its cover times its opacity on a pass that
                    keeps what the canvas holds; the layers above go on in it.
                    Nothing of its own is shown, and nothing goes through an
                    insert for it. */
                if (layer->source == region::Source::blur)
                {
                    const auto radius = valueOf (*layer, Property::blur, sample, layer->blur);
                    const auto plan = pyramid::planFor (radius / 3.0);
                    const auto reach = plan.spread > 1.0e-6 ? static_cast<int> (std::ceil (3.0 * plan.spread)) : 0;

                    if (! (radius > 0.0) || (plan.halvings == 0 && reach == 0))
                        continue;

                    sg_end_pass();
                    const auto blurred = blurCanvas (canvasId, into, plan, reach);
                    sg_begin_pass (passLoading (into.colour));

                    sg_apply_pipeline (pipeline (Program::blurMix, Lay::normal, format));
                    sg_bindings bindings {};
                    bindings.views[VIEW_video_level] = blurred.view;
                    bindings.samplers[SMP_video_level_smp] = nearest;
                    sg_apply_bindings (bindings);
                    apply (UB_video_corners, rectangle (-1.0, -1.0, 1.0, 1.0));

                    video_blur_mix_t mixer {};
                    mixer.mix_a[0] = static_cast<float> (std::ldexp (1.0, plan.halvings));
                    mixer.mix_a[1] = static_cast<float> (blurred.width);
                    mixer.mix_a[2] = static_cast<float> (blurred.height);
                    mixer.mix_a[3] = static_cast<float> (a);
                    apply (UB_video_blur_mix, mixer);
                    apply (UB_video_cover, coverOf (layer->shape, placementOf (*layer, sample, canvasWidth, canvasHeight,
                                                                               canvasWidth, canvasHeight), true));
                    sg_draw (0, 4, 1);
                    continue;
                }

                if (! layer->insert.empty())
                {
                    /*  THROUGH AN INSERT (§44, YE): what came back, placed,
                        faded and blended as the cue says - its grade already in
                        it (YF). Black where it would be while nothing comes
                        back, or while a later cue holds the insert (YG). */
                    const auto returned = returns.find (layer->insert);
                    const auto holder = holders.find (layer->insert);
                    const auto holds = holder != holders.end() && holder->second == layer;

                    if (holds && returned != returns.end() && returned->second.view.id != SG_INVALID_ID
                          && returned->second.width > 0 && returned->second.height > 0)
                    {
                        const auto& back = returned->second;
                        sg_apply_pipeline (pipeline (Program::movie, lay, format));
                        sg_bindings bindings {};
                        bindings.views[VIEW_video_picture] = back.view;
                        bindings.samplers[SMP_video_picture_smp] = linear;
                        bindings.views[VIEW_video_grade_tables] = identityTableView;
                        bindings.samplers[SMP_video_grade_smp] = nearest;
                        sg_apply_bindings (bindings);
                        apply (UB_video_corners, quadOf (placementOf (*layer, sample, canvasWidth, canvasHeight,
                                                                   static_cast<double> (back.width), static_cast<double> (back.height)),
                                                      1.0, 1.0, 0.0));
                        apply (UB_video_grade, neutralGrade (a));
                        sg_draw (0, 4, 1);
                    }
                    else
                    {
                        int w = 0, h = 0;
                        sourceSizeOf (*layer, sample, w, h);
                        sg_apply_pipeline (pipeline (Program::fill, lay, format));
                        apply (UB_video_corners, quadOf (placementOf (*layer, sample, canvasWidth, canvasHeight,
                                                                   static_cast<double> (w), static_cast<double> (h)),
                                                      1.0, 0.0, 1.0));
                        video_fill_t black {};
                        black.colour[3] = static_cast<float> (a);
                        apply (UB_video_fill, black);
                        sg_draw (0, 4, 1);
                    }
                }
                else if (layer->source == region::Source::fill)
                {
                    sg_apply_pipeline (pipeline (Program::fill, lay, format));
                    apply (UB_video_corners, quadOf (placementOf (*layer, sample, canvasWidth, canvasHeight, canvasWidth, canvasHeight),
                                                  1.0, 0.0, 1.0));
                    video_fill_t fill {};
                    const auto paint = paintAt (*layer, sample);
                    fill.colour[0] = static_cast<float> ((paint >> 16) & 0xffu) / 255.0f;
                    fill.colour[1] = static_cast<float> ((paint >> 8) & 0xffu) / 255.0f;
                    fill.colour[2] = static_cast<float> (paint & 0xffu) / 255.0f;
                    fill.colour[3] = static_cast<float> (a);
                    apply (UB_video_fill, fill);
                    sg_draw (0, 4, 1);
                }
                else if (layer->source == region::Source::picture)
                {
                    auto* held = picture (layer->file);

                    if (held == nullptr)
                        continue;

                    /*  ITS ROWS FROM THE TOP: the picture's bottom is the
                        texture's last row. */
                    sg_apply_pipeline (pipeline (Program::picture, lay, format));
                    bindPicture (held->view, *layer);
                    apply (UB_video_corners, quadOf (placementOf (*layer, sample, canvasWidth, canvasHeight,
                                                               static_cast<double> (held->width), static_cast<double> (held->height)),
                                                  1.0, 1.0, 0.0));
                    apply (UB_video_grade, gradeOf (*layer, sample, a));
                    sg_draw (0, 4, 1);
                }
                else if (layer->source == region::Source::movie)
                {
                    const auto* held = movieShown (*layer, sample);

                    if (held == nullptr)
                        continue;

                    sg_apply_pipeline (pipeline (held->q ? Program::movieQ : Program::movie, lay, format));
                    bindPicture (held->view, *layer);

                    /*  THE BLOCKS RUN FROM THE TOP ROW: the picture's top is
                        the texture's first row, its bottom `height` rows down. */
                    apply (UB_video_corners, quadOf (placementOf (*layer, sample, canvasWidth, canvasHeight,
                                                               static_cast<double> (held->width), static_cast<double> (held->height)),
                                                  static_cast<double> (held->width) / held->paddedWidth,
                                                  static_cast<double> (held->height) / held->paddedHeight, 0.0));
                    apply (UB_video_grade, movieGrade (*layer, sample, a, *held));
                    sg_draw (0, 4, 1);
                }
                else if (layer->source == region::Source::capture)
                {
                    /*  A CAPTURE (§44, YC): its input's newest picture, rows
                        from the top, drawn as a movie's frame is - opaque unless
                        its input says it sends alpha (61, AKF), a sender's
                        fourth byte being often anything. Nothing while none
                        has arrived. */
                    const auto found = inputs.find (layer->input);

                    if (found == inputs.end() || found->second.view.id == SG_INVALID_ID
                          || found->second.width <= 0 || found->second.height <= 0)
                        continue;

                    const auto& in = found->second;
                    sg_apply_pipeline (pipeline (Program::movie, lay, format));
                    bindPicture (in.view, *layer);
                    apply (UB_video_corners, quadOf (placementOf (*layer, sample, canvasWidth, canvasHeight,
                                                               static_cast<double> (in.width), static_cast<double> (in.height)),
                                                  1.0, 1.0, 0.0));
                    apply (UB_video_grade, gradeOf (*layer, sample, a));
                    sg_draw (0, 4, 1);
                }
                else if (layer->source == region::Source::text)
                {
                    /*  A TEXT CUE (namespace draft 61, AKJ): its words as the
                        renderer drew them, where they lie on the canvas's frame,
                        the frame moved as a fill's. Nothing until they are drawn. */
                    const auto shown = sources.text (layer->id);
                    auto* held = text (layer->id, shown);

                    if (held == nullptr)
                        continue;

                    sg_apply_pipeline (pipeline (Program::picture, lay, format));
                    bindPicture (held->view, *layer);
                    apply (UB_video_corners, quadOfPart (placementOf (*layer, sample, canvasWidth, canvasHeight,
                                                                      canvasWidth, canvasHeight),
                                                         shown.x0, shown.y0, shown.x1, shown.y1));
                    apply (UB_video_grade, neutralGrade (a, true));
                    sg_draw (0, 4, 1);
                }
                else if (layer->source == region::Source::mask)
                {
                    /*  OVER THE WHOLE CANVAS, its cover carried back onto the
                        frame its geometry moved - so an inverted mask moved or
                        shrunk covers outside that frame too, as the monitor's
                        does (namespace draft 61, AKP). */
                    sg_apply_pipeline (pipeline (Program::mask, lay, format));
                    apply (UB_video_corners, rectangle (-1.0, -1.0, 1.0, 1.0));

                    video_mask_t uniforms {};
                    const auto paint = paintAt (*layer, sample);
                    uniforms.colour[0] = static_cast<float> ((paint >> 16) & 0xffu) / 255.0f;
                    uniforms.colour[1] = static_cast<float> ((paint >> 8) & 0xffu) / 255.0f;
                    uniforms.colour[2] = static_cast<float> (paint & 0xffu) / 255.0f;
                    uniforms.colour[3] = static_cast<float> (a);
                    apply (UB_video_mask, uniforms);
                    apply (UB_video_cover, coverOf (layer->shape, placementOf (*layer, sample, canvasWidth, canvasHeight,
                                                                               canvasWidth, canvasHeight), false));
                    sg_draw (0, 4, 1);
                }
            }

            /*  THE CANVAS'S LEVEL (namespace draft §38, WT): the whole
                composite taken towards black, once, over every layer. */
            if (const auto level = levelOf ? levelOf (canvasId) : 1.0; level < 1.0)
            {
                sg_apply_pipeline (pipeline (Program::fill, Lay::dim, format));
                apply (UB_video_corners, rectangle (-1.0, -1.0, 1.0, 1.0));
                video_fill_t fill {};
                fill.colour[3] = static_cast<float> (1.0 - level);
                apply (UB_video_fill, fill);
                sg_draw (0, 4, 1);
            }

            sg_end_pass();
        }

        void bindPicture (sg_view view, const region::LayerReading& layer)
        {
            sg_bindings bindings {};
            bindings.views[VIEW_video_picture] = view;
            bindings.samplers[SMP_video_picture_smp] = linear;
            bindings.views[VIEW_video_grade_tables] = tableFor (layer);
            bindings.samplers[SMP_video_grade_smp] = nearest;
            sg_apply_bindings (bindings);
        }

        //==============================================================================
        /*  A PICTURE THROUGH A MESH: the 65 by 65 points where the mesh sends
            each point of the grid (Mapping.h), made again only when the mesh
            changes - one geometry a pass, under `key`. */
        struct HeldMesh
        {
            sg_buffer buffer {};
            Mesh drawn;
            bool used = false;
            std::chrono::steady_clock::time_point lastUsed {};
        };

        sg_buffer meshFor (const std::string& key, const Mesh& mesh)
        {
            auto& held = meshes[key];
            held.used = true;

            if (held.buffer.id != SG_INVALID_ID && held.drawn.columns == mesh.columns && held.drawn.rows == mesh.rows
                  && held.drawn.x == mesh.x && held.drawn.y == mesh.y)
                return held.buffer;

            if (held.buffer.id != SG_INVALID_ID)
                sg_destroy_buffer (held.buffer);

            std::vector<float> vertices;
            vertices.reserve (static_cast<std::size_t> (4 * (meshSteps + 1) * (meshSteps + 1)));

            for (int row = 0; row <= meshSteps; ++row)
                for (int column = 0; column <= meshSteps; ++column)
                {
                    const auto s = static_cast<double> (column) / meshSteps;
                    const auto t = static_cast<double> (row) / meshSteps;
                    double x = 0.0, y = 0.0;
                    meshAt (mesh, s, t, x, y);

                    //  Where it lands, -1..1 with y up; which point of the picture, t down.
                    vertices.push_back (static_cast<float> (2.0 * x - 1.0));
                    vertices.push_back (static_cast<float> (1.0 - 2.0 * y));
                    vertices.push_back (static_cast<float> (s));
                    vertices.push_back (static_cast<float> (t));
                }

            sg_buffer_desc desc {};
            desc.usage.vertex_buffer = true;
            desc.data = rangeOf (vertices.data(), vertices.size() * sizeof (float));
            held.buffer = sg_make_buffer (desc);
            held.drawn = mesh;
            return held.buffer;
        }

        /*  THE WARP'S DRAW, in a pass already begun: `texture` through `mesh`,
            calibrated by `cdl` or laid by `opacity`. */
        void warp (const std::string& meshKey, const Mesh& mesh, sg_view texture, sg_pixel_format format, Lay lay,
                   const Cdl* cdl, double opacity, bool keepAlpha = false)
        {
            sg_apply_pipeline (pipeline (Program::warp, lay, format));

            sg_bindings bindings {};
            bindings.vertex_buffers[0] = meshFor (meshKey, mesh);
            bindings.index_buffer = meshIndices;
            bindings.views[VIEW_video_canvas] = texture;
            bindings.samplers[SMP_video_canvas_smp] = linear;
            sg_apply_bindings (bindings);

            video_warp_t uniforms {};

            if (cdl != nullptr)
                for (int n = 0; n < 3; ++n)
                {
                    uniforms.slope[n] = static_cast<float> (cdl->slope[n]);
                    uniforms.offset[n] = static_cast<float> (cdl->offset[n]);
                    uniforms.power[n] = static_cast<float> (cdl->power[n]);
                }

            uniforms.slope[3] = keepAlpha ? 1.0f : 0.0f;
            uniforms.misc[0] = cdl != nullptr ? static_cast<float> (cdl->saturation) : 1.0f;
            uniforms.misc[1] = static_cast<float> (opacity);
            uniforms.misc[2] = cdl != nullptr ? 1.0f : 0.0f;
            uniforms.misc[3] = originTopLeft ? 0.0f : 1.0f;
            apply (UB_video_warp, uniforms);
            sg_draw (0, meshSteps * meshSteps * 6, 1);
        }

        /*  WHICH PROJECTOR IS WHICH (Mapping.h's identifyPattern): a thick
            frame in the output's colour and its number on a black plate - thin
            fills, in the display's own pixels. `number` is its place in the
            configuration's outputs, from one, which is the Video tab's order. */
        void testPattern (int number, int width, int height, sg_pixel_format format)
        {
            const auto pattern = identifyPattern (number, width, height);
            const auto bar = [&] (const GridBar& at, const float (&rgb)[3])
            {
                const auto ndcX = [width] (int px) { return 2.0 * px / std::max (1, width) - 1.0; };
                const auto ndcY = [height] (int py) { return 2.0 * py / std::max (1, height) - 1.0; };
                apply (UB_video_corners, rectangle (ndcX (at.x), ndcY (at.y), ndcX (at.x + at.w), ndcY (at.y + at.h)));
                video_fill_t fill {};
                fill.colour[0] = rgb[0];
                fill.colour[1] = rgb[1];
                fill.colour[2] = rgb[2];
                fill.colour[3] = 1.0f;
                apply (UB_video_fill, fill);
                sg_draw (0, 4, 1);
            };

            static constexpr float black[3] { 0.0f, 0.0f, 0.0f };
            sg_apply_pipeline (pipeline (Program::fill, Lay::none, format));

            for (const auto& edge : pattern.frame)
                bar (edge, pattern.colour);

            bar (pattern.plate, black);

            for (const auto& segment : pattern.digits)
                bar (segment, pattern.colour);
        }

        /*  An output's place in the configuration, from one: the number Identify shows. */
        int identifyNumber (const std::string& outputId) const
        {
            for (std::size_t at = 0; at < config.outputs.size(); ++at)
                if (config.outputs[at].id == outputId)
                    return static_cast<int> (at) + 1;

            return 1;
        }

        /*  A CANVAS'S ALIGNMENT GRID (`videoOutput.grid`, namespace draft
            §68, ANX): white lines on black at the canvas's own size, made once
            for each size asked for and kept while an output draws it - then
            bent through each pass's mesh after its picture, so the projected
            lines show exactly what the warp does. Invalid for a canvas the
            configuration does not hold. Outside any pass. */
        sg_view grid (const std::string& canvasId)
        {
            const region::CanvasReading* reading = nullptr;

            for (const auto& canvasReading : config.canvases)
                if (canvasReading.id == canvasId)
                    reading = &canvasReading;

            if (reading == nullptr)
                return {};

            const auto width = std::max (1, reading->width);
            const auto height = std::max (1, reading->height);
            const auto key = "grid:" + std::to_string (width) + "x" + std::to_string (height);
            const auto known = targets.find (key);
            const std::uint32_t before = known != targets.end() ? known->second.image.id : std::uint32_t { SG_INVALID_ID };
            auto& held = offscreen (key, width, height, canvasFormat);
            usedTargets.insert (key);

            if (held.image.id == SG_INVALID_ID)
                return {};

            //  Drawn when it is made, and never again while it is kept.
            if (held.image.id != before)
            {
                sg_pass pass {};
                pass.attachments.colors[0] = held.colour;
                pass.action.colors[0].load_action = SG_LOADACTION_CLEAR;
                pass.action.colors[0].clear_value = { 0.0f, 0.0f, 0.0f, 0.0f };
                sg_begin_pass (pass);
                sg_apply_pipeline (pipeline (Program::fill, Lay::none, canvasFormat));

                video_fill_t fill {};
                fill.colour[0] = fill.colour[1] = fill.colour[2] = fill.colour[3] = 1.0f;

                const auto ndcX = [width] (int px) { return 2.0 * px / width - 1.0; };
                const auto ndcY = [height] (int py) { return 2.0 * py / height - 1.0; };

                for (const auto& bar : gridBars (width, height))
                {
                    apply (UB_video_corners, rectangle (ndcX (bar.x), ndcY (bar.y), ndcX (bar.x + bar.w), ndcY (bar.y + bar.h)));
                    apply (UB_video_fill, fill);
                    sg_draw (0, 4, 1);
                }

                sg_end_pass();
            }

            return held.texture;
        }

        //==============================================================================
        sg_view canvas (const std::string& id, std::int64_t sample)
        {
            const region::CanvasReading* reading = nullptr;

            for (const auto& canvasReading : config.canvases)
                if (canvasReading.id == id)
                    reading = &canvasReading;

            if (reading == nullptr)
                return {};

            auto& held = offscreen ("canvas:" + id, std::max (1, reading->width), std::max (1, reading->height),
                                    canvasFormat);

            if (const auto drawn = drawnAt.find (id); drawn == drawnAt.end() || drawn->second != sample)
            {
                composite (id, *reading, sample, held);
                drawnAt[id] = sample;
            }

            usedTargets.insert ("canvas:" + id);
            return held.texture;
        }

        void drawOutput (const region::OutputReading& output, std::int64_t sample, const Target& into)
        {
            const auto width = std::max (1, into.viewWidth);
            const auto height = std::max (1, into.viewHeight);

            /*  A KEYED CARD OUTPUT (§71, APG) keeps its canvases' alpha, and
                is begun see-through; every other output is as it was. */
            const auto keepAlpha = output.toCard() && output.key != region::CardKey::off;

            //  A zoned output's own canvas and its zones, bottom first (§40, WY).
            struct Pass
            {
                sg_view texture;
                Lay lay;
                double opacity;
                const Mesh* mesh;
                sg_view grid {};    ///< its canvas's alignment grid, when the output shows it (ANX)
            };

            std::vector<Pass> passes;

            //  The grid of a pass's canvas, made before any pass of this output begins.
            const auto gridOf = [this, &output] (const std::string& canvasId)
            {
                return output.grid ? grid (canvasId) : sg_view {};
            };

            if (const auto own = canvas (output.canvas, sample); own.id != SG_INVALID_ID)
                passes.push_back ({ own, Lay::normal, 1.0, &output.mesh, gridOf (output.canvas) });

            for (const auto& zone : output.zones)
                if (zone.opacity > 0.0)
                    if (const auto texture = canvas (zone.canvas, sample); texture.id != SG_INVALID_ID)
                        passes.push_back ({ texture, layOf (zone.blend), zone.opacity, &zone.mesh, gridOf (zone.canvas) });

            /*  THE ALIGNMENT GRIDS (§68, ANX), each bent through its pass's
                mesh, white over the picture - added, so its black is nothing
                and its lines are white whatever lies under them. A zoned
                output lays them after every picture, so no zone hides another
                one's lines. */
            const auto drawGrids = [&] (sg_pixel_format format, bool zonedKeys)
            {
                for (std::size_t n = 0; n < passes.size(); ++n)
                    if (passes[n].grid.id != SG_INVALID_ID)
                        warp (output.id + (zonedKeys ? "#" + std::to_string (n) : std::string ("#out")), *passes[n].mesh,
                              passes[n].grid, format, Lay::add, nullptr, 1.0);
            };

            sg_view calibrated {};
            const Mesh* calibratedMesh = &output.mesh;

            /*  ZONES are laid on an offscreen picture of the whole output, in
                display space, and that calibrated once (XF). */
            if (! output.zones.empty())
            {
                auto& whole = offscreen ("output:" + output.id, width, height, canvasFormat);
                usedTargets.insert ("output:" + output.id);
                sg_begin_pass (keepAlpha ? passClear (whole.colour) : passInto (whole.colour));

                for (std::size_t n = 0; n < passes.size(); ++n)
                    warp (output.id + "#" + std::to_string (n), *passes[n].mesh, passes[n].texture, canvasFormat,
                          passes[n].lay, nullptr, passes[n].opacity, keepAlpha);

                drawGrids (canvasFormat, true);
                sg_end_pass();
                calibrated = whole.texture;
                calibratedMesh = &identityMesh;
            }
            else if (! passes.empty())
            {
                calibrated = passes.front().texture;
            }

            auto pass = passInto (into);

            if (keepAlpha)
                pass.action.colors[0].clear_value = { 0.0f, 0.0f, 0.0f, 0.0f };

            sg_begin_pass (pass);
            sg_apply_viewport (into.viewX, into.viewY, width, height, true);

            if (calibrated.id != SG_INVALID_ID)
                warp (output.id + "#out", *calibratedMesh, calibrated, into.format, Lay::none, &output.cdl, 1.0, keepAlpha);

            //  Unzoned, the grid through the output's own mesh after the calibrated picture.
            if (output.zones.empty() && calibrated.id != SG_INVALID_ID)
                drawGrids (into.format, false);

            if (output.testPattern)
                testPattern (identifyNumber (output.id), width, height, into.format);

            sg_end_pass();
        }

        void endFrame()
        {
            /*  KEPT A QUARTER OF A SECOND PAST ITS LAST USE (audit 2026-12-26,
                B39), and not to the end of the pass that did not draw it: two
                displays that do not refresh together are drawn in passes of
                their own, and each threw away the other's canvas and stills to
                be uploaded again on the next. */
            constexpr auto keptFor = std::chrono::milliseconds (250);
            const auto now = std::chrono::steady_clock::now();

            const auto sweep = [now, keptFor] (auto& held, auto&& letGo)
            {
                for (auto at = held.begin(); at != held.end();)
                {
                    if (at->second.used)
                    {
                        at->second.used = false;
                        at->second.lastUsed = now;
                        ++at;
                        continue;
                    }

                    if (now - at->second.lastUsed < keptFor)
                    {
                        ++at;
                        continue;
                    }

                    letGo (at->second);
                    at = held.erase (at);
                }
            };

            sweep (pictures, [] (HeldPicture& held) { release (held.view); release (held.image); });
            sweep (movies, [] (HeldMovie& held) { release (held.view); release (held.image); });
            sweep (tables, [] (HeldTable& held) { release (held.view); release (held.image); });
            sweep (meshes, [] (HeldMesh& held) { if (held.buffer.id != SG_INVALID_ID) sg_destroy_buffer (held.buffer); });

            /*  A canvas or a zoned output's picture is kept while it is drawn,
                and a picture made for a test or a sender while it is asked for. */
            for (auto at = targets.begin(); at != targets.end();)
            {
                const auto ownKey = at->first.rfind ("own:", 0) == 0;

                if (usedTargets.count (at->first) > 0)
                    at->second.lastUsed = now;

                if (ownKey || now - at->second.lastUsed < keptFor)
                {
                    ++at;
                    continue;
                }

                release (at->second.texture);
                release (at->second.colour);
                release (at->second.image);
                at = targets.erase (at);
            }

            usedTargets.clear();
        }

        //==============================================================================
        const Sources& sources;
        region::ConfigReading config;
        std::vector<region::LayerReading> layers;
        std::function<double (const std::string&)> levelOf;
        std::map<std::string, std::int64_t> drawnAt;
        std::set<std::string> usedTargets;

        std::array<sg_shader, static_cast<std::size_t> (Program::count)> shaders {};
        std::map<std::tuple<int, int, int>, sg_pipeline> pipelines;
        sg_sampler linear {}, nearest {};
        sg_image identityTable {};
        sg_view identityTableView {};
        sg_buffer meshIndices {};
        const Mesh identityMesh = Mesh::identity();

        std::map<std::string, Offscreen> targets;
        std::map<std::string, HeldPicture> pictures;
        std::map<std::string, HeldMovie> movies;
        std::map<std::string, HeldTable> tables;
        std::map<std::string, HeldMesh> meshes;

        struct InputPicture
        {
            sg_view view {};
            int width = 0;
            int height = 0;
        };

        std::map<std::string, InputPicture> inputs;
        std::map<std::string, InputPicture> returns;

        /*  WHICH CUE HOLDS EACH INSERT this frame (YG): the latest brought up
            of those going through it - and how many go through it. */
        std::map<std::string, const region::LayerReading*> holders;
        std::map<std::string, int> users;

        bool originTopLeft = true;
        sg_pixel_format canvasFormat = SG_PIXELFORMAT_RGBA16;
        bool dxtReady = false;
        bool bgraReady = false;
    };

    //==============================================================================
    Painter::Painter (const Sources& sourcesToRead) : impl (std::make_unique<Impl> (sourcesToRead)) {}
    Painter::~Painter() = default;

    bool Painter::make (std::string& why)
    {
        return impl->make (why);
    }

    void Painter::setInputPicture (const std::string& inputId, sg_view picture, int width, int height)
    {
        if (picture.id == SG_INVALID_ID)
        {
            impl->inputs.erase (inputId);
            return;
        }

        impl->inputs[inputId] = { picture, width, height };
    }

    void Painter::beginFrame (const region::ConfigReading& config, std::vector<region::LayerReading> layers,
                              std::function<double (const std::string&)> levelOf)
    {
        impl->config = config;
        impl->layers = std::move (layers);
        impl->levelOf = std::move (levelOf);
        impl->drawnAt.clear();

        //  Of the cues through each insert, the later brought up holds it (YG).
        impl->holders.clear();
        impl->users.clear();

        for (const auto& layer : impl->layers)
        {
            if (layer.insert.empty())
                continue;

            ++impl->users[layer.insert];
            auto& holder = impl->holders[layer.insert];

            if (holder == nullptr || layer.order > holder->order)
                holder = &layer;
        }
    }

    void Painter::setInsertReturn (const std::string& insertId, sg_view picture, int width, int height)
    {
        if (picture.id == SG_INVALID_ID)
        {
            impl->returns.erase (insertId);
            return;
        }

        impl->returns[insertId] = { picture, width, height };
    }

    bool Painter::drawInsertPicture (const std::string& insertId, std::int64_t sample, sg_pixel_format format)
    {
        const auto holder = impl->holders.find (insertId);

        if (holder == impl->holders.end() || holder->second == nullptr)
            return false;

        int width = 0, height = 0;
        impl->sourceSizeOf (*holder->second, sample, width, height);
        auto& into = impl->offscreen ("own:insert:" + insertId, width, height, format);
        return impl->drawAlone (*holder->second, sample, into);
    }

    bool Painter::drawInsertBlack (const std::string& insertId, sg_pixel_format format)
    {
        //  The size it last sent, else 1920 by 1080.
        auto width = 1920, height = 1080;

        if (const auto found = impl->targets.find ("own:insert:" + insertId); found != impl->targets.end())
        {
            width = found->second.width;
            height = found->second.height;
        }

        auto& into = impl->offscreen ("own:insert:" + insertId, std::max (16, width), std::max (16, height), format);
        sg_begin_pass (Impl::passInto (into.colour));
        sg_end_pass();
        return true;
    }

    sg_image Painter::insertImage (const std::string& insertId) const
    {
        const auto found = impl->targets.find ("own:insert:" + insertId);
        return found != impl->targets.end() ? found->second.image : sg_image {};
    }

    int Painter::insertUsers (const std::string& insertId) const
    {
        const auto found = impl->users.find (insertId);
        return found != impl->users.end() ? found->second : 0;
    }

    sg_view Painter::canvas (const std::string& id, std::int64_t sample)
    {
        return impl->canvas (id, sample);
    }

    void Painter::drawOutput (const region::OutputReading& output, std::int64_t sample, const Target& into)
    {
        impl->drawOutput (output, sample, into);
    }

    void Painter::keepPictures (const std::vector<std::string>& paths, std::size_t budgetBytes)
    {
        impl->keepPictures (paths, budgetBytes);
    }

    bool Painter::settledAhead (const std::string& path) const
    {
        return impl->settled.count (path) > 0;
    }

    std::uint64_t Painter::uploadsAhead() const noexcept
    {
        return impl->uploadedAhead;
    }

    void Painter::endFrame()
    {
        impl->endFrame();
    }

    sg_image Painter::canvasImage (const std::string& id) const
    {
        const auto found = impl->targets.find ("canvas:" + id);
        return found != impl->targets.end() ? found->second.image : sg_image {};
    }

    Target Painter::offscreenTarget (const std::string& key, int width, int height, sg_pixel_format format)
    {
        auto& held = impl->offscreen ("own:" + key, std::max (1, width), std::max (1, height), format);

        Target target;
        target.colour = held.colour;
        target.format = format;
        target.width = target.viewWidth = held.width;
        target.height = target.viewHeight = held.height;
        return target;
    }

    sg_image Painter::packV210 (const std::string& key, const std::string& into, int words)
    {
        const auto found = impl->targets.find ("own:" + key);

        if (found == impl->targets.end() || words <= 0)
            return {};

        const auto source = found->second;
        auto& packed = impl->offscreen ("own:" + into, words, source.height, SG_PIXELFORMAT_RGBA8);

        sg_begin_pass (Impl::passInto (packed.colour));
        sg_apply_pipeline (impl->pipeline (Program::v210, Lay::none, SG_PIXELFORMAT_RGBA8));

        sg_bindings bindings {};
        bindings.views[VIEW_video_card_picture] = source.texture;
        bindings.samplers[SMP_video_card_picture_smp] = impl->nearest;
        sg_apply_bindings (bindings);

        apply (UB_video_corners, rectangle (-1.0, -1.0, 1.0, 1.0));
        video_v210_t uniforms {};
        uniforms.v210_size[0] = static_cast<float> (source.width);
        uniforms.v210_size[1] = static_cast<float> (source.height);
        apply (UB_video_v210, uniforms);
        sg_draw (0, 4, 1);
        sg_end_pass();
        return packed.image;
    }

    void Painter::releaseOffscreen (const std::string& key)
    {
        const auto found = impl->targets.find ("own:" + key);

        if (found == impl->targets.end())
            return;

        release (found->second.texture);
        release (found->second.colour);
        release (found->second.image);
        impl->targets.erase (found);
    }

    sg_image Painter::offscreenImage (const std::string& key) const
    {
        const auto found = impl->targets.find ("own:" + key);
        return found != impl->targets.end() ? found->second.image : sg_image {};
    }
}

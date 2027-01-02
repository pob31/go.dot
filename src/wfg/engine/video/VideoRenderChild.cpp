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

#include <wfg/engine/video/VideoRenderChild.h>

#include <wfg/engine/app/MachinePower.h>
#include <wfg/engine/app/Spaces.h>
#include <wfg/engine/plugin/ProcessUtil.h>
#include <wfg/engine/video/Compositor.h>
#include <wfg/engine/video/Displays.h>
#include <wfg/engine/video/Ffmpeg.h>
#include <wfg/engine/video/Hap.h>
#include <wfg/engine/video/Movie.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/video/PipedChild.h>
#include <wfg/engine/video/TextLook.h>
#include <wfg/engine/video/TextRaster.h>
#include <wfg/engine/video/VideoClock.h>
#include <wfg/engine/video/VideoRegion.h>
#include <wfg/engine/audio/CardSound.h>
#include <wfg/engine/video/render/Card.h>
#include <wfg/engine/video/render/SoundPlacer.h>
#include <wfg/engine/video/render/Gpu.h>
#include <wfg/engine/video/render/Painter.h>
#include <wfg/engine/video/render/Projector.h>
#include <wfg/engine/video/render/Receiver.h>
#include <wfg/engine/video/render/Sender.h>

#include <juce_gui_basics/juce_gui_basics.h>
#include <juce_opengl/juce_opengl.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <functional>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <set>
#include <string>
#include <thread>
#include <vector>

#if JUCE_MAC
/*  Declared here as PluginEditorChild.cpp declares it, and for its reason:
    runDispatchLoop is [NSApp run], and there is no NSApp unless it is made. */
namespace juce { void initialiseNSApplication(); }
#endif

namespace wfg::video
{
    namespace
    {
        std::string optionFrom (const std::vector<std::string>& args, const char* name)
        {
            const std::string prefix = std::string (name) + "=";

            for (const auto& arg : args)
                if (arg.rfind (prefix, 0) == 0)
                    return arg.substr (prefix.size());

            return {};
        }

        bool hasFlag (const std::vector<std::string>& args, const char* flag)
        {
            return std::find (args.begin(), args.end(), std::string (flag)) != args.end();
        }

        std::int64_t steadyNanos() noexcept
        {
            return std::chrono::duration_cast<std::chrono::nanoseconds> (
                       std::chrono::steady_clock::now().time_since_epoch()).count();
        }

        /*  EVERY LAYER THE ENGINE HOLDS, copied out of the region: what a
            frame is drawn from. One for each thread that reads them, which
            goes on seeing one that is being written (`LayerKeeper`). */
        class LayersReader
        {
        public:
            std::vector<region::LayerReading> read (const region::Region& r)
            {
                std::vector<region::LayerReading> out;

                for (std::size_t at = 0; at < kept.size(); ++at)
                    if (const auto* layer = kept[at].read (r.layers[at]))
                        out.push_back (*layer);

                return out;
            }

        private:
            std::vector<region::LayerKeeper> kept = std::vector<region::LayerKeeper> (static_cast<std::size_t> (region::maxLayers));
        };

        /*  THE CLOCK AS ONE READER SEES IT: fed from the region whenever the
            engine has written a new pair, read at whatever moment is asked. */
        struct ClockReader
        {
            std::int64_t sampleAt (const region::Region& r, std::int64_t nanos)
            {
                const auto pair = region::readClock (r);

                /*  THE SHOW LET GO AFTER A HOLD (PRD §3.34): the count stood
                    while the steady clock went on, so the line starts again
                    from the next pair rather than slewing the pause out. */
                if (pair.heldAt < 0 && wasHeld)
                    estimate.forget();

                wasHeld = pair.heldAt >= 0;

                if (pair.nanos != lastNanos)
                {
                    estimate.feed (pair.sample, pair.nanos, pair.sampleRate);
                    lastNanos = pair.nanos;
                }

                /*  AND WHILE IT IS HELD, no picture past where the count will
                    stand: the line runs on, the pictures stop there - never
                    ahead of the sound and then back. */
                const auto at = estimate.sampleAt (nanos);
                return pair.heldAt >= 0 && at > pair.heldAt ? pair.heldAt : at;
            }

            ClockEstimate estimate;
            std::int64_t lastNanos = 0;
            bool wasHeld = false;
        };

        //==============================================================================
        /*  THE PICTURES THE RENDERER HAS READ (§36, VX): decoded on a thread of
            their own - never a window's drawing thread, whose next frame must
            not wait for a disk - and held while somebody wants them: a layer
            showing one, or the engine's standby list. A file that will not read
            is remembered as such, and its layer stays black. */
        class PictureStore final : private juce::Thread
        {
            //  What Direct3D 11 and Metal take a side, and most cards under OpenGL.
            static constexpr int mostTexels = 16384;

        public:
            PictureStore() : juce::Thread ("video pictures")  { startThread(); }
            ~PictureStore() override                            { stopThread (4000); }

            /*  The paths wanted now, IN THE ORDER THEY ARE READ - what is on a
                layer first, then what the engine named to read ahead, the
                focused list's first (namespace draft §48); any other picture
                is let go. */
            void want (const std::vector<std::string>& paths)
            {
                {
                    const std::lock_guard<std::mutex> hold (lock);
                    wanted = paths;

                    for (auto at = held.begin(); at != held.end();)
                        at = std::find (wanted.begin(), wanted.end(), at->first) != wanted.end() ? std::next (at)
                                                                                                 : held.erase (at);
                }

                notify();
            }

            /*  HOW FAR ONE HAS GOT (§48): read and ready, failed and why, or
                still being read. */
            region::HeldReading statusOf (const std::string& path) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = held.find (path);

                if (found == held.end())
                    return { path, region::HeldState::reading };

                if (found->second.failed)
                    return { path, region::HeldState::failed, found->second.problem };

                return { path, region::HeldState::ready };
            }

            /*  The picture at `path`, or an invalid image while it is being
                read - and its version, which moves when it is read again. */
            juce::Image get (const std::string& path, std::uint64_t& version) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = held.find (path);

                if (found == held.end())
                    return {};

                version = found->second.version;
                return found->second.image;
            }

        private:
            struct Held
            {
                juce::Image image;
                std::uint64_t version = 0;
                bool failed = false;
                std::string problem {};
            };

            void run() override
            {
                while (! threadShouldExit())
                {
                    std::string next;

                    {
                        const std::lock_guard<std::mutex> hold (lock);

                        for (const auto& path : wanted)
                            if (held.count (path) == 0)
                            {
                                next = path;
                                break;
                            }
                    }

                    if (next.empty())
                    {
                        wait (100);
                        continue;
                    }

                    /*  READ OUTSIDE THE LOCK: a large picture takes a while, and
                        the windows ask for the others meanwhile. */
                    const juce::File file (juce::String::fromUTF8 (next.c_str()));
                    auto image = juce::ImageFileFormat::loadFrom (file);

                    /*  HELD AS A SOFTWARE IMAGE, in ARGB: JUCE 8's own type on
                        Windows lives on the GPU (Direct2D), and is read back
                        from a thread like this one, or a window's drawing
                        thread, at its peril. */
                    if (image.isValid())
                        image = juce::SoftwareImageType().convert (image.convertedToFormat (juce::Image::ARGB));

                    /*  AND NO LARGER THAN A CARD TAKES (audits 2026-12-26, B126,
                        and 2026-12-27, gpu-6), scaled down here: on the thread
                        that draws, it held every output for the better part of a
                        second. */
                    if (image.isValid() && std::max (image.getWidth(), image.getHeight()) > mostTexels)
                    {
                        const auto by = static_cast<double> (mostTexels) / std::max (image.getWidth(), image.getHeight());
                        image = image.rescaled (std::clamp (juce::roundToInt (image.getWidth() * by), 1, mostTexels),
                                                std::clamp (juce::roundToInt (image.getHeight() * by), 1, mostTexels));
                    }

                    //  Why not, in words the cue's row can carry (§48).
                    const auto problem = image.isValid() ? std::string {}
                                       : file.existsAsFile() ? std::string ("not a picture this build reads")
                                                             : std::string ("not found");

                    const std::lock_guard<std::mutex> hold (lock);

                    if (std::find (wanted.begin(), wanted.end(), next) != wanted.end())
                        held[next] = Held { image, ++versions, ! image.isValid(), problem };
                }
            }

            mutable std::mutex lock;
            std::vector<std::string> wanted;
            std::map<std::string, Held> held;
            std::uint64_t versions = 0;
        };

        //==============================================================================
        /*  THE WORDS THE RENDERER HAS DRAWN (namespace draft 61, AKL): each text
            layer's - and the picked cue's tile's - drawn on a thread of their
            own, as pictures are read on theirs, so a title with a blurred outline
            never holds a window's next frame; and held while the layer is up. THE
            LAST DRAWING STAYS until the next is ready, so words changing never
            flash; a layer whose words were never drawn shows nothing meanwhile. */
        class TextStore final : private juce::Thread
        {
        public:
            struct Want
            {
                std::string key;                ///< the layer's identifier, or the tile's word
                TextLook look;
                std::uint32_t fill = 0;
                int canvasWidth = 0;
                int canvasHeight = 0;
                double scale = 1.0;
            };

            TextStore() : juce::Thread ("video text")  { startThread(); }
            ~TextStore() override                       { stopThread (4000); }

            /*  The words wanted now; any other drawing is let go. */
            void want (std::vector<Want> wants)
            {
                {
                    const std::lock_guard<std::mutex> hold (lock);
                    wanted = std::move (wants);

                    for (auto at = held.begin(); at != held.end();)
                    {
                        const auto stillWanted = std::any_of (wanted.begin(), wanted.end(),
                                                              [&at] (const Want& w) { return w.key == at->first; });
                        at = stillWanted ? std::next (at) : held.erase (at);
                    }
                }

                notify();
            }

            render::TextPicture get (const std::string& key) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = held.find (key);
                return found != held.end() ? found->second.picture : render::TextPicture {};
            }

        private:
            struct Held
            {
                Want drawnFor;
                render::TextPicture picture;
            };

            static bool same (const Want& a, const Want& b) noexcept
            {
                return a.key == b.key && sameTextLook (a.look, b.look) && a.fill == b.fill
                    && a.canvasWidth == b.canvasWidth && a.canvasHeight == b.canvasHeight
                    && std::abs (a.scale - b.scale) < 1.0e-9;
            }

            void run() override
            {
                while (! threadShouldExit())
                {
                    Want next;
                    auto found = false;

                    {
                        const std::lock_guard<std::mutex> hold (lock);

                        for (const auto& w : wanted)
                        {
                            const auto drawn = held.find (w.key);

                            if (drawn == held.end() || ! same (drawn->second.drawnFor, w))
                            {
                                next = w;
                                found = true;
                                break;
                            }
                        }
                    }

                    if (! found)
                    {
                        wait (100);
                        continue;
                    }

                    //  DRAWN OUTSIDE THE LOCK: the windows ask for the others meanwhile.
                    const auto drawing = rasteriseText (next.look, next.fill, next.canvasWidth, next.canvasHeight, next.scale);

                    const std::lock_guard<std::mutex> hold (lock);
                    const auto stillWanted = std::any_of (wanted.begin(), wanted.end(),
                                                          [&next] (const Want& w) { return same (w, next); });

                    if (stillWanted)
                        held[next.key] = Held { next, render::TextPicture { drawing.image, ++versions, drawing.x0, drawing.y0,
                                                                            drawing.x1, drawing.y1 } };
                }
            }

            mutable std::mutex lock;
            std::vector<Want> wanted;
            std::map<std::string, Held> held;
            std::uint64_t versions = 0;
        };

        //==============================================================================
        /*  THE MOVIES THE RENDERER IS PLAYING (namespace draft 37): each file
            opened once, on a thread of its own, and its frames read and
            unpacked a few ahead of where each playhead is - a disk read and a
            copy each, which is what HAP is for. A frame is handed out whole and
            never changed, so the drawing thread holds it without a lock while
            it uploads it (render/Painter.h's MovieFrame: HAP's blocks, or a
            preview's straight RGBA, namespace draft 37.5, WF). */
        using MovieFrame = render::MovieFrame;

        class MovieStore final : private juce::Thread
        {
        public:
            MovieStore() : juce::Thread ("video movies")
            {
                startThread();
                opener.startThread();
                previewer.startThread();
            }

            ~MovieStore() override
            {
                //  All three asked first, so the waits run together; the members go after this.
                signalThreadShouldExit();
                opener.signalThreadShouldExit();
                previewer.signalThreadShouldExit();
                previewer.stopThread (4000);
                opener.stopThread (4000);
                stopThread (4000);
            }

            /*  Each movie a layer plays now, and the frame its playhead is on.
                Replaces the layers' list, asked every pass; what the engine
                named to read ahead is a list of its own (below). THE ONE PLACE
                a file is let go of (§91, AVI): named by neither list, as both
                stand in this pass. */
            void want (const std::map<std::string, int>& frames)
            {
                {
                    const std::lock_guard<std::mutex> hold (lock);
                    wanted = frames;
                    letGoOfUnwanted();
                    shown.trim ([this] (const std::string& path) { return held.count (path) > 0; });
                }

                wake();
            }

            /*  WHAT THE ENGINE NAMED TO READ AHEAD (namespace draft §48): each
                movie, the second GO will start it at and which way it will play
                - opened, and its frames from there read, beside whatever the
                layers want; let go when neither wants it. Replaced only when the
                engine's list changes. NOTHING IS LET GO OF HERE (§91, AVI): the
                pass reads this list before the layers, and the Runner writes a
                GO's layer before the list that no longer names its file - a trim
                here, against the layers of the pass before, let go of a file read
                ahead in the very pass a layer named it. `want` trims, with both. */
            struct Ahead
            {
                std::string path;
                double seconds = 0.0;
                int direction = 1;
            };

            void prepare (const std::vector<Ahead>& movies)
            {
                {
                    const std::lock_guard<std::mutex> hold (lock);
                    prepared = movies;
                }

                wake();
            }

            /*  HOW FAR ONE HAS GOT (§48, AAQ): ready once it is open with the
                frame at `seconds` and the three after it, the way it plays,
                read; failed and why; being read otherwise. */
            region::HeldReading statusOf (const std::string& path, double seconds, int direction) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = held.find (path);

                if (found == held.end() || ! (found->second.open || found->second.failed))
                    return { path, region::HeldState::reading };

                const auto& entry = found->second;

                if (entry.failed)
                    return { path, region::HeldState::failed, entry.problem };

                const auto count = static_cast<int> (entry.info.frames.size());
                const auto first = entry.info.frameAt (seconds);

                if (first < 0 || count <= 0)
                    return { path, region::HeldState::reading };

                for (int ahead = 0; ahead < std::min (4, count); ++ahead)
                    if (entry.frames.count (((first + direction * ahead) % count + count) % count) == 0)
                        return { path, region::HeldState::reading };

                return { path, region::HeldState::ready };
            }

            /*  The frame showing at `seconds`, by the file's own index: -1
                before the file is open. */
            int frameAt (const std::string& path, double seconds) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = held.find (path);
                return found != held.end() && found->second.open ? found->second.info.frameAt (seconds) : -1;
            }

            bool sizeOf (const std::string& path, int& width, int& height) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = held.find (path);

                if (found == held.end() || ! found->second.open)
                    return false;

                width = found->second.info.width;
                height = found->second.info.height;
                return true;
            }

            /*  Frame `index` if it has been read, else the nearest read before
                it - a frame late rather than a black one. */
            std::shared_ptr<const MovieFrame> frame (const std::string& path, int index) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = held.find (path);

                if (found == held.end() || found->second.frames.empty())
                    return {};

                auto at = found->second.frames.upper_bound (index);

                if (at == found->second.frames.begin())
                    return {};

                return std::prev (at)->second;
            }

            /*  What a layer shows of the movie at `seconds`: the same, and where
                there is none its last (`LastFrames`). In one lock, asked at every
                point of a preview. */
            std::shared_ptr<const MovieFrame> frameOf (const std::string& layer, const std::string& path, double seconds) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = held.find (path);

                if (found == held.end())
                    return {};

                std::shared_ptr<const MovieFrame> now;

                if (const auto& entry = found->second; entry.open)
                    if (const auto at = entry.frames.upper_bound (entry.info.frameAt (seconds)); at != entry.frames.begin())
                        now = std::prev (at)->second;

                return shown.give (layer, path, std::move (now));
            }

        private:
            /*  At most this many previews decoding for the read-ahead alone
                (AAQ): each is an FFmpeg of its own. A layer's is never held
                back; a movie past these waits, still being read. */
            static constexpr int previewsAhead = 4;

            struct Held
            {
                bool open = false;
                bool failed = false;
                std::string problem {};
                movie::Info info;
                std::map<int, std::shared_ptr<const MovieFrame>> frames;

                /*  WHICH WAY ITS PLAYHEAD WAS LAST SEEN GOING (namespace draft
                    §41): the frames read ahead the way it goes, and those it
                    has left behind let go. */
                int lastFirst = -1;
                int heading = 1;
            };

            /*  A MOVIE THAT IS NOT HAP, PLAYED AS A PREVIEW (namespace draft
                37.5, WF; 37.6, F.6): FFmpeg decodes it to raw RGBA down a pipe,
                at most 1280 wide, at its own rate from where the playhead is;
                a jump back, or one more than two seconds ahead, starts it again
                from there. Slower to seek than HAP, which is what a preview is. */
            struct Preview
            {
                ffmpeg::Tools tools;
                std::string path;
                int width = 0, height = 0;
                int rateOver = 25, rateUnder = 1;
                std::unique_ptr<PipedChild> decoder;
                int next = -1;          ///< the frame the decoder sends next
                bool ended = false;
                std::uint32_t restartedAt = 0;  ///< when a step back last started it again (§41)

                double rate() const noexcept  { return static_cast<double> (rateOver) / std::max (1, rateUnder); }

                void startAt (int index)
                {
                    decoder = std::make_unique<PipedChild>();
                    const auto seconds = static_cast<double> (std::max (0, index)) / rate();

                    if (! decoder->start ({ tools.ffmpeg, "-nostdin", "-v", "error", "-ss", osc::formatDouble (seconds),
                                            "-i", path, "-map", "0:v:0", "-an", "-sn",
                                            "-vf", "scale=" + std::to_string (width) + ":" + std::to_string (height),
                                            "-fps_mode", "cfr", "-r", std::to_string (rateOver) + "/" + std::to_string (rateUnder),
                                            "-f", "rawvideo", "-pix_fmt", "rgba", "-" }))
                        decoder.reset();

                    next = std::max (0, index);
                    ended = decoder == nullptr;
                }
            };

            /*  OPENED AS A PREVIEW: its size scaled for a preview, its frames
                as the rate and the length make them. False when FFmpeg is not
                here or cannot read it. */
            static bool openPreview (const std::string& path, Preview& preview, movie::Info& info)
            {
                /*  FOR A TEST ALONE: a probe made to take this many milliseconds,
                    which is how a file on a share that has stopped answering is
                    stood in for (VideoHostTests, A29). Nought, and nothing read
                    after the first time, anywhere else. */
                static const auto stallMs = juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_TEST_SLOW_PROBE", {}).getIntValue();

                if (stallMs > 0)
                    std::this_thread::sleep_for (std::chrono::milliseconds (stallMs));

                preview.tools = ffmpeg::find();

                if (! preview.tools.found())
                    return false;

                const auto probed = ffmpeg::probe (preview.tools, path);

                if (! probed.ok || ! (probed.duration > 0.0) || probed.width <= 0 || probed.height <= 0)
                    return false;

                const auto scale = std::min (1.0, 1280.0 / probed.width);
                preview.path = path;
                preview.width = std::max (2, static_cast<int> (std::lround (probed.width * scale / 2.0)) * 2);
                preview.height = std::max (2, static_cast<int> (std::lround (probed.height * scale / 2.0)) * 2);
                preview.rateOver = probed.rateOver > 0 ? probed.rateOver : 25;
                preview.rateUnder = probed.rateOver > 0 ? std::max (1, probed.rateUnder) : 1;

                info = {};
                info.codec = "preview";
                info.width = preview.width;
                info.height = preview.height;
                info.duration = probed.duration;

                const auto count = std::max (1, static_cast<int> (std::floor (probed.duration * preview.rate())));

                for (int n = 0; n < count; ++n)
                    info.frames.push_back ({ 0, 0, static_cast<double> (n) / preview.rate() });

                return true;
            }

            /*  THE PREVIEW'S FRAMES from the playhead's and three after, read
                from the decoder; started again where the playhead jumped. */
            bool feedPreview (juce::Thread& self, const std::string& path, Preview& preview, int current, int count)
            {
                const auto rateNow = preview.rate();

                /*  A STEP BACK starts it again - but not more than twice a
                    second (namespace draft §41): a preview decodes forwards only,
                    so one played backwards steps back a frame at a time, and a
                    decoder started again every frame would be a new FFmpeg
                    every frame. It shows the frame it has, held, in between. */
                const auto nowMs = juce::Time::getMillisecondCounter();
                const auto back = preview.decoder != nullptr && current < preview.next - 1;

                if (preview.decoder == nullptr || (back && nowMs - preview.restartedAt > 500)
                      || current > preview.next + static_cast<int> (rateNow * 2.0))
                {
                    if (back)
                        preview.restartedAt = nowMs;

                    preview.startAt (current);
                }

                auto worked = false;
                const auto bytes = static_cast<std::size_t> (preview.width) * static_cast<std::size_t> (preview.height) * 4;

                while (! preview.ended && preview.decoder != nullptr && preview.next <= current + 3
                       && preview.next < count && ! self.threadShouldExit())
                {
                    auto frame = std::make_shared<MovieFrame>();
                    frame->index = preview.next;
                    frame->width = preview.width;
                    frame->height = preview.height;
                    frame->rgba.resize (bytes);

                    if (! preview.decoder->readExactly (frame->rgba.data(), bytes))
                    {
                        preview.ended = true;
                        break;
                    }

                    ++preview.next;
                    worked = true;

                    const std::lock_guard<std::mutex> hold (lock);
                    auto& entry = held[path];
                    entry.frames[frame->index] = frame;

                    /*  NEVER THE NEWEST FRAME AT OR BEFORE THE PLAYHEAD (2026-10-18;
                        namespace draft §83): a playhead told late jumped past
                        everything read, every frame went, and `frame` - a frame late
                        rather than a black one - had none to give: the projector
                        went black until the decoder caught up. */
                    auto keep = entry.frames.upper_bound (current);
                    keep = keep != entry.frames.begin() ? std::prev (keep) : entry.frames.end();

                    for (auto at = entry.frames.begin(); at != entry.frames.end();)
                        at = at != keep && (at->first < current - 1 || at->first > current + 8) ? entry.frames.erase (at)
                                                                                                 : std::next (at);
                }

                return worked;
            }

            /*  Wanted by a layer, or named to read ahead. Under the lock. */
            bool wantedNow (const std::string& path) const
            {
                return wanted.count (path) > 0
                    || std::any_of (prepared.begin(), prepared.end(), [&path] (const Ahead& item) { return item.path == path; });
            }

            void letGoOfUnwanted()
            {
                for (auto at = held.begin(); at != held.end();)
                    at = wantedNow (at->first) ? std::next (at) : held.erase (at);
            }

            /*  A HEAD: a frame some frames are read from, and the way they go. */
            struct Head
            {
                int first = 0;
                int heading = 1;
            };

            /*  A FILE OPEN, with its open's verdict kept beside it (§91, AVJ):
                what is held of the file is made again from these whenever it
                is named and open without one. */
            struct Opened
            {
                std::unique_ptr<movie::MovieFile> file;
                bool hap = false;
                bool there = false;
            };

            /*  THREE THREADS, EACH WITH ONE KIND OF WAIT (audit 2026-12-24, A29;
                namespace draft §186, BWN). One thread opened every file, probed
                every preview, read every preview's frames from its FFmpeg and
                read every HAP frame, a path at a time: a file slow to open, or
                a probe that took four seconds, held the frames of every movie
                playing for as long - a HAP picture stood still 4.2 s. Now:

                  - `serveOpens` opens the files and says what each is. Only a
                    file not open yet waits for it, and that shows nothing
                    either way.
                  - `servePreviews` has everything that is not HAP: the probe,
                    the decoder and its pipe - each a wait on another program.
                  - `run`, this thread, reads the HAP frames of files already
                    open, and waits on nothing but the disk they are on.

                A file open goes from the first to the other two through
                `openFiles`, under the lock. Each of the three trims what it holds
                by the lists as it last read them, as the one thread did, and
                knows a file opened again by its being another object. */
            struct Worker final : juce::Thread
            {
                Worker (const juce::String& name, std::function<void (juce::Thread&)> bodyToRun)
                    : juce::Thread (name), body (std::move (bodyToRun)) {}

                ~Worker() override   { stopThread (4000); }
                void run() override  { body (*this); }

                std::function<void (juce::Thread&)> body;
            };

            void wake()
            {
                notify();
                opener.notify();
                previewer.notify();
            }

            /*  The two lists as one thread reads them for a pass. */
            struct Lists
            {
                std::map<std::string, int> onLayers;
                std::vector<Ahead> named;

                const Ahead* aheadOf (const std::string& path) const
                {
                    for (const auto& item : named)
                        if (item.path == path)
                            return &item;

                    return nullptr;
                }

                bool wants (const std::string& path) const
                {
                    return onLayers.count (path) > 0 || aheadOf (path) != nullptr;
                }

                /*  THE LAYERS' FIRST, then the read-ahead's in the engine's
                    order - the focused list's first. */
                std::vector<std::string> paths() const
                {
                    std::vector<std::string> out;

                    for (const auto& entry : onLayers)
                        out.push_back (entry.first);

                    for (const auto& item : named)
                        if (onLayers.count (item.path) == 0 && std::find (out.begin(), out.end(), item.path) == out.end())
                            out.push_back (item.path);

                    return out;
                }
            };

            Lists listsNow() const
            {
                const std::lock_guard<std::mutex> hold (lock);
                return { wanted, prepared };
            }

            std::shared_ptr<Opened> openedNow (const std::string& path) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                const auto found = openFiles.find (path);
                return found != openFiles.end() ? found->second : nullptr;
            }

            /*  THE OPENING THREAD: each file named and not yet open, opened,
                and what it is - HAP, some other movie, not there - said once
                under the lock. A file nobody names any more is let go of. */
            void serveOpens (juce::Thread& self)
            {
                std::map<std::string, std::shared_ptr<Opened>> files;

                while (! self.threadShouldExit())
                {
                    const auto lists = listsNow();

                    for (auto at = files.begin(); at != files.end();)
                        at = lists.wants (at->first) ? std::next (at) : files.erase (at);

                    {
                        const std::lock_guard<std::mutex> hold (lock);

                        for (auto at = openFiles.begin(); at != openFiles.end();)
                            at = files.count (at->first) > 0 ? std::next (at) : openFiles.erase (at);
                    }

                    auto worked = false;

                    for (const auto& path : lists.paths())
                    {
                        if (self.threadShouldExit())
                            break;

                        if (files.count (path) > 0)
                            continue;

                        auto made = std::make_shared<Opened>();
                        made->file = std::make_unique<movie::MovieFile>();
                        std::string why;
                        made->hap = made->file->open (path, why) && made->file->info().isHap();
                        made->there = made->hap || juce::File (juce::String::fromUTF8 (path.c_str())).existsAsFile();
                        files[path] = made;

                        {
                            const std::lock_guard<std::mutex> hold (lock);
                            openFiles[path] = std::move (made);
                        }

                        worked = true;
                        wake();
                    }

                    if (! worked)
                        self.wait (5);
                }
            }

            /*  THE PREVIEWS' THREAD: every file open that is not HAP - one not
                there says so, one that is gets a decoder and its frames. */
            void servePreviews (juce::Thread& self)
            {
                std::map<std::string, std::shared_ptr<Opened>> files;
                std::map<std::string, Preview> previews;
                std::set<std::string> awaitingPreview;      // not HAP, and no decoder for it yet

                while (! self.threadShouldExit())
                {
                    const auto lists = listsNow();

                    for (auto at = files.begin(); at != files.end();)
                        at = lists.wants (at->first) ? std::next (at) : files.erase (at);

                    for (auto at = previews.begin(); at != previews.end();)
                        at = lists.wants (at->first) ? std::next (at) : previews.erase (at);

                    for (auto at = awaitingPreview.begin(); at != awaitingPreview.end();)
                        at = lists.wants (*at) ? std::next (at) : awaitingPreview.erase (at);

                    bool worked = false;

                    for (const auto& path : lists.paths())
                    {
                        if (self.threadShouldExit())
                            break;

                        const auto layer = lists.onLayers.find (path);
                        const auto* ahead = lists.aheadOf (path);
                        const auto record = openedNow (path);

                        //  Not open yet, or HAP and the reading thread's.
                        if (record == nullptr || record->hap)
                        {
                            files.erase (path);
                            previews.erase (path);
                            awaitingPreview.erase (path);
                            continue;
                        }

                        auto& mine = files[path];
                        const auto opening = mine != record;
                        mine = record;

                        //  NOT HAP: a preview, where FFmpeg is here - opened below.
                        if (opening)
                        {
                            previews.erase (path);

                            if (record->there)
                                awaitingPreview.insert (path);
                            else
                                awaitingPreview.erase (path);
                        }

                        /*  WHAT IS HELD OF IT, made as the file is opened - AND
                            MADE AGAIN if it was let go of while the file stayed
                            open (§91, AVJ), as the reading thread does for HAP. */
                        {
                            const std::lock_guard<std::mutex> hold (lock);

                            if (opening || held.count (path) == 0)
                            {
                                auto& entry = held[path];
                                entry.open = false;
                                entry.failed = ! record->there;
                                entry.problem = record->there ? std::string {} : std::string ("not found");

                                if (record->there && ! opening)
                                {
                                    //  A preview's record lost: its decoder is opened again below, and the record with it.
                                    previews.erase (path);
                                    awaitingPreview.insert (path);
                                }
                            }
                        }

                        /*  A PREVIEW'S DECODER, for a layer at once, and for the
                            read-ahead while fewer than `previewsAhead` decode for
                            it alone (AAQ). */
                        if (awaitingPreview.count (path) > 0)
                        {
                            const auto aheadDecoders = std::count_if (previews.begin(), previews.end(),
                                                                      [&lists] (const auto& entry)
                                                                      { return lists.onLayers.count (entry.first) == 0; });

                            if (layer == lists.onLayers.end() && aheadDecoders >= previewsAhead)
                                continue;

                            awaitingPreview.erase (path);

                            Preview preview;
                            movie::Info info;
                            const auto opened = openPreview (path, preview, info);
                            const auto ffmpegHere = preview.tools.found();

                            if (opened)
                                previews[path] = std::move (preview);

                            const std::lock_guard<std::mutex> hold (lock);
                            auto& entry = held[path];
                            entry.open = opened;
                            entry.failed = ! opened;
                            entry.problem = opened ? std::string {}
                                          : ffmpegHere ? std::string ("FFmpeg cannot read it")
                                                       : std::string ("not HAP, and FFmpeg is not here");

                            if (opened)
                                entry.info = info;
                        }

                        /*  A PREVIEW decodes one way from one place: the layer's
                            playhead when one plays it, else where GO will start it. */
                        if (const auto preview = previews.find (path); preview != previews.end())
                        {
                            int count = 0;
                            int current = 0;

                            {
                                const std::lock_guard<std::mutex> hold (lock);
                                const auto& info = held[path].info;
                                count = static_cast<int> (info.frames.size());
                                current = layer != lists.onLayers.end() ? layer->second
                                        : ahead != nullptr ? std::max (0, info.frameAt (ahead->seconds))
                                                           : 0;
                            }

                            worked = feedPreview (self, path, preview->second, std::clamp (current, 0, std::max (0, count - 1)), count)
                                  || worked;
                            continue;
                        }
                    }

                    if (! worked)
                        self.wait (5);
                }
            }

            /*  THE READING THREAD: the HAP frames of the files that are open. */
            void run() override
            {
                std::map<std::string, std::shared_ptr<Opened>> files;
                std::vector<std::uint8_t> bytes;

                while (! threadShouldExit())
                {
                    const auto lists = listsNow();

                    for (auto at = files.begin(); at != files.end();)
                        at = lists.wants (at->first) ? std::next (at) : files.erase (at);

                    bool worked = false;

                    for (const auto& path : lists.paths())
                    {
                        const auto layer = lists.onLayers.find (path);
                        const auto* ahead = lists.aheadOf (path);
                        const auto record = openedNow (path);

                        //  Not open yet, or not HAP and the previews' thread's.
                        if (record == nullptr || ! record->hap)
                        {
                            files.erase (path);
                            continue;
                        }

                        auto& mine = files[path];
                        const auto opening = mine != record;
                        mine = record;
                        auto& file = *record->file;

                        /*  WHAT IS HELD OF IT, made as the file is opened - AND
                            MADE AGAIN if it was let go of while the file stayed
                            open (§91, AVJ): named by nobody in one pass and by a
                            layer in the next, before this thread looked. Before
                            this, such a file was open and never read again - the
                            author's black movie after a stop. The picture store
                            has always read a still again that way. */
                        {
                            const std::lock_guard<std::mutex> hold (lock);

                            if (opening || held.count (path) == 0)
                            {
                                auto& entry = held[path];
                                entry.open = true;
                                entry.failed = false;
                                entry.problem.clear();
                                entry.info = file.info();
                            }
                        }

                        if (file.info().frames.empty())
                            continue;

                        /*  ITS HEADS: the frame a layer's playhead is on, and the
                            frame GO will start it at - each read with the three
                            after it, the way it goes, wrapping round the end as a
                            loop does. */
                        const auto count = static_cast<int> (file.info().frames.size());
                        std::vector<Head> heads;

                        {
                            const std::lock_guard<std::mutex> hold (lock);

                            if (const auto found = held.find (path); found != held.end())
                            {
                                auto& entry = found->second;

                                /*  NO LAYER PLAYS IT: the way it went is forgotten
                                    (§91, AVL), so the next layer of it is first
                                    seen and takes the read-ahead's way, rather than
                                    turning back for its first look from where the
                                    run before it stopped. */
                                if (layer == lists.onLayers.end())
                                {
                                    entry.lastFirst = -1;
                                }
                                else
                                {
                                    const auto first = std::clamp (layer->second, 0, count - 1);

                                    //  A step of more than half the file is a wrap, not a turn.
                                    if (entry.lastFirst >= 0 && first != entry.lastFirst)
                                    {
                                        const auto step = first - entry.lastFirst;
                                        entry.heading = (std::abs (step) * 2 > count) == (step < 0) ? 1 : -1;
                                    }

                                    /*  FIRST SEEN ON A LAYER: the way it was read ahead
                                        is the way it plays (§48). */
                                    else if (entry.lastFirst < 0 && ahead != nullptr)
                                    {
                                        entry.heading = ahead->direction < 0 ? -1 : 1;
                                    }

                                    entry.lastFirst = first;
                                    heads.push_back ({ first, entry.heading });
                                }
                            }
                        }

                        if (ahead != nullptr)
                            heads.push_back ({ std::clamp (file.info().frameAt (ahead->seconds), 0, count - 1),
                                               ahead->direction < 0 ? -1 : 1 });

                        for (const auto& head : heads)
                            for (int step = 0; step < 4 && ! threadShouldExit(); ++step)
                            {
                                const auto index = ((head.first + head.heading * step) % count + count) % count;

                                {
                                    const std::lock_guard<std::mutex> hold (lock);
                                    const auto found = held.find (path);

                                    if (found == held.end() || found->second.frames.count (index) > 0)
                                        continue;
                                }

                                auto frame = std::make_shared<MovieFrame>();
                                frame->index = index;
                                frame->width = file.info().width;
                                frame->height = file.info().height;

                                if (! file.readFrame (index, bytes)
                                      || ! hap::unpack (bytes.data(), bytes.size(), frame->texture, frame->blocks))
                                    frame->texture = hap::Texture::none;

                                const std::lock_guard<std::mutex> hold (lock);

                                if (const auto found = held.find (path); found != held.end())
                                {
                                    found->second.frames[index] = std::move (frame);
                                    worked = true;
                                }
                            }

                        /*  AND ANYTHING NO HEAD IS NEAR, let go: more than eight
                            frames on from every head, the way each goes. */
                        const std::lock_guard<std::mutex> hold (lock);

                        if (const auto found = held.find (path); found != held.end())
                            for (auto at = found->second.frames.begin(); at != found->second.frames.end();)
                            {
                                const auto kept = std::any_of (heads.begin(), heads.end(), [&at, count] (const Head& head)
                                                               {
                                                                   return ((at->first - head.first) * head.heading % count + count) % count <= 8;
                                                               });

                                at = kept ? std::next (at) : found->second.frames.erase (at);
                            }
                    }

                    if (! worked)
                        wait (5);
                }
            }

            mutable std::mutex lock;
            std::map<std::string, int> wanted;
            std::vector<Ahead> prepared;
            std::map<std::string, Held> held;
            std::map<std::string, std::shared_ptr<Opened>> openFiles;  // under `lock`: the opening thread's word
            mutable render::LastFrames shown;                          // under `lock`

            //  Last, so they are made after what they read and gone before it.
            Worker opener { "video movies opening", [this] (juce::Thread& self) { serveOpens (self); } };
            Worker previewer { "video movie previews", [this] (juce::Thread& self) { servePreviews (self); } };
        };

        /*  THE CPU'S VIEW OF THE STORES (Compositor.h): a picture's size and
            its colour at one point, nearest pixel, straight colour - and a
            movie's, from the frame its playhead is on. */
        struct StoreSampler final : PictureSampler
        {
            StoreSampler (const PictureStore& storeToRead, const MovieStore& moviesToRead, const TextStore& textsToRead,
                          std::string textKeyToUse = {})
                : store (storeToRead), movies (moviesToRead), texts (textsToRead), textKey (std::move (textKeyToUse)) {}

            /*  A TEXT LAYER'S WORDS (61): where the frame point (u, v) - from its
                bottom-left - falls on the drawing, nearest pixel, straight colour;
                nothing outside it. The tile's are drawn under a key of their own. */
            bool textAt (const region::LayerReading& layer, double u, double v,
                         double& red, double& green, double& blue, double& alpha) const override
            {
                const auto shown = texts.get (textKey.empty() ? layer.id : textKey);

                if (! shown.image.isValid() || ! (shown.x1 > shown.x0) || ! (shown.y1 > shown.y0))
                    return false;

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

            bool movieSizeOf (const std::string& path, int& width, int& height) const override
            {
                return movies.sizeOf (path, width, height);
            }

            bool movieOfLayer (const region::LayerReading& layer, double seconds, double u, double v,
                               double& red, double& green, double& blue, double& alpha) const override
            {
                const auto frame = movies.frameOf (layer.id, layer.file, seconds);

                if (frame == nullptr)
                    return false;

                /*  A PREVIEW'S FRAME: straight RGBA, rows from the top. */
                if (! frame->rgba.empty())
                {
                    const auto px = std::clamp (static_cast<int> (u * frame->width), 0, frame->width - 1);
                    const auto py = std::clamp (static_cast<int> ((1.0 - v) * frame->height), 0, frame->height - 1);
                    const auto* at = frame->rgba.data() + (static_cast<std::size_t> (py) * static_cast<std::size_t> (frame->width)
                                                           + static_cast<std::size_t> (px)) * 4;
                    red = at[0];
                    green = at[1];
                    blue = at[2];
                    alpha = at[3] / 255.0;
                    return true;
                }

                const auto padded = (frame->width + 3) / 4 * 4;
                const auto x = std::clamp (static_cast<int> (u * frame->width), 0, frame->width - 1);
                const auto y = std::clamp (static_cast<int> ((1.0 - v) * frame->height), 0, frame->height - 1);

                return hap::pixelAt (frame->texture, frame->blocks, padded, (frame->height + 3) / 4 * 4,
                                     x, y, red, green, blue, alpha);
            }

            bool sizeOf (const std::string& path, int& width, int& height) const override
            {
                std::uint64_t version = 0;
                const auto image = store.get (path, version);

                if (! image.isValid())
                    return false;

                width = image.getWidth();
                height = image.getHeight();
                return true;
            }

            bool colourAt (const std::string& path, double u, double v,
                           double& red, double& green, double& blue, double& alpha) const override
            {
                std::uint64_t version = 0;
                const auto image = store.get (path, version);

                if (! image.isValid())
                    return false;

                /*  (0, 0) is the picture's bottom-left; an image's rows run
                    down from its top. */
                const auto x = std::clamp (static_cast<int> (u * image.getWidth()), 0, image.getWidth() - 1);
                const auto y = std::clamp (static_cast<int> ((1.0 - v) * image.getHeight()), 0, image.getHeight() - 1);
                const auto colour = image.getPixelAt (x, y);

                red = colour.getRed();
                green = colour.getGreen();
                blue = colour.getBlue();
                alpha = colour.getFloatAlpha();
                return true;
            }

            const PictureStore& store;
            const MovieStore& movies;
            const TextStore& texts;
            std::string textKey;
        };

        /*  The canvases the configuration holds, by identifier, with their
            sizes. */
        const region::CanvasReading* canvasIn (const region::ConfigReading& config, const std::string& id)
        {
            for (const auto& canvas : config.canvases)
                if (canvas.id == id)
                    return &canvas;

            return nullptr;
        }

        /*  THE GRADE IN GLSL (Grade.h, line for line): gamma, contrast about
            mid-grey, the hue turned about the grey axis, the saturation, then
            the baked tables - one texel a step, red, green and blue. */
        constexpr const char* gradeGlsl =
            "uniform float gradeGamma;\n"
            "uniform float gradeContrast;\n"
            "uniform float gradeSaturation;\n"
            "uniform vec2 gradeHue;\n"
            "uniform float gradeCurves;\n"
            "uniform sampler2D gradeTables;\n"
            "vec3 grade (vec3 c) {\n"
            "  c = pow (clamp (c, 0.0, 1.0), vec3 (1.0 / gradeGamma));\n"
            "  c = (c - 0.5) * gradeContrast + 0.5;\n"
            "  float luma = dot (c, vec3 (0.2126, 0.7152, 0.0722));\n"
            "  vec3 colour = c - luma;\n"
            "  vec3 axis = vec3 (0.57735026918963);\n"
            "  colour = colour * gradeHue.x + cross (axis, colour) * gradeHue.y + axis * dot (axis, colour) * (1.0 - gradeHue.x);\n"
            "  c = clamp (luma + colour * gradeSaturation, 0.0, 1.0);\n"
            "  if (gradeCurves > 0.5) {\n"
            "    vec3 at = (c * 255.0 + 0.5) / 256.0;\n"
            "    c = vec3 (texture2D (gradeTables, vec2 (at.r, 0.5)).r,\n"
            "              texture2D (gradeTables, vec2 (at.g, 0.5)).g,\n"
            "              texture2D (gradeTables, vec2 (at.b, 0.5)).b);\n"
            "  }\n"
            "  return c;\n"
            "}\n";

        //==============================================================================
        /*  ONE OUTPUT: a borderless window covering its display, drawn by
            OpenGL every vsync. The canvas fills the window; each layer is a
            quad placed by the shared geometry (Geometry.h) and blended over
            what is under it, premultiplied, which is the compositor's
            `under * (1 - a) + colour * a` (VD). */
        class OutputWindow final : public juce::Component, private juce::OpenGLRenderer
        {
        public:
            OutputWindow (region::Region& regionToRead, const PictureStore& picturesToDraw, const MovieStore& moviesToDraw,
                          std::string outputIdToShow, int stateSlot, const DisplayInfo& display, const Overhang& overhangToUse)
                : r (regionToRead), pictures (picturesToDraw), movies (moviesToDraw), outputId (std::move (outputIdToShow)), slot (stateSlot),
                  periodNanos (1.0e9 / std::max (24.0, static_cast<double> (display.refreshHz))), overhang (overhangToUse)
            {
                setOpaque (true);
                setWantsKeyboardFocus (false);
                setMouseCursor (juce::MouseCursor::NoCursor);
                setBounds (display.x, display.y, display.width, display.height);
                covering = display;

                context.setRenderer (this);
                context.setPreferredVersion ({ 3, 2 });   // 3.2 Core profile
                context.setComponentPaintingEnabled (false);
                context.setContinuousRepainting (true);
                context.setSwapInterval (1);
                context.attachTo (*this);

                /*  NEVER THE FOCUS, never a button on the task bar: the show is
                    run from Go.dot's own window, and a projector's window that
                    took a key press would take the GO it was meant for. */
                addToDesktop (juce::ComponentPeer::windowIsTemporary
                                | juce::ComponentPeer::windowIgnoresKeyPresses);
                setAlwaysOnTop (true);
                setVisible (true);

                //  On every Space of its display, never one of its own (§150).
                app::keepOnEverySpace (getWindowHandle());

                /*  And on the display's own pixels, whatever its scale, reaching
                    a pixel past one edge so the driver never takes it for a
                    full-screen program (Displays.h, §39). */
                coverDisplay (getWindowHandle(), covering, overhang);
            }

            /*  ASKED EACH SECOND (§39): a window the system resized - a change
                of scale handled late, a display woken from sleep - is put back
                over its display's pixels. */
            void keepCovering()
            {
                coverDisplay (getWindowHandle(), covering, overhang);
                app::keepOnEverySpace (getWindowHandle());
            }

            ~OutputWindow() override
            {
                context.detach();
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (juce::Colours::black);
            }

        private:
            void newOpenGLContextCreated() override
            {
                using namespace juce::gl;

                /*  TWO PROGRAMS: a colour, for a fill; a picture, for a picture -
                    each premultiplied by the layer's opacity. */
                const auto vertex = juce::OpenGLHelpers::translateVertexShaderToV3 (
                    "attribute vec2 position;\n"
                    "attribute vec2 texel;\n"
                    "varying vec2 at;\n"
                    "void main() { at = texel; gl_Position = vec4 (position, 0.0, 1.0); }\n");

                fillProgram = std::make_unique<juce::OpenGLShaderProgram> (context);
                pictureProgram = std::make_unique<juce::OpenGLShaderProgram> (context);

                const auto fillOk = fillProgram->addVertexShader (vertex)
                                 && fillProgram->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (
                                        "uniform vec4 colour;\n"
                                        "varying vec2 at;\n"
                                        "void main() { gl_FragColor = vec4 (colour.rgb * colour.a, colour.a); }\n"))
                                 && fillProgram->link();

                const auto pictureOk = pictureProgram->addVertexShader (vertex)
                                    && pictureProgram->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (
                                           juce::String (gradeGlsl) +
                                           "uniform sampler2D picture;\n"
                                           "uniform float opacity;\n"
                                           "varying vec2 at;\n"
                                           "void main() {\n"
                                           "  vec4 p = texture2D (picture, at);\n"
                                           "  vec3 rgb = p.a > 0.0 ? grade (p.rgb / p.a) : vec3 (0.0);\n"
                                           "  gl_FragColor = vec4 (rgb * p.a, p.a) * opacity;\n"
                                           "}\n"))
                                    && pictureProgram->link();

                /*  A MOVIE'S TWO: DXT's colour premultiplied by its own alpha -
                    HAP's is straight - and Hap Q's scaled YCoCg turned back to
                    RGB as the HAP shader does (Hap.h). */
                movieProgram = std::make_unique<juce::OpenGLShaderProgram> (context);
                movieQProgram = std::make_unique<juce::OpenGLShaderProgram> (context);

                const auto movieOk = movieProgram->addVertexShader (vertex)
                                  && movieProgram->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (
                                         juce::String (gradeGlsl) +
                                         "uniform sampler2D picture;\n"
                                         "uniform float opacity;\n"
                                         "varying vec2 at;\n"
                                         "void main() { vec4 c = texture2D (picture, at); gl_FragColor = vec4 (grade (c.rgb) * c.a, c.a) * opacity; }\n"))
                                  && movieProgram->link();

                const auto movieQOk = movieQProgram->addVertexShader (vertex)
                                   && movieQProgram->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (
                                          juce::String (gradeGlsl) +
                                          "uniform sampler2D picture;\n"
                                          "uniform float opacity;\n"
                                          "varying vec2 at;\n"
                                          "void main() {\n"
                                          "  vec4 q = texture2D (picture, at);\n"
                                          "  float scale = (q.b * (255.0 / 8.0)) + 1.0;\n"
                                          "  float co = (q.r - 0.50196078431373) / scale;\n"
                                          "  float cg = (q.g - 0.50196078431373) / scale;\n"
                                          "  vec3 rgb = vec3 (q.a + co - cg, q.a + cg, q.a - co - cg);\n"
                                          "  gl_FragColor = vec4 (grade (clamp (rgb, 0.0, 1.0)), 1.0) * opacity;\n"
                                          "}\n"))
                                   && movieQProgram->link();

                /*  EACH PROGRAM FAILS ALONE: a driver that will not compile the
                    picture's shader still draws the fills, and says nothing
                    worse than a picture not shown. Without the fill's there is
                    nothing to draw with at all. */
                if (! fillOk)
                {
                    fillProgram.reset();
                    pictureProgram.reset();
                    movieProgram.reset();
                    movieQProgram.reset();
                    return;
                }

                if (! pictureOk)  pictureProgram.reset();
                if (! movieOk)    movieProgram.reset();
                if (! movieQOk)   movieQProgram.reset();

                /*  A MASK'S (Mask.h, line for line): its shape filled even-odd
                    and feathered, over the canvas-sized quad the geometry put. */
                maskProgram = std::make_unique<juce::OpenGLShaderProgram> (context);

                const auto maskOk = maskProgram->addVertexShader (vertex)
                                 && maskProgram->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (
                                        "uniform vec4 colour;\n"
                                        "uniform vec2 canvas;\n"
                                        "uniform float feather;\n"
                                        "uniform float invert;\n"
                                        "uniform int count;\n"
                                        "uniform vec2 corners[64];\n"
                                        "varying vec2 at;\n"
                                        "void main() {\n"
                                        "  vec2 p = vec2 (at.x * canvas.x, (1.0 - at.y) * canvas.y);\n"
                                        "  bool inside = false;\n"
                                        "  float nearest = 1.0e30;\n"
                                        "  int previous = count - 1;\n"
                                        "  for (int n = 0; n < 64; ++n) {\n"
                                        "    if (n >= count) break;\n"
                                        "    vec2 a = corners[previous] * canvas;\n"
                                        "    vec2 b = corners[n] * canvas;\n"
                                        "    if (((b.y > p.y) != (a.y > p.y)) && (p.x < (a.x - b.x) * (p.y - b.y) / (a.y - b.y) + b.x)) inside = ! inside;\n"
                                        "    vec2 e = a - b;\n"
                                        "    float span = dot (e, e);\n"
                                        "    float t = span > 0.0 ? clamp (dot (p - b, e) / span, 0.0, 1.0) : 0.0;\n"
                                        "    nearest = min (nearest, length (p - (b + t * e)));\n"
                                        "    previous = n;\n"
                                        "  }\n"
                                        "  float cover = count < 3 ? 0.0 : (feather > 0.0 ? clamp (0.5 + (inside ? nearest : -nearest) / feather, 0.0, 1.0)\n"
                                        "                                                  : (inside ? 1.0 : 0.0));\n"
                                        "  if (invert > 0.5) cover = 1.0 - cover;\n"
                                        "  float a = colour.a * cover;\n"
                                        "  gl_FragColor = vec4 (colour.rgb * a, a);\n"
                                        "}\n"))
                                 && maskProgram->link();

                if (! maskOk)
                    maskProgram.reset();

                /*  THE WARP'S (Mapping.h): the offscreen canvas onto the display
                    through the mesh, the output's CDL on the way, and a dither
                    from half-float down to the display's eight bits, so a slow
                    fade to black does not band. */
                warpProgram = std::make_unique<juce::OpenGLShaderProgram> (context);

                const auto warpOk = warpProgram->addVertexShader (vertex)
                                 && warpProgram->addFragmentShader (juce::OpenGLHelpers::translateFragmentShaderToV3 (
                                        "uniform sampler2D canvas;\n"
                                        "uniform vec3 slope;\n"
                                        "uniform vec3 offset;\n"
                                        "uniform vec3 power;\n"
                                        "uniform float saturation;\n"
                                        "varying vec2 at;\n"
                                        "float noise (vec2 p) { return fract (sin (dot (p, vec2 (12.9898, 78.233))) * 43758.5453); }\n"
                                        "uniform float opacity;\n"
                                        "uniform float calibrate;\n"
                                        "void main() {\n"
                                        "  vec3 c = texture2D (canvas, at).rgb;\n"
                                        "  if (calibrate < 0.5) { gl_FragColor = vec4 (c * opacity, opacity); return; }\n"
                                        "  c = pow (clamp (c * slope + offset, 0.0, 1.0), power);\n"
                                        "  float luma = dot (c, vec3 (0.2126, 0.7152, 0.0722));\n"
                                        "  c = clamp (luma + saturation * (c - luma), 0.0, 1.0);\n"
                                        "  c += (noise (gl_FragCoord.xy) - 0.5) / 255.0;\n"
                                        "  gl_FragColor = vec4 (c, 1.0);\n"
                                        "}\n"))
                                 && warpProgram->link();

                if (! warpOk)
                    warpProgram.reset();
                else
                    for (const auto* name : { "canvas", "slope", "offset", "power", "saturation", "opacity", "calibrate" })
                        warpUniforms[name] = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*warpProgram, name);

                if (maskProgram != nullptr)
                    for (const auto* name : { "colour", "canvas", "feather", "invert", "count", "corners" })
                        maskUniforms[name] = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*maskProgram, name);

                if (pictureProgram != nullptr)
                    pictureGrade.make (*pictureProgram);

                if (movieProgram != nullptr)
                {
                    movieGrade.make (*movieProgram);
                    movieUniform = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*movieProgram, "picture");
                    movieOpacity = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*movieProgram, "opacity");
                }

                if (movieQProgram != nullptr)
                {
                    movieQGrade.make (*movieQProgram);
                    movieQUniform = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*movieQProgram, "picture");
                    movieQOpacity = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*movieQProgram, "opacity");
                }

                colour = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*fillProgram, "colour");

                if (pictureProgram != nullptr)
                {
                    pictureUniform = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*pictureProgram, "picture");
                    opacityUniform = std::make_unique<juce::OpenGLShaderProgram::Uniform> (*pictureProgram, "opacity");
                }

                glGenVertexArrays (1, &vertexArray);
                glGenBuffers (1, &vertexBuffer);
                glBindVertexArray (vertexArray);
                glBindBuffer (GL_ARRAY_BUFFER, vertexBuffer);
                glBufferData (GL_ARRAY_BUFFER, sizeof (GLfloat) * 16, nullptr, GL_DYNAMIC_DRAW);

                /*  THE SAME TWO ATTRIBUTES IN BOTH PROGRAMS, bound by the
                    location each program gave them. */
                for (auto* program : { fillProgram.get(), pictureProgram.get(), movieProgram.get(), movieQProgram.get(),
                                       maskProgram.get() })
                {
                    if (program == nullptr)
                        continue;

                    const auto position = juce::OpenGLShaderProgram::Attribute (*program, "position").attributeID;
                    const auto texel = juce::OpenGLShaderProgram::Attribute (*program, "texel").attributeID;

                    glEnableVertexAttribArray (position);
                    glVertexAttribPointer (position, 2, GL_FLOAT, GL_FALSE, sizeof (GLfloat) * 4, nullptr);
                    glEnableVertexAttribArray (texel);
                    glVertexAttribPointer (texel, 2, GL_FLOAT, GL_FALSE, sizeof (GLfloat) * 4,
                                           reinterpret_cast<const void*> (sizeof (GLfloat) * 2));
                }

                glBindVertexArray (0);
            }

            /*  A LAYER'S QUAD: its four corners on the canvas, as the window's
                coordinates, with the texture's corners - `uMax` and `vMin`
                when the texture is larger than the picture it holds. */
            void drawQuad (const Placement& place, double uMax, double vMin)
            {
                drawQuad (place, uMax, vMin, 1.0);
            }

            /*  `tBottom` and `tTop`: where the picture's bottom and top rows are
                in the texture - a picture's flipped on loading, a movie's
                blocks laid top row first (§37). */
            void drawQuad (const Placement& place, double uMax, double tBottom, double tTop)
            {
                using namespace juce::gl;

                GLfloat vertices[16];
                const double corners[4][2] { { -1.0, -1.0 }, { 1.0, -1.0 }, { -1.0, 1.0 }, { 1.0, 1.0 } };

                for (int n = 0; n < 4; ++n)
                {
                    double x = 0.0, y = 0.0;
                    place.toCanvas (corners[n][0], corners[n][1], x, y);

                    const auto u = (place.flipH ? -corners[n][0] : corners[n][0]) * 0.5 + 0.5;
                    const auto v = (place.flipV ? -corners[n][1] : corners[n][1]) * 0.5 + 0.5;

                    vertices[n * 4 + 0] = static_cast<GLfloat> (x / (0.5 * place.canvasWidth));
                    vertices[n * 4 + 1] = static_cast<GLfloat> (y / (0.5 * place.canvasHeight));
                    vertices[n * 4 + 2] = static_cast<GLfloat> (u * uMax);
                    vertices[n * 4 + 3] = static_cast<GLfloat> (tBottom + v * (tTop - tBottom));
                }

                glBindBuffer (GL_ARRAY_BUFFER, vertexBuffer);
                glBufferSubData (GL_ARRAY_BUFFER, 0, sizeof (vertices), vertices);
                glDrawArrays (GL_TRIANGLE_STRIP, 0, 4);
            }

            /*  The texture for a picture, made or made again on this window's
                context when the store has a newer reading. */
            juce::OpenGLTexture* textureFor (const std::string& path)
            {
                std::uint64_t version = 0;
                const auto image = pictures.get (path, version);

                if (! image.isValid())
                    return nullptr;

                auto& held = textures[path];

                if (held.texture == nullptr || held.version != version)
                {
                    held.texture = std::make_unique<juce::OpenGLTexture>();
                    held.texture->loadImage (image);
                    held.version = version;
                    held.width = image.getWidth();
                    held.height = image.getHeight();
                }

                held.used = true;
                return held.texture.get();
            }

            void renderOpenGL() override
            {
                using namespace juce::gl;

                const auto began = steadyNanos();
                countFrame (began);

                /*  THE SAMPLE THIS FRAME IS SEEN AT: the next vsync, a frame
                    period on. */
                const auto sample = clock.sampleAt (r, began + static_cast<std::int64_t> (periodNanos));

                /*  THE DISPLAY'S OWN PIXELS within the window, which reaches a
                    pixel past it (Displays.h): what is drawn is the display's
                    size, and the pixel beyond stays black. */
                const auto scale = context.getRenderingScale();
                const auto width = std::max (1, juce::roundToInt (getWidth() * scale) - overhang.left - overhang.right);
                const auto height = std::max (1, juce::roundToInt (getHeight() * scale) - overhang.top - overhang.bottom);

                onTheDisplay (width, height);
                glDisable (GL_SCISSOR_TEST);
                glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
                glClear (GL_COLOR_BUFFER_BIT);

                if (region::ConfigReading fresh; region::readConfig (r, fresh))
                    goodConfig = std::move (fresh);

                const auto& config = goodConfig;

                std::string canvasId;
                bool testPattern = false;
                int identifyNumber = 1;
                const region::OutputReading* mine = nullptr;

                for (std::size_t at = 0; at < config.outputs.size(); ++at)
                    if (const auto& output = config.outputs[at]; output.id == outputId)
                    {
                        canvasId = output.canvas;
                        testPattern = output.testPattern;
                        identifyNumber = static_cast<int> (at) + 1;
                        mine = &output;
                    }

                const auto* canvas = canvasIn (config, canvasId);

                for (auto& held : textures)
                    held.second.used = false;

                const auto layers = layersReader.read (r);

                /*  AN OUTPUT WITH ZONES (namespace draft 40, WY) draws each of
                    its canvases offscreen, warps each onto an offscreen picture
                    of the whole output by its blend and its opacity - its own
                    canvas first - and calibrates that once onto the display. */
                const auto zoned = mine != nullptr && ! mine->zones.empty() && fillProgram != nullptr && warpProgram != nullptr
                                     && drawZoned (width, height, *mine, config, layers, sample);

                /*  A MAPPED OUTPUT draws its canvas offscreen first, at the
                    canvas's own size, and bends it onto the display after; one
                    nobody mapped draws straight onto the display, as ever. */
                const auto mapped = ! zoned && mine != nullptr && canvas != nullptr && fillProgram != nullptr && warpProgram != nullptr
                                      && (! mine->mesh.isIdentity() || ! mine->cdl.isIdentity())
                                      && bindTarget (targetAt (canvasTargets, 0), std::max (1, canvas->width), std::max (1, canvas->height));

                if (! zoned && canvas != nullptr)
                    compositeCanvas (canvasId, *canvas, layers, sample);

                /*  THE ALIGNMENT GRID (§68, ANX): into the canvas's offscreen
                    picture before it is bent, so the mesh bends it as it bends
                    the picture; straight onto the display for an output nobody
                    mapped, where canvas and display are one. */
                if (! zoned && canvas != nullptr && mine != nullptr && mine->grid)
                {
                    if (mapped)
                        drawGrid (0, 0, std::max (1, canvas->width), std::max (1, canvas->height));
                    else
                        drawGrid (overhang.left, overhang.bottom, width, height);
                }

                if (mapped)
                    warpOnto (width, height, *mine);


                /*  A PICTURE NO LAYER DREW THIS FRAME is let go from this
                    context; the store keeps it while it is wanted. */
                for (auto at = textures.begin(); at != textures.end();)
                    at = at->second.used ? std::next (at) : textures.erase (at);

                for (auto at = gradeTables.begin(); at != gradeTables.end();)
                {
                    if (at->second.used)
                    {
                        at->second.used = false;
                        ++at;
                        continue;
                    }

                    juce::gl::glDeleteTextures (1, &at->second.id);
                    at = gradeTables.erase (at);
                }

                for (auto at = movieTextures.begin(); at != movieTextures.end();)
                {
                    if (at->second.used)
                    {
                        ++at;
                        continue;
                    }

                    juce::gl::glDeleteTextures (1, &at->second.id);
                    at = movieTextures.erase (at);
                }

                if (testPattern)
                    drawTestPattern (identifyNumber, overhang.left, overhang.bottom, width, height);
            }

            /*  ONE CANVAS'S LAYERS, bottom first, into whatever is bound - the
                display, or an offscreen picture for a mapped output or a zone. */
            void compositeCanvas (const std::string& canvasId, const region::CanvasReading& canvas,
                                  const std::vector<region::LayerReading>& layers, std::int64_t sample)
            {
                using namespace juce::gl;

                if (fillProgram == nullptr || sample < 0)
                    return;

                const auto canvasWidth = static_cast<double> (std::max (1, canvas.width));
                const auto canvasHeight = static_cast<double> (std::max (1, canvas.height));

                glEnable (GL_BLEND);
                glBindVertexArray (vertexArray);

                /*  THE COMPOSITOR'S ORDER AND ITS BLEND (Compositor.h), on the
                    GPU: bottom first, each laid over what is under it. */
                for (const auto* layer : stackOf (layers, canvasId))
                {
                    const auto a = opacityOf (*layer, sample);

                    if (! (a > 0.0))
                        continue;

                    /*  THE LAYER'S BLEND (VD), on premultiplied colour - the
                        compositor's formulas (Compositor.h) as equations. */
                    switch (layer->blend)
                    {
                        case region::Blend::add:      glBlendFunc (GL_ONE, GL_ONE); break;
                        case region::Blend::screen:   glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_COLOR); break;
                        case region::Blend::multiply: glBlendFunc (GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA); break;
                        case region::Blend::normal:   glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
                    }

                    if (layer->source == region::Source::fill)
                    {
                        fillProgram->use();
                        const auto paint = paintAt (*layer, sample);
                        colour->set (static_cast<GLfloat> ((paint >> 16) & 0xffu) / 255.0f,
                                     static_cast<GLfloat> ((paint >> 8) & 0xffu) / 255.0f,
                                     static_cast<GLfloat> (paint & 0xffu) / 255.0f,
                                     static_cast<GLfloat> (a));
                        drawQuad (placementOf (*layer, sample, canvasWidth, canvasHeight, canvasWidth, canvasHeight),
                                  1.0, 0.0);
                    }
                    else if (layer->source == region::Source::picture)
                    {
                        if (pictureProgram == nullptr)
                            continue;

                        auto* texture = textureFor (layer->file);

                        if (texture == nullptr)
                            continue;

                        const auto& held = textures[layer->file];
                        const auto uMax = static_cast<double> (held.width) / std::max (1, texture->getWidth());
                        const auto vMin = 1.0 - static_cast<double> (held.height) / std::max (1, texture->getHeight());

                        pictureProgram->use();
                        glActiveTexture (GL_TEXTURE0);
                        texture->bind();
                        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                        pictureUniform->set (0);
                        opacityUniform->set (static_cast<GLfloat> (a));
                        setGrade (pictureGrade, *layer, sample);
                        drawQuad (placementOf (*layer, sample, canvasWidth, canvasHeight,
                                               static_cast<double> (held.width), static_cast<double> (held.height)),
                                  uMax, vMin);
                        texture->unbind();
                    }
                    else if (layer->source == region::Source::movie)
                    {
                        drawMovie (*layer, sample, canvasWidth, canvasHeight, a);
                    }
                    else if (layer->source == region::Source::mask && maskProgram != nullptr)
                    {
                        GLfloat corners[2 * mask::maxPoints] {};

                        for (int n = 0; n < layer->shape.count; ++n)
                        {
                            corners[2 * n] = layer->shape.x[n];
                            corners[2 * n + 1] = layer->shape.y[n];
                        }

                        maskProgram->use();
                        const auto paint = paintAt (*layer, sample);
                        maskUniforms["colour"]->set (static_cast<GLfloat> ((paint >> 16) & 0xffu) / 255.0f,
                                                     static_cast<GLfloat> ((paint >> 8) & 0xffu) / 255.0f,
                                                     static_cast<GLfloat> (paint & 0xffu) / 255.0f,
                                                     static_cast<GLfloat> (a));
                        maskUniforms["canvas"]->set (static_cast<GLfloat> (canvasWidth), static_cast<GLfloat> (canvasHeight));
                        maskUniforms["feather"]->set (layer->shape.feather);
                        maskUniforms["invert"]->set (layer->shape.invert ? 1.0f : 0.0f);
                        maskUniforms["count"]->set (static_cast<GLint> (layer->shape.count));
                        glUniform2fv (maskUniforms["corners"]->uniformID, mask::maxPoints, corners);
                        drawQuad (placementOf (*layer, sample, canvasWidth, canvasHeight, canvasWidth, canvasHeight),
                                  1.0, 0.0);
                    }
                }

                /*  THE CANVAS'S LEVEL (namespace draft §38, WT): the whole
                    composite taken towards black, once, over every layer -
                    so two layers stacked go down together as one picture,
                    never each turning see-through over the other. Before
                    the mapping and the test pattern, which are the
                    output's and not the canvas's. */
                if (const auto level = region::canvasLevelOf (r, canvasId); level < 1.0)
                {
                    fillProgram->use();
                    glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA);
                    colour->set (0.0f, 0.0f, 0.0f, static_cast<GLfloat> (1.0 - level));

                    Placement whole;
                    whole.canvasWidth = canvasWidth;
                    whole.canvasHeight = canvasHeight;
                    whole.pictureWidth = canvasWidth;
                    whole.pictureHeight = canvasHeight;
                    whole.fit = static_cast<int> (region::Fit::stretch);
                    drawQuad (whole, 1.0, 0.0);
                }

                glBindVertexArray (0);
                glDisable (GL_BLEND);
            }

            /*  THE ZONED OUTPUT (namespace draft 40, WY): its own canvas through
                its own mesh, then each zone's canvas through the zone's, each
                laid by its blend and its opacity onto an offscreen picture of
                the whole output; then that picture onto the display once, with
                the output's CDL and the dither. False when the driver gives no
                offscreen picture, and the output is drawn as before. */
            bool drawZoned (int width, int height, const region::OutputReading& output,
                            const region::ConfigReading& config, const std::vector<region::LayerReading>& layers,
                            std::int64_t sample)
            {
                using namespace juce::gl;

                if (! bindTarget (outputTarget, width, height))
                    return false;

                struct Pass
                {
                    std::string canvas;
                    region::Blend blend;
                    double opacity;
                    const Mesh* mesh;
                };

                std::vector<Pass> passes;
                passes.push_back ({ output.canvas, region::Blend::normal, 1.0, &output.mesh });

                for (const auto& zone : output.zones)
                    passes.push_back ({ zone.canvas, zone.blend, zone.opacity, &zone.mesh });

                for (std::size_t n = 0; n < passes.size(); ++n)
                {
                    const auto& pass = passes[n];
                    const auto* canvas = canvasIn (config, pass.canvas);

                    if (canvas == nullptr || ! (pass.opacity > 0.0))
                        continue;

                    auto& target = targetAt (canvasTargets, n);

                    if (! bindTarget (target, std::max (1, canvas->width), std::max (1, canvas->height)))
                        continue;

                    compositeCanvas (pass.canvas, *canvas, layers, sample);

                    //  Its canvas's grid in the canvas's picture, bent with it (ANX).
                    if (output.grid)
                        drawGrid (0, 0, std::max (1, canvas->width), std::max (1, canvas->height));

                    glBindFramebuffer (GL_FRAMEBUFFER, outputTarget.frame);
                    glViewport (0, 0, width, height);
                    glEnable (GL_BLEND);

                    switch (pass.blend)
                    {
                        case region::Blend::add:      glBlendFunc (GL_ONE, GL_ONE); break;
                        case region::Blend::screen:   glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_COLOR); break;
                        case region::Blend::multiply: glBlendFunc (GL_DST_COLOR, GL_ONE_MINUS_SRC_ALPHA); break;
                        case region::Blend::normal:   glBlendFunc (GL_ONE, GL_ONE_MINUS_SRC_ALPHA); break;
                    }

                    warpProgram->use();
                    warpUniforms["opacity"]->set (static_cast<GLfloat> (pass.opacity));
                    warpUniforms["calibrate"]->set (0.0f);
                    drawThroughMesh (targetAt (geometries, n + 1), *pass.mesh, target.texture);
                    glDisable (GL_BLEND);
                }

                //  The whole output onto the display, calibrated once.
                glBindFramebuffer (GL_FRAMEBUFFER, context.getFrameBufferID());
                onTheDisplay (width, height);
                glDisable (GL_BLEND);
                glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
                glClear (GL_COLOR_BUFFER_BIT);

                warpProgram->use();
                setCalibration (output.cdl);
                drawThroughMesh (targetAt (geometries, 0), identityMesh, outputTarget.texture);
                return true;
            }

            void setCalibration (const Cdl& cdl)
            {
                warpUniforms["opacity"]->set (1.0f);
                warpUniforms["calibrate"]->set (1.0f);
                warpUniforms["slope"]->set (static_cast<GLfloat> (cdl.slope[0]), static_cast<GLfloat> (cdl.slope[1]), static_cast<GLfloat> (cdl.slope[2]));
                warpUniforms["offset"]->set (static_cast<GLfloat> (cdl.offset[0]), static_cast<GLfloat> (cdl.offset[1]), static_cast<GLfloat> (cdl.offset[2]));
                warpUniforms["power"]->set (static_cast<GLfloat> (cdl.power[0]), static_cast<GLfloat> (cdl.power[1]), static_cast<GLfloat> (cdl.power[2]));
                warpUniforms["saturation"]->set (static_cast<GLfloat> (cdl.saturation));
            }

            /*  AN OFFSCREEN PICTURE: a half-float texture and its framebuffer,
                made or made again when the size changes, bound, and cleared to
                black. False when the driver will not give one - and the output
                is then drawn unmapped. One per canvas a zoned output draws, one
                for the whole output, so none is made again every frame. */
            struct Target
            {
                GLuint frame = 0, texture = 0;
                int width = 0, height = 0;
            };

            template <typename Slot>
            static Slot& targetAt (std::vector<Slot>& slots, std::size_t at)
            {
                if (slots.size() <= at)
                    slots.resize (at + 1);

                return slots[at];
            }

            bool bindTarget (Target& target, int canvasWidth, int canvasHeight)
            {
                using namespace juce::gl;

                if (target.frame == 0 || target.width != canvasWidth || target.height != canvasHeight)
                {
                    releaseTarget (target);

                    auto& canvasTexture = target.texture;
                    auto& canvasFrame = target.frame;

                    glGenTextures (1, &canvasTexture);
                    glBindTexture (GL_TEXTURE_2D, canvasTexture);
                    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16F, canvasWidth, canvasHeight, 0, GL_RGBA, GL_FLOAT, nullptr);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    glBindTexture (GL_TEXTURE_2D, 0);

                    glGenFramebuffers (1, &canvasFrame);
                    glBindFramebuffer (GL_FRAMEBUFFER, canvasFrame);
                    glFramebufferTexture2D (GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, canvasTexture, 0);

                    const auto complete = glCheckFramebufferStatus (GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
                    glBindFramebuffer (GL_FRAMEBUFFER, context.getFrameBufferID());

                    if (! complete)
                    {
                        releaseTarget (target);
                        return false;
                    }

                    target.width = canvasWidth;
                    target.height = canvasHeight;
                }

                glBindFramebuffer (GL_FRAMEBUFFER, target.frame);
                glViewport (0, 0, canvasWidth, canvasHeight);
                glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
                glClear (GL_COLOR_BUFFER_BIT);
                return true;
            }

            static void releaseTarget (Target& target)
            {
                using namespace juce::gl;

                if (target.frame != 0)
                    glDeleteFramebuffers (1, &target.frame);

                if (target.texture != 0)
                    glDeleteTextures (1, &target.texture);

                target = Target {};
            }

            void releaseTargets()
            {
                for (auto& target : canvasTargets)
                    releaseTarget (target);

                releaseTarget (outputTarget);
                canvasTargets.clear();
            }

            /*  THE CANVAS ONTO THE DISPLAY THROUGH THE MESH, calibrated: the
                unzoned output's one pass. */
            void warpOnto (int width, int height, const region::OutputReading& output)
            {
                using namespace juce::gl;

                glBindFramebuffer (GL_FRAMEBUFFER, context.getFrameBufferID());
                onTheDisplay (width, height);
                glDisable (GL_BLEND);
                glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
                glClear (GL_COLOR_BUFFER_BIT);

                warpProgram->use();
                setCalibration (output.cdl);
                drawThroughMesh (targetAt (geometries, 0), output.mesh, targetAt (canvasTargets, 0).texture);
            }

            /*  A PICTURE THROUGH A MESH: a grid of 64 by 64 quads, each corner
                where the mesh sends that point (Mapping.h), its vertices made
                again only when its mesh changes - one geometry per pass, so a
                zoned output's several meshes are not remade every frame. The
                program and its uniforms are the caller's. */
            struct WarpGeometry
            {
                GLuint array = 0, buffer = 0;
                Mesh drawn;
            };

            void drawThroughMesh (WarpGeometry& geometry, const Mesh& mesh, GLuint texture)
            {
                using namespace juce::gl;

                constexpr int steps = 64;

                if (warpIndices == 0)
                {
                    std::vector<GLuint> indices;
                    constexpr GLuint across = static_cast<GLuint> (steps) + 1u;

                    for (GLuint row = 0; row + 1u < across; ++row)
                        for (GLuint column = 0; column + 1u < across; ++column)
                        {
                            const auto at = row * across + column;
                            indices.insert (indices.end(), { at, at + 1u, at + across, at + 1u, at + across + 1u, at + across });
                        }

                    glGenBuffers (1, &warpIndices);
                    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, warpIndices);
                    glBufferData (GL_ELEMENT_ARRAY_BUFFER, static_cast<GLsizeiptr> (indices.size() * sizeof (GLuint)),
                                  indices.data(), GL_STATIC_DRAW);
                    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, 0);
                }

                if (geometry.array == 0)
                {
                    glGenVertexArrays (1, &geometry.array);
                    glGenBuffers (1, &geometry.buffer);
                    glBindVertexArray (geometry.array);
                    glBindBuffer (GL_ARRAY_BUFFER, geometry.buffer);
                    glBufferData (GL_ARRAY_BUFFER, sizeof (GLfloat) * 4 * (steps + 1) * (steps + 1), nullptr, GL_DYNAMIC_DRAW);

                    const auto position = juce::OpenGLShaderProgram::Attribute (*warpProgram, "position").attributeID;
                    const auto texel = juce::OpenGLShaderProgram::Attribute (*warpProgram, "texel").attributeID;
                    glEnableVertexAttribArray (position);
                    glVertexAttribPointer (position, 2, GL_FLOAT, GL_FALSE, sizeof (GLfloat) * 4, nullptr);
                    glEnableVertexAttribArray (texel);
                    glVertexAttribPointer (texel, 2, GL_FLOAT, GL_FALSE, sizeof (GLfloat) * 4,
                                           reinterpret_cast<const void*> (sizeof (GLfloat) * 2));

                    glBindBuffer (GL_ELEMENT_ARRAY_BUFFER, warpIndices);
                    glBindVertexArray (0);
                    geometry.drawn = Mesh {};
                }

                if (geometry.drawn.columns != mesh.columns || geometry.drawn.rows != mesh.rows
                      || geometry.drawn.x != mesh.x || geometry.drawn.y != mesh.y)
                {
                    std::vector<GLfloat> vertices;
                    vertices.reserve (4 * (steps + 1) * (steps + 1));

                    for (int row = 0; row <= steps; ++row)
                        for (int column = 0; column <= steps; ++column)
                        {
                            const auto s = static_cast<double> (column) / steps;
                            const auto t = static_cast<double> (row) / steps;
                            double x = 0.0, y = 0.0;
                            meshAt (mesh, s, t, x, y);

                            vertices.push_back (static_cast<GLfloat> (2.0 * x - 1.0));
                            vertices.push_back (static_cast<GLfloat> (1.0 - 2.0 * y));
                            vertices.push_back (static_cast<GLfloat> (s));
                            vertices.push_back (static_cast<GLfloat> (1.0 - t));
                        }

                    glBindBuffer (GL_ARRAY_BUFFER, geometry.buffer);
                    glBufferSubData (GL_ARRAY_BUFFER, 0, static_cast<GLsizeiptr> (vertices.size() * sizeof (GLfloat)), vertices.data());
                    geometry.drawn = mesh;
                }

                glActiveTexture (GL_TEXTURE0);
                glBindTexture (GL_TEXTURE_2D, texture);
                warpUniforms["canvas"]->set (0);

                glBindVertexArray (geometry.array);
                glDrawElements (GL_TRIANGLES, steps * steps * 6, GL_UNSIGNED_INT, nullptr);
                glBindVertexArray (0);
                glBindTexture (GL_TEXTURE_2D, 0);
            }

            /*  A PROGRAM'S GRADE UNIFORMS, and setting them for one layer: its
                numbers where they are at the sample (namespace draft §155), and
                its baked tables on texture unit one - made once a layer, since
                its curves do not move. */
            struct GradeUniforms
            {
                void make (juce::OpenGLShaderProgram& program)
                {
                    gamma = std::make_unique<juce::OpenGLShaderProgram::Uniform> (program, "gradeGamma");
                    contrast = std::make_unique<juce::OpenGLShaderProgram::Uniform> (program, "gradeContrast");
                    saturation = std::make_unique<juce::OpenGLShaderProgram::Uniform> (program, "gradeSaturation");
                    hue = std::make_unique<juce::OpenGLShaderProgram::Uniform> (program, "gradeHue");
                    curves = std::make_unique<juce::OpenGLShaderProgram::Uniform> (program, "gradeCurves");
                    tables = std::make_unique<juce::OpenGLShaderProgram::Uniform> (program, "gradeTables");
                }

                void reset()
                {
                    gamma.reset(); contrast.reset(); saturation.reset(); hue.reset(); curves.reset(); tables.reset();
                }

                std::unique_ptr<juce::OpenGLShaderProgram::Uniform> gamma, contrast, saturation, hue, curves, tables;
            };

            void setGrade (GradeUniforms& uniforms, const region::LayerReading& layer, std::int64_t sample)
            {
                using namespace juce::gl;

                if (uniforms.gamma == nullptr)
                    return;

                const auto grade = gradeAt (layer, sample);
                const auto turn = grade.hue * 3.14159265358979323846 / 180.0;

                uniforms.gamma->set (static_cast<GLfloat> (std::max (0.01, grade.gamma)));
                uniforms.contrast->set (static_cast<GLfloat> (grade.contrast / 100.0));
                uniforms.saturation->set (static_cast<GLfloat> (grade.saturation / 100.0));
                uniforms.hue->set (static_cast<GLfloat> (std::cos (turn)), static_cast<GLfloat> (std::sin (turn)));
                uniforms.curves->set (grade.hasCurves ? 1.0f : 0.0f);
                uniforms.tables->set (1);

                if (! grade.hasCurves)
                    return;

                auto& held = gradeTables[layer.id];
                held.used = true;

                if (held.id == 0)
                {
                    std::uint8_t texels[256 * 3];

                    for (std::size_t step = 0; step < 256; ++step)
                        for (std::size_t channel = 0; channel < 3; ++channel)
                            texels[step * 3 + channel] = grade.tables[channel][step];

                    glGenTextures (1, &held.id);
                    glBindTexture (GL_TEXTURE_2D, held.id);
                    glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
                    glTexImage2D (GL_TEXTURE_2D, 0, GL_RGB8, 256, 1, 0, GL_RGB, GL_UNSIGNED_BYTE, texels);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                }

                glActiveTexture (GL_TEXTURE1);
                glBindTexture (GL_TEXTURE_2D, held.id);
                glActiveTexture (GL_TEXTURE0);
            }

            /*  A MOVIE'S FRAME AT THIS SAMPLE, uploaded still compressed when it
                is not the one this context holds, and drawn by the picture's
                quad. The frame a little late rather than none while the next is
                read. */
            void drawMovie (const region::LayerReading& layer, std::int64_t sample,
                            double canvasWidth, double canvasHeight, double a)
            {
                using namespace juce::gl;

                const auto seconds = valueOf (layer, Property::time, sample, 0.0);
                const auto frame = movies.frameOf (layer.id, layer.file, seconds);

                if (frame == nullptr || frame->width <= 0)
                    return;

                auto& held = movieTextures[layer.file];
                held.used = true;

                const auto raw = ! frame->rgba.empty();
                const auto paddedWidth = raw ? frame->width : (frame->width + 3) / 4 * 4;
                const auto paddedHeight = raw ? frame->height : (frame->height + 3) / 4 * 4;

                if (held.id == 0)
                    glGenTextures (1, &held.id);

                glActiveTexture (GL_TEXTURE0);
                glBindTexture (GL_TEXTURE_2D, held.id);

                if (held.index != frame->index || held.width != frame->width)
                {
                    if (raw)
                    {
                        /*  A PREVIEW'S FRAME, as it is: RGBA, a row at a time. */
                        glPixelStorei (GL_UNPACK_ALIGNMENT, 1);
                        glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA8, frame->width, frame->height, 0,
                                      GL_RGBA, GL_UNSIGNED_BYTE, frame->rgba.data());
                    }
                    else
                    {
                        const auto format = frame->texture == hap::Texture::dxt1 ? GL_COMPRESSED_RGB_S3TC_DXT1_EXT
                                                                                 : GL_COMPRESSED_RGBA_S3TC_DXT5_EXT;

                        glCompressedTexImage2D (GL_TEXTURE_2D, 0, format, paddedWidth, paddedHeight, 0,
                                                static_cast<GLsizei> (frame->blocks.size()), frame->blocks.data());
                    }

                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
                    glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
                    held.index = frame->index;
                    held.width = frame->width;
                }

                const auto q = ! raw && frame->texture == hap::Texture::ycocgDxt5;

                if ((q ? movieQProgram : movieProgram) == nullptr)
                {
                    glBindTexture (GL_TEXTURE_2D, 0);
                    return;
                }

                (q ? movieQProgram : movieProgram)->use();
                (q ? movieQUniform : movieUniform)->set (0);
                (q ? movieQOpacity : movieOpacity)->set (static_cast<GLfloat> (a));
                setGrade (q ? movieQGrade : movieGrade, layer, sample);

                /*  THE BLOCKS RUN FROM THE TOP ROW: the picture's top is the
                    texture's first row, its bottom `height` rows down. */
                drawQuad (placementOf (layer, sample, canvasWidth, canvasHeight,
                                       static_cast<double> (frame->width), static_cast<double> (frame->height)),
                          static_cast<double> (frame->width) / paddedWidth,
                          static_cast<double> (frame->height) / paddedHeight, 0.0);

                glBindTexture (GL_TEXTURE_2D, 0);
            }

            void openGLContextClosing() override
            {
                using namespace juce::gl;

                textures.clear();

                for (auto& held : movieTextures)
                    if (held.second.id != 0)
                        glDeleteTextures (1, &held.second.id);

                movieTextures.clear();
                maskUniforms.clear();
                maskProgram.reset();
                releaseTargets();

                for (auto& geometry : geometries)
                    if (geometry.array != 0)
                    {
                        glDeleteBuffers (1, &geometry.buffer);
                        glDeleteVertexArrays (1, &geometry.array);
                    }

                geometries.clear();

                if (warpIndices != 0)
                    glDeleteBuffers (1, &warpIndices);

                warpIndices = 0;
                warpUniforms.clear();
                warpProgram.reset();

                for (auto& held : gradeTables)
                    if (held.second.id != 0)
                        glDeleteTextures (1, &held.second.id);

                gradeTables.clear();
                pictureGrade.reset();
                movieGrade.reset();
                movieQGrade.reset();
                movieUniform.reset();
                movieOpacity.reset();
                movieQUniform.reset();
                movieQOpacity.reset();
                movieProgram.reset();
                movieQProgram.reset();

                if (vertexBuffer != 0)
                    glDeleteBuffers (1, &vertexBuffer);

                if (vertexArray != 0)
                    glDeleteVertexArrays (1, &vertexArray);

                vertexBuffer = 0;
                vertexArray = 0;
                colour.reset();
                pictureUniform.reset();
                opacityUniform.reset();
                fillProgram.reset();
                pictureProgram.reset();
            }

            /*  WHICH PROJECTOR IS WHICH (Mapping.h's identifyPattern): a
                thick frame in the output's colour and its number on a black
                plate, drawn by clearing thin rectangles - no text, no
                geometry. `number` is the output's place in the configuration,
                from one, which is the Video tab's order. */
            static void drawTestPattern (int number, int left, int bottom, int width, int height)
            {
                using namespace juce::gl;

                const auto pattern = identifyPattern (number, width, height);
                const auto bar = [left, bottom] (const GridBar& at)
                {
                    glScissor (left + at.x, bottom + at.y, at.w, at.h);
                    glClear (GL_COLOR_BUFFER_BIT);
                };

                glEnable (GL_SCISSOR_TEST);
                glClearColor (pattern.colour[0], pattern.colour[1], pattern.colour[2], 1.0f);

                for (const auto& edge : pattern.frame)
                    bar (edge);

                glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
                bar (pattern.plate);
                glClearColor (pattern.colour[0], pattern.colour[1], pattern.colour[2], 1.0f);

                for (const auto& segment : pattern.digits)
                    bar (segment);

                glDisable (GL_SCISSOR_TEST);
                glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
            }

            /*  AN ALIGNMENT GRID (§68, ANX, Mapping.h's bars) into whatever is
                bound, `width` by `height` from (left, bottom), by clearing thin
                rectangles white as the test pattern is. In this renderer it
                goes into the canvas's picture before the warp, so a mapped
                output's CDL grades it with the picture. */
            static void drawGrid (int left, int bottom, int width, int height)
            {
                using namespace juce::gl;

                glEnable (GL_SCISSOR_TEST);
                glClearColor (1.0f, 1.0f, 1.0f, 1.0f);

                for (const auto& bar : gridBars (width, height))
                {
                    glScissor (left + bar.x, bottom + bar.y, bar.w, bar.h);
                    glClear (GL_COLOR_BUFFER_BIT);
                }

                glDisable (GL_SCISSOR_TEST);
                glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
            }

            /*  THE DISPLAY'S PIXELS AS THE VIEWPORT, in the window's own - whose
                origin is its bottom-left corner, under the pixel it reaches
                past the display, if that is below. */
            void onTheDisplay (int width, int height) const
            {
                juce::gl::glViewport (overhang.left, overhang.bottom, width, height);
            }

            /*  THE OUTPUT'S FRAMES AS NUMBERS (§35.7): every frame counted, a
                frame begun more than half a period late counted late, and how
                far each strays from its period, smoothed. */
            void countFrame (std::int64_t began)
            {
                auto& state = r.outputs[static_cast<std::size_t> (slot)];

                if (lastFrame > 0)
                {
                    const auto interval = static_cast<double> (began - lastFrame);

                    if (interval > 1.5 * periodNanos)
                        state.framesLate.fetch_add (1, std::memory_order_relaxed);

                    jitterMs = jitterMs * 0.95 + 0.05 * std::abs (interval - periodNanos) * 1.0e-6;
                    state.jitterMs.store (static_cast<float> (jitterMs), std::memory_order_relaxed);
                }

                lastFrame = began;
                state.framesPresented.fetch_add (1, std::memory_order_relaxed);
            }

            region::Region& r;
            const PictureStore& pictures;
            const MovieStore& movies;
            std::string outputId;
            int slot = 0;
            double periodNanos = 1.0e9 / 60.0;
            DisplayInfo covering;
            Overhang overhang;
            region::ConfigReading goodConfig;       ///< the last read whole (B124)
            LayersReader layersReader;

            juce::OpenGLContext context;
            std::unique_ptr<juce::OpenGLShaderProgram> fillProgram, pictureProgram;
            std::unique_ptr<juce::OpenGLShaderProgram::Uniform> colour, pictureUniform, opacityUniform;
            GLuint vertexArray = 0;
            GLuint vertexBuffer = 0;

            struct HeldTexture
            {
                std::unique_ptr<juce::OpenGLTexture> texture;
                std::uint64_t version = 0;
                int width = 0;
                int height = 0;
                bool used = false;
            };

            std::map<std::string, HeldTexture> textures;

            std::unique_ptr<juce::OpenGLShaderProgram> movieProgram, movieQProgram;
            std::unique_ptr<juce::OpenGLShaderProgram::Uniform> movieUniform, movieOpacity, movieQUniform, movieQOpacity;

            struct MovieTexture
            {
                GLuint id = 0;
                int index = -1;
                int width = 0;
                bool used = false;
            };

            std::map<std::string, MovieTexture> movieTextures;

            GradeUniforms pictureGrade, movieGrade, movieQGrade;

            std::unique_ptr<juce::OpenGLShaderProgram> maskProgram;
            std::map<std::string, std::unique_ptr<juce::OpenGLShaderProgram::Uniform>> maskUniforms;

            std::unique_ptr<juce::OpenGLShaderProgram> warpProgram;
            std::map<std::string, std::unique_ptr<juce::OpenGLShaderProgram::Uniform>> warpUniforms;
            std::vector<Target> canvasTargets;
            Target outputTarget;
            std::vector<WarpGeometry> geometries;
            GLuint warpIndices = 0;
            const Mesh identityMesh = Mesh::identity();

            struct GradeTable
            {
                GLuint id = 0;
                bool used = false;
            };

            std::map<std::string, GradeTable> gradeTables;

            ClockReader clock;
            std::int64_t lastFrame = 0;
            double jitterMs = 0.0;

            JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (OutputWindow)
        };

        //==============================================================================
        /*  THE STORES AS THE NEW RENDERER READS THEM (render/Painter.h). */
        struct StoreSources final : render::Sources
        {
            StoreSources (const PictureStore& picturesToRead, const MovieStore& moviesToRead, const TextStore& textsToRead)
                : pictures (picturesToRead), movies (moviesToRead), texts (textsToRead) {}

            render::TextPicture text (const std::string& layerId) const override
            {
                return texts.get (layerId);
            }

            juce::Image picture (const std::string& path, std::uint64_t& version) const override
            {
                return pictures.get (path, version);
            }

            std::shared_ptr<const render::MovieFrame> movieFrame (const std::string& path, double seconds) const override
            {
                return movies.frame (path, movies.frameAt (path, seconds));
            }

            const PictureStore& pictures;
            const MovieStore& movies;
            const TextStore& texts;
        };

        /*  A PROJECTOR'S WINDOW ON THE NEW RENDERER (namespace draft §44.4):
            black, covering its display as §39 places it - a pixel past an edge
            no other display touches, which the author confirmed on screen on
            2026-10-08 - never the focus, never a button on the task bar; and in
            it the native view the device draws into, which JUCE never paints. */
        class ProjectorWindow final : public juce::Component
        {
        public:
            ProjectorWindow (const DisplayInfo& display, const Overhang& overhangToUse)
                : covering (display), overhang (overhangToUse)
            {
                setOpaque (true);
                setWantsKeyboardFocus (false);
                setMouseCursor (juce::MouseCursor::NoCursor);
                setBounds (display.x, display.y, display.width, display.height);

                addToDesktop (juce::ComponentPeer::windowIsTemporary
                                | juce::ComponentPeer::windowIgnoresKeyPresses);
                setAlwaysOnTop (true);
                setVisible (true);

                /*  ON EVERY SPACE OF ITS DISPLAY, NEVER ONE OF ITS OWN (§150): a
                    borderless window over the display's whole frame, above the
                    menu bar and Dock by its level (JUCE's for a temporary window
                    on top) - not macOS's full screen, which would move it to a
                    Space of its own - and left in place by a change of Space or
                    by Mission Control on that display. */
                app::keepOnEverySpace (getWindowHandle());

                coverDisplay (getWindowHandle(), covering, overhang);
                view = render::makeNativeView (getWindowHandle(), pixelWidth(), pixelHeight());
                render::fitNativeView (view, getWindowHandle(), pixelWidth(), pixelHeight());

                /*  ITS BLACK PAINTED BEFORE THE RENDER THREAD IS HANDED ITS VIEW
                    (2026-10-17), as at start-up, where opening the device left
                    time for it. A window made again - put away and shown - while
                    the monitor kept this thread busy painted later, over frames
                    already presenting. */
                if (auto* peer = getPeer())
                    peer->performAnyPendingRepaintsNow();
            }

            ~ProjectorWindow() override
            {
                render::destroyNativeView (view);
            }

            void paint (juce::Graphics& g) override
            {
                g.fillAll (juce::Colours::black);
            }

            void resized() override
            {
                render::fitNativeView (view, getWindowHandle(), pixelWidth(), pixelHeight());
            }

            //  Asked each second (§39): back over its display's pixels, its view with it.
            void keepCovering()
            {
                coverDisplay (getWindowHandle(), covering, overhang);
                app::keepOnEverySpace (getWindowHandle());
                render::fitNativeView (view, getWindowHandle(), pixelWidth(), pixelHeight());
            }

            render::NativeView view;

        private:
            int pixelWidth() const
            {
                return std::max (1, juce::roundToInt (static_cast<float> (getWidth()) * juce::Component::getApproximateScaleFactorForComponent (this)));
            }

            int pixelHeight() const
            {
                return std::max (1, juce::roundToInt (static_cast<float> (getHeight()) * juce::Component::getApproximateScaleFactorForComponent (this)));
            }

            DisplayInfo covering;
            Overhang overhang;

            JUCE_DECLARE_NON_COPYABLE (ProjectorWindow)
        };

        /*  A PROJECTOR AS THE RENDER THREAD IS GIVEN IT: which output, its
            frames' slot, the view to draw into, where the display's own pixels
            are inside it, its refresh, and a pixel of its display - the graphics
            card driving it is the one drawn on. */
        struct ProjectorSpec
        {
            std::string outputId;
            int slot = 0;
            render::NativeView view;
            Overhang overhang;
            double refreshHz = 60.0;
            int pointX = 0;
            int pointY = 0;
        };

        /*  AN OUTPUT SENT TO OTHER PROGRAMS (namespace draft §44, YA): which,
            its frames' slot, how, under which name, how often. */
        struct SenderSpec
        {
            std::string outputId;
            int slot = 0;
            region::OutputKind kind = region::OutputKind::spout;
            std::string name;
            double frameRate = 60.0;
        };

        /*  AN OUTPUT DOWN A CARD'S CABLE (namespace draft §71): which, its
            frames' slot, the card, and how it is opened. */
        struct CardSpec
        {
            std::string outputId;
            int slot = 0;
            std::string cardId;
            card::OutputSettings settings;

            /*  The logical output channel each of the cable's channels
                carries, -1 for silence (§71, APH); empty, no sound. */
            std::vector<int> soundChannels {};
        };

        /*  A CARD CARRYING SOUND SENDS ITS PICTURE AND ITS SOUND THIS FAR
            BEHIND GO.DOT'S COUNT (§71, APK): a sample is known only once the
            audio thread has made it, and must reach the card before the card
            plays it - so both wait, together, and leave together. Shown in
            the output's latency; M77 settles it. */
        constexpr std::int64_t cardSoundDelayNanos = 60'000'000;

        //==============================================================================
        /*  THE NEW RENDERER'S THREAD (namespace draft §44.4): the one device,
            the painter, a surface on each projector's view; woken by its
            displays' refreshes (YJ), it reads the configuration and the layers
            once, draws each projector that is due - each canvas composited once
            for them all - commits, shows them and counts their frames. Never on
            the message thread, so a window being made or moved never holds a
            frame up. */
        /*  WHAT CARDS AND CAMERAS THERE ARE, LOOKED FOR ON A THREAD OF ITS OWN
            (audit 2026-12-26, B42), once a second: how long a driver takes to
            answer is the driver's, and asked on the thread that draws, every
            output waited for it. */
        class DeviceLook final : private juce::Thread
        {
        public:
            DeviceLook() : juce::Thread ("video devices")  { startThread (juce::Thread::Priority::low); }
            ~DeviceLook() override                         { stopThread (4000); }

            //  What was found last; false until the first look has ended.
            bool latest (std::string& cardsNow, std::string& devicesNow) const
            {
                const std::lock_guard<std::mutex> hold (lock);
                cardsNow = cards;
                devicesNow = devices;
                return looked;
            }

        private:
            void run() override
            {
                const card::ThreadScope apartment;

                while (! threadShouldExit())
                {
                    const auto found = card::system().find();
                    auto cardsFound = card::describe (found);
                    auto devicesFound = render::discoverDevices (found);

                    {
                        const std::lock_guard<std::mutex> hold (lock);
                        cards = std::move (cardsFound);
                        devices = std::move (devicesFound);
                        looked = true;
                    }

                    wait (1000);
                }
            }

            mutable std::mutex lock;
            std::string cards, devices;
            bool looked = false;
        };

        class RenderLoop final : private juce::Thread
        {
        public:
            RenderLoop (region::Region& regionToDraw, const PictureStore& pictures, const MovieStore& movies,
                        const TextStore& texts, audio::cardsound::Region* soundToRead = nullptr)
                : juce::Thread ("video render"), r (regionToDraw), sources (pictures, movies, texts), soundRing (soundToRead)
            {
                startThread (juce::Thread::Priority::high);
            }

            ~RenderLoop() override
            {
                signalThreadShouldExit();
                changed.notify_all();
                stopThread (4000);
            }

            /*  THE PROJECTORS AND SENDERS TO DRAW, in place of those before -
                returning once the render thread has let go of the old ones'
                surfaces, so their windows may go. */
            void setOutputs (std::vector<ProjectorSpec> specs, std::vector<SenderSpec> senderSpecs = {},
                             std::vector<CardSpec> cardSpecs = {})
            {
                std::unique_lock<std::mutex> hold (lock);
                wanted = std::move (specs);
                wantedSenders = std::move (senderSpecs);
                wantedCards = std::move (cardSpecs);
                ++generation;
                changed.notify_all();
                changed.wait_for (hold, std::chrono::seconds (2), [this] { return taken == generation || stopped; });
            }

            /*  WHETHER THIS LOOP IS DRAWING FRAMES - it draws for a projector,
                a sender or an insert, and not otherwise - and which stills named
                to read ahead it holds settled on the device (namespace draft
                §48, AAT): a still is ready only once there while frames are
                drawn. Any thread. */
            /** How many times round this thread has been: one that stands is one stuck (B40). Any thread. */
            std::uint64_t turnsTaken() const noexcept { return turns.load (std::memory_order_relaxed); }

            bool drawing() const
            {
                const std::lock_guard<std::mutex> hold (aheadLock);
                return lastDrawn > 0 && steadyNanos() - lastDrawn < 1'000'000'000;
            }

            bool settledAhead (const std::string& path) const
            {
                const std::lock_guard<std::mutex> hold (aheadLock);
                return std::find (settled.begin(), settled.end(), path) != settled.end();
            }

        private:
            std::atomic<std::uint64_t> turns { 0 };
            DeviceLook deviceLook;
            /*  What the read-ahead may hold on the device at once (AAT). */
            static constexpr std::size_t keepBudget = std::size_t { 512 } * 1024 * 1024;

            struct Frames
            {
                std::int64_t last = 0;
                double jitterMs = 0.0;

                /*  When its surface last showed a frame, or was made: what tells
                    a projector left behind from one that is only waiting. */
                std::int64_t shownAt = 0;
            };

            /*  How long a projector may go without a frame before it is drawn
                anyway: well past any display's refresh, short enough not to be
                seen as a fault. */
            static constexpr std::int64_t leftBehindNanos = 250'000'000;

            /*  A VIDEO INPUT AS THE RENDER THREAD HOLDS IT (§44, YB): what it
                was made for - its kind and sender - its receiver, why there is
                none, and when to try again. */
            struct Taking
            {
                std::string key;
                std::unique_ptr<render::Receiver> receiver;
                std::string why;
                std::int64_t retryAt = 0;
            };

            /*  A VIDEO INSERT AS THE RENDER THREAD HOLDS IT (§44, YE): what it
                was made for, how the cue's picture goes and how it comes back,
                why either is not there, and when to try again. */
            struct Inserting
            {
                std::string key;
                std::unique_ptr<render::Sender> sender;
                std::unique_ptr<render::Receiver> receiver;
                std::string why;
                std::string sendWhy;
                std::string backWhy;

                /*  EACH SIDE TRIED AGAIN ON ITS OWN (§47, AAK): a return not
                    there yet never takes the send down with it, which had the
                    other program lose Go.dot's picture every two seconds. */
                std::int64_t sendRetryAt = 0;
                std::int64_t backRetryAt = 0;
                bool sendNow = false;

                //  Black, a few times a second, while no cue goes through it.
                std::int64_t idleDue = 0;
                bool idleNow = false;
            };

            /*  A SENDER AS THE RENDER THREAD HOLDS IT: what sends, when it is
                next due, and the projector whose refresh it rides, if one has
                its rate (YJ). */
            struct Sending
            {
                SenderSpec spec;
                std::unique_ptr<render::Sender> sender;
                std::int64_t due = 0;
                int rides = -1;
                Frames frames;
            };

            /*  A CARD OUTPUT AS THE RENDER THREAD HOLDS IT (§71, APB): the
                card's output, why there is none and when to try again; the
                next frame number to schedule and when the first was drawn;
                the card's stream fitted against the machine's clock, in
                microseconds; and the pixels read back. */
            struct Carding
            {
                CardSpec spec;
                std::unique_ptr<card::Output> output {};
                std::string why {};
                std::int64_t retryAt = 0;
                std::int64_t next = 0;
                std::int64_t prerollBegan = 0;
                ClockEstimate line {};
                std::vector<std::uint8_t> pixels {};

                /*  THE SKEW'S WINDOW (§3.19d): where the card's line and the
                    sound's stood when it opened, and the skew last said - over
                    a window as long as can be, a minute at most, so the
                    jitter of each reading is divided by the time between. */
                std::int64_t skewAt = 0;
                double skewCard = 0.0;
                double skewSound = 0.0;
                double skewPpm = 0.0;

                /*  ITS SOUND (§71, APK): placed by its sample, how far behind
                    Go.dot's count it and the picture go, and the blocks the
                    card would not take. */
                card::SoundPlacer placer {};
                std::vector<std::int32_t> soundOut {};
                std::vector<const float*> soundLanes {};
                std::int64_t delayNanos = 0;
                std::uint64_t soundRefused = 0;
                std::uint64_t soundSent = 0;
            };

            /*  FRAMES WAITING ON A CARD (APC): two, 40 ms at 50p - the video
                horizon. More would hold the picture behind the sound. */
            static constexpr int cardDepth = 2;

            void run() override
            {
                //  A card is opened and fed from this thread (§71): COM's apartment for it, on Windows.
                const card::ThreadScope apartment;

                std::vector<ProjectorSpec> specs;
                std::vector<std::unique_ptr<render::Surface>> surfaces;
                std::vector<Frames> frames;
                std::vector<Sending> sending;
                std::vector<Carding> carding;
                std::map<std::string, Taking> taking;
                std::map<std::string, Inserting> inserting;
                bool insertsDeclared = false;
                region::ConfigReading goodConfig;       ///< the last read whole (B124)
                LayersReader layersReader;
                bool insertDeviceTried = false;
                std::int64_t nextInsertLook = 0;
                std::int64_t nextInsertBeat = 0;
                std::unique_ptr<render::Painter> painter;
                std::uint64_t have = 0;
                std::string deviceProblem;

                //  The stills named to read ahead, and the list they were read from (§48, AAT).
                std::vector<std::string> keep;
                std::uint32_t keepUnder = 0xffffffffu;
                ClockReader clock;
                soundLine = &clock.estimate;
                std::int64_t nextStates = 0;
                std::int64_t nextDiscovery = 0;
                std::int64_t nextCardStates = 0;
                auto sayInsertsLater = false;

                /*  THE DEVICE, the first time there is something to draw or to
                    take in: on the card driving the first projector's display. */
                const auto openDevice = [&] (bool hasPoint, int pointX, int pointY)
                {
                    if (gpu::isOpen())
                        return;

                    /*  WFG_VIDEO_SOFTWARE=1 draws on the system's software
                        rasteriser: a test, and a program it hands pictures to,
                        on the one "card" both are sure to have - Spout shares
                        only between programs on the same one. */
                    gpu::OpenOptions options;
                    options.software = juce::SystemStats::getEnvironmentVariable ("WFG_VIDEO_SOFTWARE", {}) == "1";
                    options.hasPoint = hasPoint;
                    options.pointX = pointX;
                    options.pointY = pointY;
                    options.nativeDisplay = render::nativeDisplay();

                    painter.reset();
                    deviceProblem.clear();

                    if (gpu::open (options, deviceProblem))
                    {
                        painter = std::make_unique<render::Painter> (sources);

                        if (! painter->make (deviceProblem))
                            painter.reset();
                    }
                    else
                    {
                        deviceProblem = "the graphics device would not start: " + deviceProblem;
                    }
                };

                /*  THE VIDEO INPUTS (§44, YB, YD): a receiver for each declared
                    and enabled - never made at GO - its newest picture taken in
                    and handed to the painter; what each is doing written back a
                    few times a second, and what other programs offer once. */
                const auto takeIn = [&] (const region::ConfigReading& config)
                {
                    const auto now = steadyNanos();
                    std::set<std::string> present;

                    for (const auto& input : config.inputs)
                    {
                        present.insert (input.id);
                        auto& held = taking[input.id];
                        const auto key = std::to_string (static_cast<int> (input.kind)) + "|" + input.sender + "|" + input.videoMode;

                        if (! input.enabled)
                        {
                            held.receiver.reset();
                            held.key.clear();
                            held.why = "switched off";
                        }
                        else if (held.key != key || (held.receiver == nullptr && now >= held.retryAt))
                        {
                            held.receiver.reset();
                            held.key = key;
                            held.why.clear();

                            if (painter != nullptr)
                                held.receiver = render::makeReceiver (input.kind, input.sender, held.why, input.videoMode);
                            else
                                held.why = deviceProblem;

                            held.retryAt = now + 2'000'000'000;
                        }

                        if (held.receiver != nullptr)
                        {
                            held.receiver->update();

                            /*  LOST, AND TOLD TO GO BLACK (§198, BYA): two seconds
                                with nothing arriving, as the receiver counts them,
                                so a dropped frame is held whatever the show says. */
                            const auto drawn = region::inputDrawn (input, held.receiver->connected());

                            if (painter != nullptr)
                                painter->setInputPicture (input.id, drawn ? held.receiver->picture() : sg_view {},
                                                          drawn ? held.receiver->width() : 0,
                                                          drawn ? held.receiver->height() : 0);
                        }
                        else if (painter != nullptr)
                        {
                            painter->setInputPicture (input.id, {}, 0, 0);
                        }
                    }

                    for (auto at = taking.begin(); at != taking.end();)
                    {
                        if (present.count (at->first) > 0)
                        {
                            ++at;
                            continue;
                        }

                        if (painter != nullptr)
                            painter->setInputPicture (at->first, {}, 0, 0);

                        at = taking.erase (at);
                    }

                    if (now >= nextStates)
                    {
                        nextStates = now + 250'000'000;
                        sayInsertsLater = true;
                        std::size_t n = 0;

                        for (; n < config.inputs.size() && n < static_cast<std::size_t> (region::maxInputs); ++n)
                        {
                            const auto& input = config.inputs[n];
                            const auto& held = taking[input.id];
                            const auto* receiver = held.receiver.get();
                            region::writeInputState (r, n, input.id, receiver != nullptr && receiver->connected(),
                                                     receiver != nullptr ? receiver->width() : 0,
                                                     receiver != nullptr ? receiver->height() : 0,
                                                     receiver != nullptr ? receiver->frameRate() : 0.0,
                                                     receiver != nullptr ? receiver->problem() : held.why,
                                                     receiver != nullptr ? receiver->format() : std::string {});
                        }

                        for (; n < static_cast<std::size_t> (region::maxInputs); ++n)
                            if (r.inputs[n].inputId[0] != 0)
                                region::writeInputState (r, n, {}, false, 0, 0, 0.0, {});
                    }

                    if (now >= nextDiscovery)
                    {
                        nextDiscovery = now + 1'000'000'000;
                        region::writeAvailable (r, render::discoverSenders());

                        //  And the video cards (§71) and what brings a picture in (§72), as the thread that looks last found them.
                        std::string cardsNow, devicesNow;

                        if (deviceLook.latest (cardsNow, devicesNow))
                        {
                            region::writeCards (r, cardsNow);
                            region::writeDevices (r, devicesNow);
                        }
                    }

                    /*  THE INSERTS (§44, YE): a sender for the cue's picture and a
                        receiver for what comes back, made when declared; what
                        came back handed to the painter, before anything draws. */
                    std::set<std::string> declared;

                    for (const auto& insert : config.inserts)
                    {
                        declared.insert (insert.id);
                        auto& held = inserting[insert.id];
                        const auto key = std::to_string (static_cast<int> (insert.kind)) + "|" + insert.sendName + "|"
                                       + insert.returnSender;

                        if (held.key != key)
                        {
                            if (painter != nullptr)
                                painter->releaseOffscreen ("insert:" + insert.id);

                            held = Inserting {};
                            held.key = key;
                        }

                        if (painter == nullptr)
                        {
                            held.why = deviceProblem;
                        }
                        else
                        {
                            if (held.sender == nullptr && now >= held.sendRetryAt)
                            {
                                held.sendRetryAt = now + 2'000'000'000;
                                held.sendWhy.clear();
                                held.sender = render::makeSender (insert.kind, insert.sendName, 60.0, held.sendWhy);
                            }

                            //  Nothing named to come back from: nothing to try.
                            if (held.receiver == nullptr && ! insert.returnSender.empty() && now >= held.backRetryAt)
                            {
                                held.backRetryAt = now + 2'000'000'000;
                                held.backWhy.clear();
                                held.receiver = render::makeReceiver (insert.kind, insert.returnSender, held.backWhy);
                            }

                            held.why = ! held.sendWhy.empty() ? held.sendWhy
                                     : insert.returnSender.empty() ? std::string ("nothing named to come back from")
                                                                   : held.backWhy;
                        }

                        if (held.receiver != nullptr)
                        {
                            held.receiver->update();

                            /*  A RETURN LOST DRAWS BLACK (PRD §3.x's inserts; audit
                                2026-12-26, B41): NDI's kept its last picture, and
                                the renderer went on drawing it under a warning. */
                            const auto back = held.receiver->connected();

                            if (painter != nullptr)
                                painter->setInsertReturn (insert.id, back ? held.receiver->picture() : sg_view {},
                                                          back ? held.receiver->width() : 0, back ? held.receiver->height() : 0);
                        }
                        else if (painter != nullptr)
                        {
                            painter->setInsertReturn (insert.id, {}, 0, 0);
                        }
                    }

                    for (auto at = inserting.begin(); at != inserting.end();)
                    {
                        if (declared.count (at->first) > 0)
                        {
                            ++at;
                            continue;
                        }

                        if (painter != nullptr)
                        {
                            painter->setInsertReturn (at->first, {}, 0, 0);
                            painter->releaseOffscreen ("insert:" + at->first);
                        }

                        at = inserting.erase (at);
                    }
                };

                /*  EACH INSERT'S STATE, a few times a second: what comes back, how
                    often, how long since, and why a cue shows black. */
                const auto sayInserts = [&] (const region::ConfigReading& config)
                {
                    std::size_t n = 0;

                    for (; n < config.inserts.size() && n < static_cast<std::size_t> (region::maxInserts); ++n)
                    {
                        const auto& insert = config.inserts[n];
                        const auto& held = inserting[insert.id];
                        const auto* back = held.receiver.get();
                        std::string why = held.why;

                        if (why.empty() && back != nullptr)
                            why = back->problem();

                        if (why.empty() && painter != nullptr && painter->insertUsers (insert.id) > 1)
                            why = "two cues go through it at once: the later has it, the other shows black";

                        region::writeInsertState (r, n, insert.id, back != nullptr && back->connected(),
                                                  back != nullptr ? back->frameRate() : 0.0,
                                                  back != nullptr ? back->age() : 0.0, why);
                    }

                    for (; n < static_cast<std::size_t> (region::maxInserts); ++n)
                        if (r.inserts[n].insertId[0] != 0)
                            region::writeInsertState (r, n, {}, false, 0.0, 0.0, {});
                };

                while (! threadShouldExit())
                {
                    turns.fetch_add (1, std::memory_order_relaxed);
                    render::FramePool pool;

                    /*  WHETHER ANY INSERT IS DECLARED (§47, AAK), looked at twice a
                        second: one keeps this thread drawing with nothing else to. */
                    if (const auto looked = steadyNanos(); looked >= nextInsertLook)
                    {
                        nextInsertLook = looked + 500'000'000;
                        region::ConfigReading peek;

                        if (region::readConfig (r, peek))
                            insertsDeclared = ! peek.inserts.empty();
                    }

                    //  THE PROJECTORS CHANGED: the old surfaces let go first, and said so.
                    auto rebuilt = false;
                    auto idle = false;

                    {
                        std::unique_lock<std::mutex> hold (lock);

                        if (generation != have)
                        {
                            surfaces.clear();

                            for (auto& was : sending)
                                if (painter != nullptr)
                                    painter->releaseOffscreen ("send:" + was.spec.outputId);

                            sending.clear();

                            for (const auto& spec : wantedSenders)
                                sending.push_back ({ spec, nullptr, 0, -1, {} });

                            for (auto& was : carding)
                                if (painter != nullptr)
                                {
                                    painter->releaseOffscreen ("card:" + was.spec.outputId);
                                    painter->releaseOffscreen ("card10:" + was.spec.outputId);
                                }

                            carding.clear();

                            for (const auto& spec : wantedCards)
                            {
                                Carding held;
                                held.spec = spec;
                                carding.push_back (std::move (held));
                            }

                            specs = wanted;
                            have = generation;
                            taken = generation;
                            rebuilt = true;
                            changed.notify_all();
                        }
                        else if (surfaces.empty() && sending.empty() && carding.empty() && ! insertsDeclared)
                        {
                            changed.wait_for (hold, std::chrono::milliseconds (100),
                                              [this, have] { return generation != have || threadShouldExit(); });
                            idle = true;
                        }
                    }

                    /*  NOTHING TO DRAW: the inputs still taken in, and what other
                        programs offer still looked for, a few times a second. */
                    if (idle)
                    {
                        if (region::ConfigReading fresh; region::readConfig (r, fresh))
                            goodConfig = std::move (fresh);

                        const auto& config = goodConfig;

                        if (std::any_of (config.inputs.begin(), config.inputs.end(),
                                         [] (const region::InputReading& input) { return input.enabled; }))
                            openDevice (false, 0, 0);

                        if (gpu::isOpen())
                            takeIn (config);

                        continue;
                    }

                    if (rebuilt)
                    {
                        if (! specs.empty() || ! sending.empty() || ! carding.empty())
                            openDevice (! specs.empty(), specs.empty() ? 0 : specs.front().pointX,
                                        specs.empty() ? 0 : specs.front().pointY);

                        frames.assign (specs.size(), Frames {});

                        for (auto& one : frames)
                            one.shownAt = steadyNanos();

                        for (const auto& spec : specs)
                        {
                            std::string why = deviceProblem;
                            std::unique_ptr<render::Surface> surface;

                            if (painter != nullptr)
                                surface = render::makeSurface (spec.view, why);

                            if (surface == nullptr)
                                sayProblem (spec.slot, why);

                            surfaces.push_back (std::move (surface));
                        }

                        for (auto& one : sending)
                        {
                            std::string why = deviceProblem;

                            if (painter != nullptr)
                                one.sender = render::makeSender (one.spec.kind, one.spec.name, one.spec.frameRate, why);

                            if (one.sender == nullptr)
                                sayProblem (one.spec.slot, why);

                            //  At a projector's rate, it rides that projector's refresh (YJ).
                            for (std::size_t n = 0; n < specs.size(); ++n)
                                if (surfaces[n] != nullptr && std::abs (specs[n].refreshHz - one.spec.frameRate) < 0.5)
                                {
                                    one.rides = static_cast<int> (n);
                                    break;
                                }
                        }

                        continue;
                    }

                    /*  AN INSERT WITH NOTHING ELSE TO DRAW opens the device, once,
                        as an input does (§47, AAK). */
                    if (! insertsDeclared)
                        insertDeviceTried = false;
                    else if (painter == nullptr && ! insertDeviceTried)
                    {
                        insertDeviceTried = true;
                        openDevice (false, 0, 0);
                    }

                    if (painter == nullptr)
                    {
                        std::unique_lock<std::mutex> hold (lock);
                        changed.wait_for (hold, std::chrono::milliseconds (100),
                                          [this, have] { return generation != have || threadShouldExit(); });
                        continue;
                    }

                    /*  EACH DISPLAY AT ITS OWN REFRESH (YJ): woken when one is
                        ready for a frame. */
                    std::vector<render::Surface*> live;
                    double fastest = 24.0;

                    for (std::size_t n = 0; n < surfaces.size(); ++n)
                        if (surfaces[n] != nullptr)
                        {
                            live.push_back (surfaces[n].get());
                            fastest = std::max (fastest, specs[n].refreshHz);
                        }

                    /*  A SENDER KEEPING ITS OWN TIME is due at its next frame:
                        the wait is no longer than that. */
                    auto waitMs = 50;
                    const auto now = steadyNanos();

                    for (const auto& one : sending)
                        if (one.sender != nullptr && one.rides < 0)
                            waitMs = std::min (waitMs, std::max (0, static_cast<int> ((one.due - now) / 1000000)));

                    /*  THE CARDS (§71, APF): each opened when it can be, tried
                        again every two seconds when not; and while one is
                        open, the loop looks at it every few milliseconds - a
                        card asks for frames on its own clock (APB). */
                    for (auto& held : carding)
                    {
                        if (held.output == nullptr && now >= held.retryAt)
                            openCard (held, now);

                        if (held.output != nullptr)
                            waitMs = std::min (waitMs, 4);
                    }

                    /*  AND THE INSERTS KEEP A BEAT OF THEIR OWN (namespace draft
                        §47, AAK): sixty frames a second while any is declared,
                        with no projector to ride - their send up before any cue
                        goes through, a cue's picture sent while one does. */
                    if (insertsDeclared)
                        waitMs = std::min (waitMs, std::max (0, static_cast<int> ((nextInsertBeat - now) / 1000000)));

                    const auto refreshed = ! live.empty() && render::waitForRefresh (live, fastest, std::max (1, waitMs));

                    if (live.empty() && waitMs > 0)
                        std::this_thread::sleep_for (std::chrono::milliseconds (waitMs));

                    const auto began = steadyNanos();
                    std::vector<Sending*> sendNow;

                    for (auto& one : sending)
                    {
                        if (one.sender == nullptr)
                            continue;

                        const auto rideDue = one.rides >= 0 && surfaces[static_cast<std::size_t> (one.rides)] != nullptr
                                               && surfaces[static_cast<std::size_t> (one.rides)]->due;

                        if (rideDue || (one.rides < 0 && began >= one.due))
                            sendNow.push_back (&one);
                    }

                    const auto insertBeat = insertsDeclared && began >= nextInsertBeat;

                    if (insertBeat)
                        nextInsertBeat = began + 16'666'667;

                    /*  A CARD IS DUE while fewer than two frames wait on it, its
                        clock fitted as it goes; one that went - unplugged - is
                        let go and tried again. */
                    std::vector<Carding*> cardNow;

                    for (auto& held : carding)
                    {
                        if (held.output == nullptr)
                            continue;

                        if (const auto lost = held.output->problem(); ! lost.empty())
                        {
                            sayProblem (held.spec.slot, lost);
                            held.output.reset();
                            held.retryAt = began + 2'000'000'000;
                            continue;
                        }

                        fitCard (held);

                        if (held.output->waiting() < cardDepth)
                            cardNow.push_back (&held);
                    }

                    //  THE CARDS' SOUND (§71, APK): what the audio thread made, placed.
                    feedCardSound (carding, clock, began);

                    /*  A PROJECTOR NEVER LEFT BEHIND (the author, 2026-10-17: put
                        away and shown again while the monitor was open, it stayed
                        dark). A display's wake is used up by the frame it asks for
                        and given back only when that frame is presented; one woken
                        that drew nothing - its output missing from the pass's
                        configuration, its swap chain not ready while its window was
                        coming up - was never woken again, and said nothing wrong.
                        One a quarter of a second without a frame is drawn anyway,
                        which gives its wake back. */
                    auto revived = false;

                    for (std::size_t n = 0; n < surfaces.size() && n < frames.size(); ++n)
                        if (surfaces[n] != nullptr && ! surfaces[n]->due && began - frames[n].shownAt > leftBehindNanos)
                        {
                            surfaces[n]->due = true;
                            frames[n].shownAt = began;    // one try a quarter second, not every pass
                            revived = true;
                        }

                    if (! refreshed && ! revived && sendNow.empty() && ! insertBeat && cardNow.empty())
                        continue;

                    /*  THE LAST ONE READ WELL where this read fell inside a write
                        (audit 2026-12-26, B124): what a failed read left was an
                        empty one, and every camera, receiver and insert was
                        closed for it and opened again a frame later. */
                    if (region::ConfigReading fresh; region::readConfig (r, fresh))
                        goodConfig = std::move (fresh);

                    const auto& config = goodConfig;
                    takeIn (config);
                    painter->beginFrame (config, layersReader.read (r),
                                         [this] (const std::string& id) { return region::canvasLevelOf (r, id); });

                    /*  THE STILLS READ AHEAD, onto the device before GO (§48,
                        AAT): the list read again when the engine wrote it. */
                    if (std::vector<Preload> named; r.preparedSeq.load (std::memory_order_acquire) != keepUnder
                                                      && region::readPrepared (r, named, keepUnder))
                    {
                        keep.clear();

                        for (const auto& item : named)
                            if (! item.movie)
                                keep.push_back (item.path);
                    }

                    painter->keepPictures (keep, keepBudget);

                    /*  EACH INSERT'S PICTURE (YF): the holding cue's alone, for
                        the sample a frame on, sent once the frame is committed. */
                    {
                        const auto sample = clock.sampleAt (r, began + static_cast<std::int64_t> (1.0e9 / std::max (24.0, fastest)));

                        for (auto& [insertId, held] : inserting)
                        {
                            held.sendNow = held.sender != nullptr
                                         && painter->drawInsertPicture (insertId, sample, render::senderFormat());

                            /*  NO CUE THROUGH IT: black, five times a second, so the
                                send is there for the other program to find and
                                stay patched to (§47, AAK) - Spout lists a sender
                                only once it has sent a frame. */
                            held.idleNow = held.sender != nullptr && ! held.sendNow && began >= held.idleDue
                                         && painter->drawInsertBlack (insertId, render::senderFormat());

                            if (held.idleNow)
                                held.idleDue = began + 200'000'000;
                        }
                    }

                    if (sayInsertsLater)
                    {
                        sayInserts (config);
                        sayInsertsLater = false;
                    }

                    std::vector<std::size_t> drawn;

                    for (std::size_t n = 0; n < surfaces.size(); ++n)
                    {
                        auto* surface = surfaces[n].get();

                        if (surface == nullptr || ! surface->due)
                            continue;

                        surface->due = false;
                        const auto& spec = specs[n];
                        const region::OutputReading* output = nullptr;

                        for (const auto& reading : config.outputs)
                            if (reading.id == spec.outputId)
                                output = &reading;

                        sg_swapchain swapchain {};

                        if (output == nullptr || ! surface->acquire (swapchain))
                            continue;

                        /*  THE SAMPLE THIS FRAME IS SEEN AT: its own display's
                            next refresh, a period on. */
                        const auto period = 1.0e9 / std::max (24.0, spec.refreshHz);
                        const auto sample = clock.sampleAt (r, began + static_cast<std::int64_t> (period));

                        render::Target target;
                        target.swapchain = swapchain;
                        target.format = swapchain.color_format;
                        target.width = swapchain.width;
                        target.height = swapchain.height;
                        target.viewX = spec.overhang.left;
                        target.viewY = spec.overhang.top;
                        target.viewWidth = std::max (1, swapchain.width - spec.overhang.left - spec.overhang.right);
                        target.viewHeight = std::max (1, swapchain.height - spec.overhang.top - spec.overhang.bottom);

                        painter->drawOutput (*output, sample, target);
                        drawn.push_back (n);
                    }

                    /*  THE SENDERS DUE, each its output drawn into a picture of
                        its own at the canvas's size, for the sample a frame on. */
                    std::vector<Sending*> sent;

                    for (auto* one : sendNow)
                    {
                        const region::OutputReading* output = nullptr;

                        for (const auto& reading : config.outputs)
                            if (reading.id == one->spec.outputId)
                                output = &reading;

                        const region::CanvasReading* canvas = nullptr;

                        if (output != nullptr)
                            for (const auto& reading : config.canvases)
                                if (reading.id == output->canvas)
                                    canvas = &reading;

                        const auto period = 1.0e9 / std::clamp (one->spec.frameRate, 1.0, 240.0);
                        one->due = std::max (one->due + static_cast<std::int64_t> (period), began);

                        if (output == nullptr)
                            continue;

                        const auto width = canvas != nullptr ? std::max (1, canvas->width) : 1920;
                        const auto height = canvas != nullptr ? std::max (1, canvas->height) : 1080;
                        const auto sample = clock.sampleAt (r, began + static_cast<std::int64_t> (period));

                        painter->drawOutput (*output, sample, painter->offscreenTarget ("send:" + one->spec.outputId, width, height,
                                                                                       render::senderFormat()));
                        sent.push_back (one);
                    }

                    /*  THE CARDS DUE (APB): the next frame drawn at the card's
                        format, for the sample at the moment the card will send
                        it - which the stream fitted to the machine's clock says
                        once it runs, a frame a period before then. Behind the
                        stream, the next frame is the next one to come. */
                    std::vector<Carding*> cardDrawn;

                    for (auto* held : cardNow)
                    {
                        const region::OutputReading* output = nullptr;

                        for (const auto& reading : config.outputs)
                            if (reading.id == held->spec.outputId)
                                output = &reading;

                        const auto pixelFormat = held->output->format();

                        if (output == nullptr || (pixelFormat != card::PixelFormat::bgra8 && pixelFormat != card::PixelFormat::yuv10))
                            continue;

                        const auto& format = held->output->mode().format;
                        const auto periodNanos = static_cast<double> (format.frameDuration) * 1.0e9 / static_cast<double> (format.timeScale);
                        std::int64_t moment = 0;

                        if (held->output->started() && held->line.hasStarted())
                        {
                            const auto streamMicros = held->next * format.frameDuration * 1'000'000 / format.timeScale;
                            moment = held->line.nanosAt (streamMicros);
                        }
                        else
                        {
                            if (held->prerollBegan == 0)
                                held->prerollBegan = began;

                            moment = held->prerollBegan + static_cast<std::int64_t> (static_cast<double> (held->next) * periodNanos);
                        }

                        //  Behind Go.dot's count with the sound it carries, if it carries any (APK).
                        const auto sample = clock.sampleAt (r, moment - held->delayNanos);

                        /*  10-BIT YUV (APD): the output drawn at sixteen bits a
                            channel, then packed on the graphics card, a texel a
                            word of the card's row. BGRA as it is drawn. */
                        if (pixelFormat == card::PixelFormat::yuv10)
                        {
                            painter->drawOutput (*output, sample, painter->offscreenTarget ("card:" + held->spec.outputId, format.width,
                                                                                            format.height, SG_PIXELFORMAT_RGBA16));
                            painter->packV210 ("card:" + held->spec.outputId, "card10:" + held->spec.outputId,
                                               card::rowBytesFor (card::PixelFormat::yuv10, format.width) / 4);
                        }
                        else
                        {
                            painter->drawOutput (*output, sample, painter->offscreenTarget ("card:" + held->spec.outputId, format.width,
                                                                                            format.height, render::senderFormat()));
                        }

                        cardDrawn.push_back (held);
                    }

                    sg_commit();

                    for (const auto n : drawn)
                    {
                        surfaces[n]->present();
                        countFrame (specs[n], frames[n], began);
                        frames[n].shownAt = began;
                    }

                    /*  THE GRAPHICS DEVICE TAKEN AWAY (audit 2026-12-24, A30;
                        namespace draft §186, BWL; Gpu.h's `lost`). Nothing
                        drawn on it will ever be shown again and nothing made
                        on it can be kept, so the process is left here, at the
                        end of a frame, with why written where the engine reads
                        it - and the engine starts a renderer on a new device,
                        as it does after any other end it did not ask for.
                        Left at once and not through the windows' teardown,
                        which asks a dead device to let go of everything it
                        made. */
                    if (gpu::lost())
                    {
                        region::writeText (r.problem, std::string ("the graphics device was reset or removed; starting the renderer again"));
                        r.failed.store (1, std::memory_order_release);
                        std::fprintf (stderr, "wfg video-render: the graphics device was reset or removed; leaving\n");
                        std::fflush (stderr);
                        std::_Exit (4);
                    }

                    for (auto& [insertId, held] : inserting)
                        if (held.sendNow || held.idleNow)
                        {
                            const auto image = painter->insertImage (insertId);
                            const auto desc = sg_query_image_desc (image);
                            held.sender->send (image, desc.width, desc.height);
                            held.sendNow = false;
                            held.idleNow = false;
                        }

                    for (auto* held : cardDrawn)
                        sendToCard (*held, painter->offscreenImage ((held->output->format() == card::PixelFormat::yuv10 ? "card10:" : "card:")
                                                                    + held->spec.outputId));

                    for (auto* one : sent)
                    {
                        const auto image = painter->offscreenImage ("send:" + one->spec.outputId);
                        const auto desc = sg_query_image_desc (image);

                        if (one->sender->send (image, desc.width, desc.height))
                        {
                            ProjectorSpec counted;
                            counted.slot = one->spec.slot;
                            counted.refreshHz = one->spec.frameRate;
                            countFrame (counted, one->frames, began);
                        }
                    }

                    painter->endFrame();

                    //  What each card is doing, four times a second (§71).
                    if (began >= nextCardStates)
                    {
                        nextCardStates = began + 250'000'000;

                        for (auto& held : carding)
                            sayCard (held);
                    }

                    /*  AND WHAT OF THE READ-AHEAD IS SETTLED ON THE DEVICE, for
                        the session to say ready (§48, AAT). */
                    {
                        std::vector<std::string> settledNow;

                        for (const auto& path : keep)
                            if (painter->settledAhead (path))
                                settledNow.push_back (path);

                        const std::lock_guard<std::mutex> hold (aheadLock);
                        settled = std::move (settledNow);
                        lastDrawn = began;
                    }
                }

                surfaces.clear();
                sending.clear();
                carding.clear();
                soundLine = nullptr;
                taking.clear();
                inserting.clear();
                painter.reset();
                gpu::close();

                const std::lock_guard<std::mutex> hold (lock);
                stopped = true;
                changed.notify_all();
            }

            void sayProblem (int slot, const std::string& why)
            {
                if (slot < 0 || slot >= static_cast<int> (region::maxOutputs))
                    return;

                auto& state = r.outputs[static_cast<std::size_t> (slot)];
                region::beginWrite (state.seq);
                state.bound.store (0u, std::memory_order_relaxed);
                region::writeText (state.problem, why);
                region::endWrite (state.seq);
            }

            /*  THE CARDS' SOUND (§71, APK): every block the audio thread made
                since the last pass taken from the ring - each card's channels
                from the lanes that carry them - and each card's sound placed
                from where it was up to 150 ms ahead of its stream, each sample
                read at the position on Go.dot's count the two clock lines say
                it stands for, as far behind as the card's picture. The ring is
                emptied whether a card takes its sound or not, so it never
                fills while none does. */
            void feedCardSound (std::vector<Carding>& carding, ClockReader& clock, std::int64_t now)
            {
                if (soundRing == nullptr)
                    return;

                const auto lanes = audio::cardsound::lanesOf (*soundRing);
                audio::cardsound::Block block;

                while (audio::cardsound::peek (*soundRing, block))
                {
                    for (auto& held : carding)
                    {
                        if (held.output == nullptr || held.placer.channels() == 0)
                            continue;

                        held.soundLanes.assign (static_cast<std::size_t> (held.placer.channels()), nullptr);

                        for (std::size_t c = 0; c < held.spec.soundChannels.size() && c < held.soundLanes.size(); ++c)
                        {
                            const auto at = std::find (lanes.begin(), lanes.end(), held.spec.soundChannels[c]);
                            const auto lane = static_cast<int> (at - lanes.begin());

                            if (at != lanes.end() && lane < block.lanes)
                                held.soundLanes[c] = block.lane[static_cast<std::size_t> (lane)];
                        }

                        held.placer.take (block.sample, block.frames, block.rate, held.soundLanes);
                    }

                    audio::cardsound::release (*soundRing);
                }

                for (auto& held : carding)
                {
                    if (held.output == nullptr || held.placer.channels() == 0 || ! held.output->started()
                          || ! held.line.hasStarted() || ! clock.estimate.hasStarted())
                        continue;

                    const auto cardSampleAt = [&held] (std::int64_t nanos)
                    {
                        return held.line.sampleAt (nanos) * 48 / 1000;   // the stream's microseconds, at 48 kHz
                    };

                    //  The first time: ten milliseconds ahead of the stream.
                    if (! held.placer.started())
                        held.placer.startAt (cardSampleAt (now) + 480);

                    const auto goDotAt = [&held, &clock] (std::int64_t cardSample)
                    {
                        const auto moment = held.line.nanosAt (cardSample * 1000 / 48);
                        return clock.estimate.sampleAtExact (moment - held.delayNanos);
                    };

                    const auto placed = held.placer.place (cardSampleAt (now + 150'000'000), goDotAt, held.soundOut);

                    if (placed <= 0)
                        continue;

                    if (held.output->scheduleSound (held.soundOut.data(), placed, held.placer.next() - placed))
                        held.soundSent += static_cast<std::uint64_t> (placed);
                    else
                        held.soundRefused += static_cast<std::uint64_t> (placed);
                }
            }

            void sayBound (int slot)
            {
                if (slot < 0 || slot >= static_cast<int> (region::maxOutputs))
                    return;

                auto& state = r.outputs[static_cast<std::size_t> (slot)];
                region::beginWrite (state.seq);
                state.bound.store (1u, std::memory_order_relaxed);
                region::writeText (state.problem, std::string {});
                region::endWrite (state.seq);
            }

            /*  A CARD OPENED (§71, APF), or why not; tried again in two
                seconds either way should it fail. */
            void openCard (Carding& held, std::int64_t now)
            {
                held.retryAt = now + 2'000'000'000;
                held.why.clear();

                if (held.spec.cardId.empty())
                {
                    sayProblem (held.spec.slot, "no card chosen");
                    return;
                }

                held.output = card::system().openOutput (held.spec.cardId, held.spec.settings, held.why);

                if (held.output == nullptr)
                {
                    sayProblem (held.spec.slot, held.why.empty() ? std::string ("the card would not open") : held.why);
                    return;
                }

                held.next = 0;
                held.prerollBegan = 0;
                held.line = {};
                held.skewAt = 0;
                held.skewPpm = 0.0;
                held.soundRefused = 0;
                held.soundSent = 0;
                held.delayNanos = held.spec.soundChannels.empty() ? 0 : cardSoundDelayNanos;
                held.placer.setChannels (held.spec.soundChannels.empty() ? 0 : held.spec.settings.audioChannels);
                sayBound (held.spec.slot);
            }

            /*  THE CARD'S CLOCK AGAINST THE MACHINE'S (APB), fed from each
                reading - the stream in microseconds, a rate the line takes as
                it takes a sound's - and the next frame moved past the stream
                when the stream has overtaken it. */
            static void fitCard (Carding& held)
            {
                std::int64_t streamNanos = 0;
                std::int64_t nanos = 0;

                if (! held.output->started() || ! held.output->clock (streamNanos, nanos))
                    return;

                held.line.feed (streamNanos / 1000, nanos, 1'000'000);

                const auto& format = held.output->mode().format;

                //  Whole seconds first: in one product it ran out of 64 bits after 43 hours (audit 2026-12-26, B125).
                constexpr std::int64_t second = 1'000'000'000;
                const auto showing = (streamNanos / second * format.timeScale + streamNanos % second * format.timeScale / second)
                                       / format.frameDuration;

                if (held.next <= showing)
                    held.next = showing + 1;
            }

            /*  THE FRAME DRAWN FOR THE CARD, read back into a frame the card
                lends - its rows as long as the card wants them, blue first -
                scheduled at its number; sending starts once two wait. */
            void sendToCard (Carding& held, sg_image image)
            {
                int width = 0;
                int height = 0;
                auto format = SG_PIXELFORMAT_NONE;

                if (! gpu::readBackBytes (image, held.pixels, width, height, format))
                    return;

                const auto frame = held.output->lend();

                if (frame.pixels == nullptr)
                    return;

                const auto& mode = held.output->mode().format;
                const auto rows = std::min (height, mode.height);
                const auto tenBit = held.output->format() == card::PixelFormat::yuv10;

                //  A v210 picture is a texel a word, its row the card's row; BGRA a pixel a texel.
                const auto rowBytes = tenBit ? std::min (static_cast<std::size_t> (width) * 4, static_cast<std::size_t> (frame.rowBytes))
                                             : static_cast<std::size_t> (std::min (width, mode.width)) * 4;
                const auto swap = ! tenBit && format == SG_PIXELFORMAT_RGBA8;

                for (int y = 0; y < rows; ++y)
                {
                    const auto* from = held.pixels.data() + static_cast<std::size_t> (y) * static_cast<std::size_t> (width) * 4;
                    auto* to = static_cast<std::uint8_t*> (frame.pixels) + static_cast<std::size_t> (y) * static_cast<std::size_t> (frame.rowBytes);
                    std::memcpy (to, from, rowBytes);

                    if (swap)
                        for (std::size_t x = 0; x < rowBytes; x += 4)
                            std::swap (to[x], to[x + 2]);
                }

                if (! held.output->schedule (frame, held.next))
                    return;

                ++held.next;

                if (! held.output->started() && held.output->waiting() >= cardDepth)
                    held.output->start (0);
            }

            /*  WHAT A CARD OUTPUT IS DOING (§71.3): its frames as the card
                counted them, how long it holds one, its clock against the
                sound's, its reference. */
            void sayCard (Carding& held)
            {
                const auto slot = held.spec.slot;

                if (held.output == nullptr || slot < 0 || slot >= static_cast<int> (region::maxOutputs))
                    return;

                const auto counted = held.output->completions();
                auto& state = r.outputs[static_cast<std::size_t> (slot)];
                state.framesPresented.store (static_cast<std::uint64_t> (counted.shown + counted.late), std::memory_order_relaxed);
                state.framesLate.store (static_cast<std::uint64_t> (counted.late + counted.dropped), std::memory_order_relaxed);

                const auto& format = held.output->mode().format;
                const auto latencyMs = static_cast<double> (held.output->waiting()) * static_cast<double> (format.frameDuration) * 1000.0
                                         / static_cast<double> (format.timeScale)
                                     + static_cast<double> (held.delayNanos) * 1.0e-6;

                /*  THE SKEW (PRD §3.19d): how far the card's stream went
                    against how far the sound's samples went, over the window -
                    nought until both lines have started and a second has gone. */
                const auto pair = region::readClock (r);
                const auto now = steadyNanos();

                if (held.line.hasStarted() && soundLine != nullptr && soundLine->hasStarted() && pair.sampleRate > 0)
                {
                    const auto cardAt = static_cast<double> (held.line.sampleAt (now));
                    const auto soundAt = static_cast<double> (soundLine->sampleAt (now));
                    const auto span = static_cast<double> (now - held.skewAt) * 1.0e-9;

                    if (held.skewAt == 0 || span > 60.0)
                    {
                        held.skewAt = now;
                        held.skewCard = cardAt;
                        held.skewSound = soundAt;
                    }
                    else if (span >= 1.0)
                    {
                        const auto cardSeconds = (cardAt - held.skewCard) * 1.0e-6;
                        const auto soundSeconds = (soundAt - held.skewSound) / static_cast<double> (pair.sampleRate);

                        if (soundSeconds > 0.0)
                            held.skewPpm = (cardSeconds / soundSeconds - 1.0) * 1.0e6;
                    }
                }

                region::writeCardState (r, static_cast<std::size_t> (slot), latencyMs, held.skewPpm,
                                        static_cast<std::uint32_t> (held.output->reference()),
                                        held.placer.late() + held.soundRefused, held.soundSent);
            }

            /*  THE OUTPUT'S FRAMES AS NUMBERS (§35.7): every frame counted, one
                begun more than half a period late counted late, and how far
                each strays from its period, smoothed. */
            void countFrame (const ProjectorSpec& spec, Frames& counted, std::int64_t began)
            {
                if (spec.slot < 0 || spec.slot >= static_cast<int> (region::maxOutputs))
                    return;

                auto& state = r.outputs[static_cast<std::size_t> (spec.slot)];
                const auto period = 1.0e9 / std::max (24.0, spec.refreshHz);

                if (counted.last > 0)
                {
                    const auto interval = static_cast<double> (began - counted.last);

                    if (interval > 1.5 * period)
                        state.framesLate.fetch_add (1, std::memory_order_relaxed);

                    counted.jitterMs = counted.jitterMs * 0.95 + 0.05 * std::abs (interval - period) * 1.0e-6;
                    state.jitterMs.store (static_cast<float> (counted.jitterMs), std::memory_order_relaxed);
                }

                counted.last = began;
                state.framesPresented.fetch_add (1, std::memory_order_relaxed);
            }

            region::Region& r;
            StoreSources sources;

            std::mutex lock;
            std::condition_variable changed;
            std::vector<ProjectorSpec> wanted;
            std::vector<SenderSpec> wantedSenders;
            std::vector<CardSpec> wantedCards;

            //  The sound's line as the render thread fits it, for a card's skew (§71).
            const ClockEstimate* soundLine = nullptr;

            //  The ring the audio thread fills with the sound cards embed, or none (§71, APJ).
            audio::cardsound::Region* soundRing = nullptr;
            std::uint64_t generation = 0;
            std::uint64_t taken = 0;
            bool stopped = false;

            //  The read-ahead's stills settled on the device, and when a frame was last drawn (§48).
            mutable std::mutex aheadLock;
            std::vector<std::string> settled;
            std::int64_t lastDrawn = 0;
        };

        //==============================================================================
        /*  A THREAD THAT DOES ONE THING EACH TIME IT IS WOKEN, at a low priority:
            the monitor's pictures (namespace draft §83), drawn off the thread that
            tells the stores where every playhead is. */
        class WakeThread final : public juce::Thread
        {
        public:
            WakeThread (const juce::String& name, std::function<void()> jobToRun)
                : juce::Thread (name), job (std::move (jobToRun))
            {
            }

            ~WakeThread() override
            {
                signalThreadShouldExit();
                notify();
                stopThread (4000);
            }

        private:
            void run() override
            {
                while (! threadShouldExit())
                {
                    wait (250);

                    if (! threadShouldExit())
                        job();
                }
            }

            std::function<void()> job;
        };

        //==============================================================================
        /*  THE RENDERER'S MESSAGE THREAD, a hundred times a second: alive, the
            parent still there, the displays and the configuration followed,
            and - with no window - the probes. */
        class Session final : private juce::Timer
        {
        public:
            Session (region::Region& regionToServe, std::int64_t parentPidToWatch, bool windowedToUse, bool nativeToUse,
                     audio::cardsound::Region* soundToRead = nullptr)
                : r (regionToServe), parentPid (parentPidToWatch), windowed (windowedToUse), sampler (pictures, movies, texts)
            {
                /*  THE NEW RENDERER (namespace draft §44), unless the old
                    OpenGL one is asked for (`--renderer=gl`) - kept until the
                    author has seen the new on the projectors. */
                /*  Without windows too: a sending output needs no display, and
                    a renderer with none (`--no-window`) still sends. */
                if (nativeToUse)
                    loop = std::make_unique<RenderLoop> (r, pictures, movies, texts, soundToRead);

                /*  HOLDING NOTHING YET (namespace draft §48), said before this
                    renderer says it is up: a renderer started again must not be
                    read as holding what the last one held. */
                region::writeHeld (r, 0, {});

                followDisplays (true);
                startTimer (10);
            }

            ~Session() override
            {
                stopTimer();

                //  The monitor's thread stopped before anything it draws from goes.
                monitorThread.reset();

                if (loop != nullptr)
                    loop->setOutputs ({});

                projectors.clear();
                loop.reset();
                windows.clear();
            }

        private:
            void timerCallback() override
            {
                ++ticks;

                /*  THE THREAD THAT DRAWS HAS TO BE ALIVE FOR THE HEART TO BEAT
                    (audit 2026-12-26, B40): stuck in a driver, it froze every
                    output while this one, the message thread, beat on and the
                    engine saw nothing to restart. Eight seconds of it, longer
                    than opening a device or a card takes. */
                const auto beatAt = steadyNanos();

                if (const auto turned = loop != nullptr ? loop->turnsTaken() : 0; loop == nullptr || turned != turnsSeen)
                {
                    turnsSeen = turned;
                    turnedAt = beatAt;
                }

                if (beatAt - turnedAt < 8'000'000'000)
                    r.heartbeat.fetch_add (1, std::memory_order_release);

                const auto orphaned = parentPid > 0 && ticks % 100 == 0 && ! plugin::process::isAlive (parentPid);

                if (orphaned || r.shouldExit.load (std::memory_order_acquire) != 0)
                {
                    juce::MessageManager::getInstance()->stopDispatchLoop();
                    return;
                }

                /*  THE LAST READ WHOLE GOES ON BEING READ (audit 2026-12-27, gpu-7),
                    as in the two threads that draw: a read that fell inside a write
                    left no canvases, and a title was drawn for a canvas of another
                    size. And displays that moved are told once, so that is kept
                    until a read has used it. */
                if (ticks % 100 == 0 && followDisplays (false))
                    displaysMoved = true;

                region::ConfigReading fresh;
                const auto readWhole = region::readConfig (r, fresh);

                if (readWhole)
                    goodConfig = std::move (fresh);

                const auto& config = goodConfig;

                if (readWhole && (config.seq != boundSeq || displaysMoved))
                {
                    boundSeq = config.seq;

                    /*  THE WINDOWS ARE MADE AGAIN ONLY WHEN WHICH OUTPUT IS ON
                        WHICH DISPLAY CHANGED (namespace draft 40): a mesh, a
                        zone, a calibration or a canvas is read by every frame
                        from the configuration, so a corner dragged in the warp
                        editor moves the picture without the projector going
                        black for a moment, each step of the drag. */
                    std::string key;

                    /*  WHICH SOUND CHANNELS, and not how many (audit 2026-12-26,
                        B38): another pair on the cable was the same key, and the
                        card went on looking for the channels it had. */
                    const auto soundKeyOf = [] (const auto& channels)
                    {
                        std::string said;

                        for (const auto channel : channels)
                            said += std::to_string (channel) + ",";

                        return said;
                    };

                    for (const auto& output : config.outputs)
                        key += output.id + "|" + (output.enabled ? "1" : "0") + (output.hidden ? "h" : "") + "|"
                             + output.display + "|" + output.displayId + "|" + std::to_string (static_cast<int> (output.kind))
                             + "|" + output.sendName + "|" + osc::formatDouble (output.frameRate)
                             + "|" + output.card + "|" + output.videoMode + "|" + std::to_string (static_cast<int> (output.key))
                             + "|" + soundKeyOf (output.sound) + ";";

                    if (displaysMoved || key != boundKey)
                    {
                        boundKey = key;
                        bind (config);
                    }

                    displaysMoved = false;
                }

                //  Each window over its display's pixels, half a second after the display check (§39).
                if (ticks % 100 == 50)
                {
                    for (auto& window : windows)
                        window->keepCovering();

                    for (auto& projector : projectors)
                        projector->keepCovering();
                }

                /*  WHAT THE ENGINE NAMED TO READ AHEAD (VX; namespace draft
                    §48), read again only when it wrote it again - and read
                    BEFORE THE LAYERS, so a new start second reaches the store
                    before the layer that plays from it. What the store lets go
                    of is decided once a pass, by its `want` below, against this
                    list and these layers together (§91, AVI): the engine writes
                    a GO's layer before the list that no longer names its file,
                    and a trim on this list alone, against the layers of the
                    pass before, let go of what was read ahead in the very pass
                    the layer named it. */
                if (const auto seqNow = r.preparedSeq.load (std::memory_order_acquire);
                    (! preparedRead || seqNow != preparedUnder) && region::readPrepared (r, preparedNow, preparedUnder))
                {
                    preparedRead = true;

                    //  Its movies to the movie store, from the second GO will start each at.
                    std::vector<MovieStore::Ahead> moviesAhead;

                    for (const auto& item : preparedNow)
                        if (item.movie)
                            moviesAhead.push_back ({ item.path, item.seconds, item.direction });

                    movies.prepare (moviesAhead);
                }

                /*  THE PICTURES WANTED, in the order they are read: every
                    layer's, the picked cue's, then what the engine named. */
                const auto layers = layersReader.read (r);
                std::vector<std::string> wanted;

                const auto want = [&wanted] (const std::string& path)
                {
                    if (! path.empty() && std::find (wanted.begin(), wanted.end(), path) == wanted.end())
                        wanted.push_back (path);
                };

                std::map<std::string, int> moviesWanted;
                const auto now = clock.sampleAt (r, steadyNanos());

                /*  AND THE PICKED CUE'S, while the monitor wants its tile
                    (namespace draft §47, AAH): its picture read with the
                    others, its movie by a store of its own - the frame it is
                    looked at, which a playing layer of the same file must not
                    be pulled away from. */
                region::LayerReading tileLayer;
                const auto* const tileNamed = r.tileWanted.load (std::memory_order_acquire) != 0 ? tileKept.read (r.tileLayer) : nullptr;
                const auto tileUp = tileNamed != nullptr;

                if (tileUp)
                    tileLayer = *tileNamed;

                if (tileUp && tileLayer.source == region::Source::movie && ! tileLayer.file.empty())
                {
                    tileMovies.want ({ { tileLayer.file, std::max (0, tileMovies.frameAt (tileLayer.file,
                                                                                          valueOf (tileLayer, Property::time, 0, 0.0))) } });
                    tileMovieHeld = true;
                }
                else if (tileMovieHeld)
                {
                    tileMovies.want ({});
                    tileMovieHeld = false;
                }

                for (const auto& layer : layers)
                {
                    if (layer.source == region::Source::picture)
                        want (layer.file);

                    /*  A MOVIE AND THE FRAME ITS PLAYHEAD IS ON NOW - the store
                        reads from there on. NOT A SLOT PAST ITS REMOVAL (§91,
                        AVK): unseen until it is let go a second on, it would
                        hold the file's one playhead where a new layer of the
                        same file wants its start - and `frame` gives the nearest
                        frame BEFORE an index, so a start would get nothing. */
                    const auto removed = layer.removeAt != region::notRemoved && now >= layer.removeAt;

                    if (layer.source == region::Source::movie && ! layer.file.empty() && ! removed)
                        moviesWanted[layer.file] = std::max (0, movies.frameAt (layer.file,
                                                                                 valueOf (layer, Property::time, std::max<std::int64_t> (now, 0), 0.0)));
                }

                movies.want (moviesWanted);

                /*  THE WORDS EACH TEXT LAYER SHOWS (61, AKL), and the tile's: drawn at
                    the canvas's pixels times the layer's own scale, one to four. */
                std::vector<TextStore::Want> textsWanted;

                const auto textWant = [&config] (const region::LayerReading& layer, std::string key)
                {
                    const auto* canvas = canvasIn (config, layer.canvas);
                    TextStore::Want w;
                    w.key = std::move (key);
                    w.look = layer.text;
                    w.fill = layer.paint;
                    w.canvasWidth = canvas != nullptr ? std::max (1, canvas->width) : 1920;
                    w.canvasHeight = canvas != nullptr ? std::max (1, canvas->height) : 1080;
                    w.scale = std::clamp (layer.scale / 100.0, 1.0, 4.0);
                    return w;
                };

                for (const auto& layer : layers)
                    if (layer.source == region::Source::text)
                        textsWanted.push_back (textWant (layer, layer.id));

                if (tileUp && tileLayer.source == region::Source::text)
                    textsWanted.push_back (textWant (tileLayer, "tile"));

                texts.want (std::move (textsWanted));

                if (tileUp && tileLayer.source == region::Source::picture)
                    want (tileLayer.file);

                for (const auto& item : preparedNow)
                    if (! item.movie)
                        want (item.path);

                if (wanted != lastWanted)
                {
                    lastWanted = wanted;
                    pictures.want (wanted);
                }

                answerPrepared();

                if (! windowed)
                    probe (config, layers);

                /*  WHAT EACH PICTURE AND EACH CANVAS SHOWS, as one colour, a
                    tenth of a second apart (namespace draft §38, WR). */
                if (++tintTicks >= 10)
                {
                    tintTicks = 0;
                    writeTints (config, layers);

                    //  And each canvas small, while a monitor wants them (namespace draft 40).
                    const auto previews = r.previewWanted.load (std::memory_order_acquire) != 0;

                    /*  AND THE PICKED CUE'S TILE (§47, AAH): for three seconds after
                        each new request - long enough for its picture or its
                        frame to be read - and for as long as a capture is live. */
                    const auto serial = r.tileSerial.load (std::memory_order_acquire);

                    if (serial != tileSerialSeen)
                    {
                        tileSerialSeen = serial;
                        tileFreshUntil = ticks + 300;
                    }

                    /*  ...and for as long as a blur cue is picked, whose tile is the
                        canvas beneath it as it is now (61). */
                    const auto tileNow = tileUp && (ticks <= tileFreshUntil || tileLayer.source == region::Source::capture
                                                      || tileLayer.source == region::Source::blur);

                    /*  BOTH DRAWN ON THE MONITOR'S OWN THREAD (the author, 2026-10-18:
                        "When the video monitor is on, it steals the picture from the
                        canvas output"; namespace draft §83). Drawn here, a pixel at a
                        time - tens of milliseconds a tenth of a second, a tile asked
                        for again on every pass while its cue plays - they held up the
                        ticks that tell the stores where each movie's playhead is, the
                        movie on the output fell behind and went black, and putting
                        the projectors away and back waited behind them too. */
                    if (previews || tileNow)
                        handToMonitor (config, layers, previews,
                                       tileNow ? std::optional<region::LayerReading> (tileLayer) : std::nullopt, serial);
                }
            }

            /*  WHAT THE MONITOR IS TO DRAW NEXT, handed to its thread (§83): the
                configuration and the layers as this pass read them, copied, and the
                newest only - a monitor drawing behind skips to what is now. */
            void handToMonitor (const region::ConfigReading& config, const std::vector<region::LayerReading>& layers,
                                bool previews, std::optional<region::LayerReading> tile, std::uint32_t serial)
            {
                {
                    const std::lock_guard<std::mutex> hold (monitorLock);
                    monitorJob = MonitorJob { config, layers, previews, std::move (tile), serial };
                }

                if (monitorThread == nullptr)
                {
                    monitorThread = std::make_unique<WakeThread> ("video monitor", [this] { drawMonitor(); });
                    monitorThread->startThread (juce::Thread::Priority::low);
                }

                monitorThread->notify();
            }

            //  On the monitor's thread: the previews and the tile it was last handed.
            void drawMonitor()
            {
                std::optional<MonitorJob> job;

                {
                    const std::lock_guard<std::mutex> hold (monitorLock);
                    job.swap (monitorJob);
                }

                if (! job.has_value())
                    return;

                if (job->previews)
                    writePreviews (job->config, job->layers);

                if (job->tile.has_value())
                    writeTile (job->config, *job->tile, job->serial, job->layers);
            }

            /*  THE MONITOR'S PICTURES (namespace draft 40, the author's "video
                monitor window for the canvases"): every canvas, through the same
                compositor the probe and the tints use, at most 256 by 144 and its
                own shape, its level in it - one read a pixel of what the stores
                already hold, nothing back from the graphics card. A tenth of a
                second apart, and only while a window asks. */
            void writePreviews (const region::ConfigReading& config, const std::vector<region::LayerReading>& layers)
            {
                const auto now = monitorClock.sampleAt (r, steadyNanos());

                if (now < 0)
                    return;

                const auto count = std::min<std::size_t> (config.canvases.size(), region::maxCanvases);

                for (std::size_t n = 0; n < static_cast<std::size_t> (region::maxCanvases); ++n)
                {
                    auto& slot = r.previews[n];

                    if (n >= count)
                    {
                        if (slot.id[0] != 0)
                        {
                            region::beginWrite (slot.seq);
                            region::writeText (slot.id, std::string {});
                            region::endWrite (slot.seq);
                        }

                        continue;
                    }

                    const auto& canvas = config.canvases[n];
                    const auto canvasWidth = static_cast<double> (std::max (1, canvas.width));
                    const auto canvasHeight = static_cast<double> (std::max (1, canvas.height));
                    const auto across = canvasWidth / canvasHeight >= static_cast<double> (region::previewWidth) / region::previewHeight;
                    const auto width = across ? region::previewWidth
                                              : std::max (1, static_cast<int> (std::lround (region::previewHeight * canvasWidth / canvasHeight)));
                    const auto height = across ? std::max (1, static_cast<int> (std::lround (region::previewWidth * canvasHeight / canvasWidth)))
                                               : region::previewHeight;
                    const auto stack = stackOf (layers, canvas.id);
                    const auto level = region::canvasLevelOf (r, canvas.id);

                    previewScratch.resize (static_cast<std::size_t> (3 * width * height));

                    //  A BLUR CUE ON IT (namespace draft 61): the canvas drawn whole, the blur at the preview's size.
                    const auto whole = blurs (stack);

                    if (whole)
                        compositeInto (stack, now, canvasWidth, canvasHeight, width, height, &monitorSampler, monitorWhole);

                    for (int row = 0; row < height; ++row)
                        for (int column = 0; column < width; ++column)
                        {
                            const auto x = ((column + 0.5) / width - 0.5) * canvasWidth;
                            const auto y = (0.5 - (row + 0.5) / height) * canvasHeight;
                            const auto rgb = whole ? colourIn (monitorWhole, column, row, width, level)
                                           : stack.empty() ? 0u
                                                           : scaledColour (colourAt (stack, now, canvasWidth, canvasHeight, x, y, &monitorSampler), level);
                            auto* pixel = previewScratch.data() + 3 * (row * width + column);
                            pixel[0] = static_cast<std::uint8_t> ((rgb >> 16) & 0xffu);
                            pixel[1] = static_cast<std::uint8_t> ((rgb >> 8) & 0xffu);
                            pixel[2] = static_cast<std::uint8_t> (rgb & 0xffu);
                        }

                    region::beginWrite (slot.seq);
                    region::writeText (slot.id, canvas.id);
                    slot.width.store (width, std::memory_order_relaxed);
                    slot.height.store (height, std::memory_order_relaxed);
                    slot.sample.store (now, std::memory_order_relaxed);
                    std::copy (previewScratch.begin(), previewScratch.end(), slot.rgb);
                    region::endWrite (slot.seq);
                }
            }

            std::vector<std::uint8_t> previewScratch;

            //  A canvas drawn whole when a blur cue is on it (61): the monitor's previews, the tile, the probe.
            std::vector<double> wholeScratch;

            /*  THE PICKED CUE ALONE (namespace draft §47, AAH): its canvas's
                shape at most 512 by 288, over black, through the reference
                compositor the previews use - the cue at its own opacity and,
                for a movie, the frame at the second asked, from the tile's own
                movie store. Its point samples are nought, so it is read there. */
            void writeTile (const region::ConfigReading& config, const region::LayerReading& layer, std::uint32_t serial,
                            const std::vector<region::LayerReading>& layers)
            {
                const auto* canvas = canvasIn (config, layer.canvas);
                const auto canvasWidth = static_cast<double> (canvas != nullptr ? std::max (1, canvas->width) : 1920);
                const auto canvasHeight = static_cast<double> (canvas != nullptr ? std::max (1, canvas->height) : 1080);
                const auto across = canvasWidth / canvasHeight >= static_cast<double> (region::tileWidth) / region::tileHeight;
                const auto width = across ? region::tileWidth
                                          : std::max (1, static_cast<int> (std::lround (region::tileHeight * canvasWidth / canvasHeight)));
                const auto height = across ? std::max (1, static_cast<int> (std::lround (region::tileWidth * canvasHeight / canvasWidth)))
                                           : region::tileHeight;
                const std::vector<const region::LayerReading*> alone { &layer };

                tileScratch.resize (static_cast<std::size_t> (3 * width * height));

                /*  A BLUR CUE ALONE IS NOTHING (namespace draft 61, AKN): its
                    tile is its canvas as it is now beneath its layer, and the
                    blur over that. */
                const auto blurTile = layer.source == region::Source::blur;

                if (blurTile)
                {
                    const auto now = monitorClock.sampleAt (r, steadyNanos());
                    std::vector<const region::LayerReading*> beneath;

                    for (const auto* under : stackOf (layers, layer.canvas))
                        if (under->layer < layer.layer)
                            beneath.push_back (under);

                    beneath.push_back (&layer);
                    compositeInto (beneath, std::max<std::int64_t> (now, 0), canvasWidth, canvasHeight, width, height,
                                   &monitorTileSampler, monitorWhole);
                }

                for (int row = 0; row < height; ++row)
                    for (int column = 0; column < width; ++column)
                    {
                        const auto x = ((column + 0.5) / width - 0.5) * canvasWidth;
                        const auto y = (0.5 - (row + 0.5) / height) * canvasHeight;
                        const auto rgb = blurTile ? colourIn (monitorWhole, column, row, width, 1.0)
                                                  : colourAt (alone, 0, canvasWidth, canvasHeight, x, y, &monitorTileSampler);
                        auto* pixel = tileScratch.data() + 3 * (row * width + column);
                        pixel[0] = static_cast<std::uint8_t> ((rgb >> 16) & 0xffu);
                        pixel[1] = static_cast<std::uint8_t> ((rgb >> 8) & 0xffu);
                        pixel[2] = static_cast<std::uint8_t> (rgb & 0xffu);
                    }

                auto& tile = r.tile;
                region::beginWrite (tile.seq);
                tile.serial.store (serial, std::memory_order_relaxed);
                tile.width.store (width, std::memory_order_relaxed);
                tile.height.store (height, std::memory_order_relaxed);
                std::copy (tileScratch.begin(), tileScratch.end(), tile.rgb);
                region::endWrite (tile.seq);
            }

            std::vector<std::uint8_t> tileScratch;
            std::uint32_t tileSerialSeen = 0;
            std::int64_t tileFreshUntil = -1;
            bool tileMovieHeld = false;

            /*  THE TINTS, through the compositor the probe uses, from the
                pictures and frames the stores already hold: each layer alone
                over black, and each canvas whole with its level. */
            void writeTints (const region::ConfigReading& config, const std::vector<region::LayerReading>& layers)
            {
                const auto now = clock.sampleAt (r, steadyNanos());

                if (now < 0)
                    return;

                std::size_t at = 0;

                for (const auto& layer : layers)
                {
                    if (at >= static_cast<std::size_t> (region::maxLayers))
                        break;

                    const auto* canvas = canvasIn (config, layer.canvas);

                    if (canvas == nullptr)
                        continue;

                    const std::vector<const region::LayerReading*> alone { &layer };
                    region::writeTint (r.layerTints[at++], layer.id,
                                       tintOf (alone, now, static_cast<double> (std::max (1, canvas->width)),
                                               static_cast<double> (std::max (1, canvas->height)), &sampler));
                }

                for (; at < static_cast<std::size_t> (region::maxLayers); ++at)
                    if (r.layerTints[at].id[0] != 0)
                        region::writeTint (r.layerTints[at], {}, 0);

                const auto count = std::min<std::size_t> (config.canvases.size(), region::maxCanvases);

                for (std::size_t n = 0; n < static_cast<std::size_t> (region::maxCanvases); ++n)
                {
                    if (n >= count)
                    {
                        if (r.canvasTints[n].id[0] != 0)
                            region::writeTint (r.canvasTints[n], {}, 0);

                        continue;
                    }

                    const auto& canvas = config.canvases[n];
                    region::writeTint (r.canvasTints[n], canvas.id,
                                       scaledColour (tintOf (stackOf (layers, canvas.id), now,
                                                             static_cast<double> (std::max (1, canvas.width)),
                                                             static_cast<double> (std::max (1, canvas.height)), &sampler),
                                                     region::canvasLevelOf (r, canvas.id)));
                }
            }

            /*  THE DISPLAYS, published when they change: at the start, and
                when one is plugged in or taken away. True when they moved. */
            bool followDisplays (bool force)
            {
                auto now = windowed ? listDisplays() : std::vector<DisplayInfo> {};

                const auto same = ! force && now.size() == displays.size()
                                    && std::equal (now.begin(), now.end(), displays.begin(),
                                                   [] (const DisplayInfo& a, const DisplayInfo& b)
                                                   {
                                                       return a.self() == b.self() && a.name == b.name && a.x == b.x
                                                           && a.y == b.y && a.width == b.width && a.height == b.height
                                                           && a.physicalWidth == b.physicalWidth   // a scale changed (§39)
                                                           && a.physicalHeight == b.physicalHeight;
                                                   });

                if (same)
                    return false;

                displays = std::move (now);

                region::beginWrite (r.displaysSeq);
                const auto count = std::min<std::size_t> (displays.size(), region::maxDisplays);

                for (std::size_t n = 0; n < count; ++n)
                {
                    auto& into = r.displays[n];
                    region::writeText (into.name, displays[n].name);
                    region::writeText (into.id, displays[n].id);
                    into.x.store (displays[n].x, std::memory_order_relaxed);
                    into.y.store (displays[n].y, std::memory_order_relaxed);
                    into.width.store (displays[n].width, std::memory_order_relaxed);
                    into.height.store (displays[n].height, std::memory_order_relaxed);
                    into.refreshHz.store (displays[n].refreshHz, std::memory_order_relaxed);
                }

                r.displayCount.store (static_cast<std::uint32_t> (count), std::memory_order_relaxed);
                region::endWrite (r.displaysSeq);
                return true;
            }

            DisplaySeats displaySeats;
            bool seatsRemembered = false;

            /*  EVERY OUTPUT TO ITS DISPLAY, or a sentence why not - and its
                window made again. Rare: the show's outputs changed, or a
                display came or went. */
            void bind (const region::ConfigReading& config)
            {
                //  The render thread lets go of the old surfaces before their windows go.
                if (loop != nullptr)
                    loop->setOutputs ({});

                projectors.clear();
                windows.clear();

                std::vector<ProjectorSpec> specs;
                std::vector<SenderSpec> senders;
                std::vector<CardSpec> cards;

                const auto count = std::min<std::size_t> (config.outputs.size(), region::maxOutputs);

                /*  EACH ON ITS DISPLAY, asked for them all at once and for those
                    put away too, so that what is remembered is what was there. */
                std::vector<DisplaySeats::Wish> wishes;

                for (std::size_t n = 0; n < count; ++n)
                    if (const auto& output = config.outputs[n]; ! output.sends() && ! output.toCard())
                        wishes.push_back ({ output.id, output.display, output.displayId, output.enabled });

                /*  WHAT THE RENDERER BEFORE THIS ONE KNEW, if there was one: started
                    again in the middle of a show, it went by the names, and two
                    projectors of a model whose names had moved changed pictures. */
                if (! std::exchange (seatsRemembered, true))
                    for (const auto& state : r.outputs)
                        displaySeats.remember (region::readText (state.outputId), region::readText (state.display),
                                               region::readText (state.unit), state.unitHow.load (std::memory_order_relaxed));

                const auto seats = windowed ? displaySeats.seat (wishes, displays) : std::vector<DisplaySeats::Seat> (wishes.size());

                for (std::size_t n = 0; n < count; ++n)
                {
                    const auto& output = config.outputs[n];
                    auto& state = r.outputs[n];

                    std::string why;
                    int display = -1;
                    std::string unit;       // its own display, lit or not
                    unsigned how = 0;

                    for (std::size_t w = 0; w < wishes.size(); ++w)
                        if (wishes[w].output == output.id && seats[w].unit.size() < region::nameChars
                              && wishes[w].name.size() < region::nameChars)
                        {
                            unit = seats[w].unit;
                            how = seats[w].how;
                        }

                    /*  A SENDER (§44, YA) needs no display, and is never put
                        away for editing: what it feeds is another program's. */
                    if (output.sends() && output.enabled && loop != nullptr)
                    {
                        senders.push_back ({ output.id, static_cast<int> (n), output.kind, output.sendName, output.frameRate });

                        region::beginWrite (state.seq);
                        region::writeText (state.outputId, output.id);
                        state.bound.store (1u, std::memory_order_relaxed);
                        region::writeText (state.problem, std::string {});
                        region::endWrite (state.seq);
                        continue;
                    }

                    /*  A CARD (§71) needs no display either: the render thread
                        opens it, and says how it is. */
                    if (output.toCard() && output.enabled && loop != nullptr)
                    {
                        CardSpec spec;
                        spec.outputId = output.id;
                        spec.slot = static_cast<int> (n);
                        spec.cardId = output.card;
                        spec.settings.mode = output.videoMode;
                        spec.settings.key = output.key == region::CardKey::external ? card::Keying::external
                                          : output.key == region::CardKey::internal ? card::Keying::internal
                                                                                    : card::Keying::off;
                        spec.settings.tenBit = true;

                        /*  ITS SOUND (APH): the cable's channels the buses take,
                            rounded up to what a card embeds - 2, 8, 16, 32. */
                        spec.soundChannels = output.sound;

                        if (! output.sound.empty())
                        {
                            const auto wanted = static_cast<int> (output.sound.size());
                            spec.settings.audioChannels = wanted <= 2 ? 2 : wanted <= 8 ? 8 : wanted <= 16 ? 16 : 32;
                        }

                        cards.push_back (std::move (spec));

                        region::beginWrite (state.seq);
                        region::writeText (state.outputId, output.id);
                        state.bound.store (0u, std::memory_order_relaxed);
                        region::writeText (state.problem, std::string ("opening the card"));
                        region::endWrite (state.seq);
                        continue;
                    }

                    if (output.sends())
                        why = output.enabled ? "the renderer was asked for OpenGL, which sends nothing" : "switched off";
                    else if (output.toCard())
                        why = output.enabled ? "the renderer was asked for OpenGL, which sends nothing to a card" : "switched off";
                    else if (! output.enabled)
                        why = "switched off";
                    else if (output.hidden)
                        why = "put away while the show is unlocked";
                    else if (! windowed)
                        why = "the renderer has no window (--no-window)";
                    else
                    {
                        for (std::size_t w = 0; w < wishes.size(); ++w)
                            if (wishes[w].output == output.id)
                            {
                                display = seats[w].display;
                                why = seats[w].why;
                            }
                    }

                    region::beginWrite (state.seq);
                    region::writeText (state.outputId, output.id);
                    state.bound.store (display >= 0 ? 1u : 0u, std::memory_order_relaxed);
                    region::writeText (state.problem, why);     // lit too: its display has another name now
                    region::writeText (state.display, output.display);
                    region::writeText (state.unit, unit);
                    state.unitHow.store (how, std::memory_order_relaxed);
                    region::endWrite (state.seq);

                    if (display >= 0)
                    {
                        const auto& on = displays[static_cast<std::size_t> (display)];

                        if (loop != nullptr)
                        {
                            const auto overhang = windowOverhang (on, displays);
                            auto window = std::make_unique<ProjectorWindow> (on, overhang);

                            ProjectorSpec spec;
                            spec.outputId = output.id;
                            spec.slot = static_cast<int> (n);
                            spec.view = window->view;
                            spec.overhang = overhang;
                            spec.refreshHz = static_cast<double> (on.refreshHz);
                            spec.pointX = on.physicalWidth > 0 ? on.physicalX + on.physicalWidth / 2 : on.x + on.width / 2;
                            spec.pointY = on.physicalHeight > 0 ? on.physicalY + on.physicalHeight / 2 : on.y + on.height / 2;
                            specs.push_back (std::move (spec));
                            projectors.push_back (std::move (window));
                        }
                        else
                        {
                            windows.push_back (std::make_unique<OutputWindow> (r, pictures, movies, output.id, static_cast<int> (n),
                                                                               on, windowOverhang (on, displays)));
                        }
                    }
                }

                if (loop != nullptr)
                    loop->setOutputs (std::move (specs), std::move (senders), std::move (cards));

                for (std::size_t n = count; n < static_cast<std::size_t> (region::maxOutputs); ++n)
                {
                    auto& state = r.outputs[n];
                    region::beginWrite (state.seq);
                    region::writeText (state.outputId, std::string {});
                    state.bound.store (0, std::memory_order_relaxed);
                    region::endWrite (state.seq);
                }
            }

            /*  WITH NO WINDOW, WHAT EACH CANVAS WOULD SHOW, at the middle, now -
                through the same compositor the windows are held to. */
            void probe (const region::ConfigReading& config, const std::vector<region::LayerReading>& layers)
            {
                const auto now = clock.sampleAt (r, steadyNanos());

                if (now < 0)
                    return;

                const auto count = std::min<std::size_t> (config.canvases.size(), region::maxCanvases);

                /*  DRAWN FIRST, WRITTEN AFTER: the count is odd only for the
                    stores. A canvas with a blur cue on it is drawn whole, which
                    a Debug build takes many ticks over, and with the drawing
                    inside the write the count was odd nearly all the time - a
                    reader found it even by luck (the Mac farm, 2026-12-04: the
                    blur test red one run in three since October, its reader
                    refused for twenty seconds on end). */
                std::uint32_t colours[region::maxCanvases] {};

                for (std::size_t n = 0; n < count; ++n)
                {
                    const auto& canvas = config.canvases[n];
                    const auto stack = stackOf (layers, canvas.id);
                    const auto canvasWidth = static_cast<double> (std::max (1, canvas.width));
                    const auto canvasHeight = static_cast<double> (std::max (1, canvas.height));
                    const auto level = region::canvasLevelOf (r, canvas.id);

                    /*  A BLUR CUE ON IT (61): the canvas drawn whole, small and
                        odd-sized so one point lies on its middle, and that point read. */
                    if (blurs (stack))
                    {
                        constexpr int across = 129;
                        const auto down = std::max (1, static_cast<int> (std::lround (across * canvasHeight / canvasWidth / 2.0)) * 2 + 1);
                        compositeInto (stack, now, canvasWidth, canvasHeight, across, down, &sampler, wholeScratch);
                        colours[n] = colourIn (wholeScratch, across / 2, down / 2, across, level);
                        continue;
                    }

                    colours[n] = scaledColour (colourAt (stack, now, canvasWidth, canvasHeight, 0.0, 0.0, &sampler), level);
                }

                region::beginWrite (r.probeSeq);

                for (std::size_t n = 0; n < count; ++n)
                    r.probe[n].store (colours[n], std::memory_order_relaxed);

                r.probeSample.store (now, std::memory_order_relaxed);
                region::endWrite (r.probeSeq);
            }

            /*  WHAT IS HELD OF WHAT THE ENGINE NAMED (namespace draft §48), told
                back in its order with the list it answers - written when it
                changed. */
            void answerPrepared()
            {
                std::vector<region::HeldReading> now;
                now.reserve (preparedNow.size());

                for (const auto& item : preparedNow)
                {
                    auto status = item.movie ? movies.statusOf (item.path, item.seconds, item.direction)
                                             : pictures.statusOf (item.path);

                    /*  A STILL IS READY ON THE DEVICE while frames are drawn
                        (AAT): decoded is not enough when a projector would wait
                        on its upload. With no frames drawn - headless, nothing
                        on - decoded is all there is to wait for. */
                    if (! item.movie && status.state == region::HeldState::ready
                          && loop != nullptr && loop->drawing() && ! loop->settledAhead (item.path))
                        status.state = region::HeldState::reading;

                    now.push_back (std::move (status));
                }

                const auto same = heldWritten.size() == now.size()
                                    && std::equal (now.begin(), now.end(), heldWritten.begin(),
                                                   [] (const region::HeldReading& a, const region::HeldReading& b)
                                                   {
                                                       return a.path == b.path && a.state == b.state && a.problem == b.problem;
                                                   });

                if (same && heldAnswered == preparedUnder)
                    return;

                region::writeHeld (r, preparedUnder, now);
                heldWritten = std::move (now);
                heldAnswered = preparedUnder;
            }

            region::Region& r;
            std::int64_t parentPid = 0;
            bool windowed = true;
            std::int64_t ticks = 0;
            std::string boundKey;
            int tintTicks = 0;
            std::uint32_t boundSeq = 0xffffffffu;
            region::ConfigReading goodConfig;       ///< the last read whole (B124)
            LayersReader layersReader;
            region::LayerKeeper tileKept;           ///< and the picked cue's tile
            bool displaysMoved = false;             ///< and no pass has bound since

            //  What the engine named to read ahead, and the answer last written (§48).
            std::vector<Preload> preparedNow;
            std::uint32_t preparedUnder = 0;
            bool preparedRead = false;
            std::vector<region::HeldReading> heldWritten;
            std::uint32_t heldAnswered = 0xffffffffu;

            std::vector<DisplayInfo> displays;
            PictureStore pictures;
            MovieStore movies;
            TextStore texts;
            StoreSampler sampler;

            //  The picked cue's movie, read apart from what plays (§47, AAH), and its words (61).
            MovieStore tileMovies;
            std::vector<std::string> lastWanted;
            std::vector<std::unique_ptr<OutputWindow>> windows;
            std::unique_ptr<RenderLoop> loop;
            std::uint64_t turnsSeen = 0;            // the loop's, at the last beat, and when they last moved (B40)
            std::int64_t turnedAt = 0;
            std::vector<std::unique_ptr<ProjectorWindow>> projectors;
            ClockReader clock;

            /*  THE MONITOR'S OWN (§83): its clock, its samplers and its scratch,
                used on its thread alone - the probe and the tints keep theirs. */
            ClockReader monitorClock;
            StoreSampler monitorSampler { pictures, movies, texts };
            StoreSampler monitorTileSampler { pictures, tileMovies, texts, "tile" };
            std::vector<double> monitorWhole;

            struct MonitorJob
            {
                region::ConfigReading config;
                std::vector<region::LayerReading> layers;
                bool previews = false;
                std::optional<region::LayerReading> tile;
                std::uint32_t serial = 0;
            };

            std::mutex monitorLock;
            std::optional<MonitorJob> monitorJob;

            //  Last, so that it goes first: its thread stopped before what it draws from.
            std::unique_ptr<WakeThread> monitorThread;
        };
    }

    //==============================================================================
    int runVideoRender (const std::vector<std::string>& args)
    {
        const auto regionPath = optionFrom (args, "--region");
        const auto parentPid = static_cast<std::int64_t> (std::atoll (optionFrom (args, "--parent-pid").c_str()));
        const auto windowed = ! hasFlag (args, "--no-window");
        const auto native = optionFrom (args, "--renderer") != "gl";

        if (regionPath.empty())
        {
            std::fprintf (stderr, "wfg video-render: --region=<path> is required\n");
            return 2;
        }

        const juce::File regionFile { juce::String (regionPath) };
        juce::MemoryMappedFile mapping (regionFile, juce::MemoryMappedFile::readWrite, false);

        if (mapping.getData() == nullptr || mapping.getSize() < region::regionBytes())
        {
            std::fprintf (stderr, "wfg video-render: could not map %s\n", regionPath.c_str());
            return 3;
        }

        auto& r = *static_cast<region::Region*> (mapping.getData());

        if (! region::looksValid (r))
        {
            std::fprintf (stderr, "wfg video-render: the region at %s is not laid out as this build expects\n",
                          regionPath.c_str());
            return 3;
        }

        /*  JUCE up for the renderer's whole life, on this thread, which is
            therefore the message thread: where the windows live and where the
            session's passes run. Each window draws on its context's own. */
        juce::ScopedJuceInitialiser_GUI juceForTheRenderer;

        /*  NEVER NAPPED, its timers never coalesced (app/MachinePower.h): to
            the system a renderer with no dock icon looks like nothing anyone
            is using. */
        const wfg::app::LatencyCritical latencyCritical { "Go.dot is showing video" };

       #if JUCE_MAC
        juce::initialiseNSApplication();

        /*  NO DOCK ICON: the outputs are part of Go.dot, not a second
            application somebody could switch to. */
        juce::Process::setDockIconVisible (false);
       #endif

        /*  THE SOUND CARDS EMBED (§71, APJ): the ring the engine's audio
            thread fills, when it handed one; a card carries none without it. */
        std::unique_ptr<juce::MemoryMappedFile> soundMapping;
        audio::cardsound::Region* sound = nullptr;

        if (const auto soundPath = optionFrom (args, "--sound"); ! soundPath.empty())
        {
            soundMapping = std::make_unique<juce::MemoryMappedFile> (juce::File { juce::String (soundPath) },
                                                                     juce::MemoryMappedFile::readWrite, false);

            if (soundMapping->getData() != nullptr && soundMapping->getSize() >= audio::cardsound::regionBytes()
                  && audio::cardsound::looksValid (*static_cast<audio::cardsound::Region*> (soundMapping->getData())))
                sound = static_cast<audio::cardsound::Region*> (soundMapping->getData());
            else
                std::fprintf (stderr, "wfg video-render: the card sound ring at %s could not be read; no card carries sound\n",
                              soundPath.c_str());
        }

        {
            Session session (r, parentPid, windowed, native, sound);
            r.ready.store (1, std::memory_order_release);
            juce::MessageManager::getInstance()->runDispatchLoop();
        }

        return 0;
    }

    bool runVideoRenderIfAsked (int argc, char** argv, int& exitCode)
    {
        if (argc < 2 || std::strcmp (argv[1], videoRenderVerb) != 0)
            return false;

        std::vector<std::string> args;

        for (int i = 2; i < argc; ++i)
            args.emplace_back (argv[i]);

        exitCode = runVideoRender (args);
        return true;
    }
}

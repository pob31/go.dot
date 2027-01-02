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

#include <wfg/engine/audio/MpegLength.h>

#include <algorithm>
#include <optional>

namespace wfg::audio
{
    namespace
    {

        //  What every frame of one sound has in common: the version, the layer and the sample rate, with the sync.
        constexpr std::uint32_t alike = 0xfffe0c00;

        struct Frame
        {
            std::uint32_t kind = 0;
            std::int64_t bytes = 0;
            int samples = 0;
            int sampleRate = 0;
            int channels = 2;
            int tableAt = 0;       ///< where a Xing or Info table is, if this frame is one; nought where it cannot be
        };

        std::optional<Frame> frameFrom (std::uint32_t word)
        {
            const auto version = (word >> 19) & 3;       // 0 is MPEG-2.5, 2 is MPEG-2, 3 is MPEG-1
            const auto layer = 4 - ((word >> 17) & 3);
            const auto bitRate = (word >> 12) & 15;
            const auto rate = (word >> 10) & 3;

            if ((word >> 21) != 0x7ff || version == 1 || layer == 4 || rate == 3 || (word & 3) == 2)
                return {};

            //  Nought is a frame of any size, which JUCE's decoder does not take either.
            if (bitRate == 0 || bitRate == 15)
                return {};

            constexpr int first[3][16] = { { 0, 32, 64, 96, 128, 160, 192, 224, 256, 288, 320, 352, 384, 416, 448, 0 },
                                           { 0, 32, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 384, 0 },
                                           { 0, 32, 40, 48, 56, 64, 80, 96, 112, 128, 160, 192, 224, 256, 320, 0 } };
            constexpr int second[2][16] = { { 0, 32, 48, 56, 64, 80, 96, 112, 128, 144, 160, 176, 192, 224, 256, 0 },
                                            { 0, 8, 16, 24, 32, 40, 48, 56, 64, 80, 96, 112, 128, 144, 160, 0 } };
            constexpr int rates[3] = { 44100, 48000, 32000 };

            const auto low = version != 3;
            const auto bits = 1000 * (low ? second[layer == 1 ? 0 : 1][bitRate] : first[layer - 1][bitRate]);
            const auto padding = static_cast<int> ((word >> 9) & 1);
            const auto mono = ((word >> 6) & 3) == 3;

            Frame frame;
            frame.kind = word & alike;
            frame.sampleRate = rates[rate] / (version == 3 ? 1 : version == 2 ? 2 : 4);
            frame.channels = mono ? 1 : 2;

            if (layer == 1)
            {
                frame.samples = 384;
                frame.bytes = (12 * bits / frame.sampleRate + padding) * 4;
            }
            else
            {
                frame.samples = layer == 3 && low ? 576 : 1152;
                frame.bytes = frame.samples / 8 * bits / frame.sampleRate + padding;
            }

            if (layer == 3)
                frame.tableAt = 4 + (low ? (mono ? 9 : 17) : (mono ? 17 : 32));

            return frame;
        }

        class Walk
        {
        public:
            explicit Walk (juce::InputStream& file)
                : bytes (&file, 1 << 16, false), total (file.getTotalLength())
            {
            }

            MpegLength measure()
            {
                std::int64_t at = 0;
                std::int64_t counted = 0, promised = 0, inFrames = 0;
                std::optional<Frame> first;
                MpegLength length;

                for (;;)
                {
                    auto frame = frameAt (at);

                    //  After another frame its place is proof enough. Found by looking, it has to have another after it.
                    if (! frame || (first && frame->kind != first->kind) || (! first && ! another (at, *frame, 1)))
                    {
                        //  A tag, in front or between two files put together: it says its own size.
                        if (const auto tag = tagAt (at); tag > 0)
                        {
                            length.isLookedFor = length.isLookedFor || (! first && at > 0);
                            at += tag;
                            continue;
                        }

                        /*  To the end of the file: a hole wider than the decoder looks
                            over - a bad copy - is one it stops at, and what lies beyond is
                            counted so that the conversion says it stopped short, and is not
                            taken for the end. And for the first, which is found here and
                            handed to the decoder (C69), two more have to be after it. */
                        const auto next = lookFrom (at, first, first ? 1 : 2);

                        if (next < 0)
                            break;

                        length.isLookedFor = length.isLookedFor || ! first;

                        if (first && inFrames > 0)
                        {
                            //  The frames before it, the one in the front of a table among them, say how large one is here.
                            const auto frames = static_cast<double> (next - at) * static_cast<double> (counted) / static_cast<double> (inFrames);

                            if (length.missing == 0)
                                length.holeAt = counted * first->samples;

                            length.missing += static_cast<std::int64_t> (frames * first->samples);
                        }

                        at = next;
                        frame = frameAt (at);
                    }

                    if (at + frame->bytes > total)
                        break;

                    const auto table = first ? std::optional<std::int64_t> {} : tableIn (at, *frame);

                    if (table.has_value())
                    {
                        promised = *table;
                    }
                    else
                    {
                        ++counted;
                        inFrames += frame->bytes;
                    }

                    if (! first)
                    {
                        first = frame;
                        length.firstFrameAt = at;
                    }

                    at += frame->bytes;
                }

                if (first)
                {
                    length.samples = std::max (counted, promised) * first->samples;
                    length.sampleRate = first->sampleRate;
                    length.channels = first->channels;
                }

                return length;
            }

        private:
            juce::BufferedInputStream bytes;
            const std::int64_t total;

            std::optional<Frame> frameAt (std::int64_t at)
            {
                if (at + 4 > total || ! bytes.setPosition (at))
                    return {};

                return frameFrom (static_cast<std::uint32_t> (bytes.readIntBigEndian()));
            }

            /** Whether so many more like it follow on, or the file ends with one of them. */
            bool another (std::int64_t at, Frame frame, int many)
            {
                const auto kind = frame.kind;

                for (; many > 0; --many)
                {
                    at += frame.bytes;

                    if (at == total)
                        return true;

                    const auto after = frameAt (at);

                    if (! after || after->kind != kind)
                        return false;

                    frame = *after;
                }

                return true;
            }

            //  The next frame that is one, from a byte that begins none. Less than nought where there is none.
            std::int64_t lookFrom (std::int64_t from, const std::optional<Frame>& like, int followed)
            {
                const auto last = total - 4;
                std::uint32_t word = 0;
                bytes.setPosition (from);

                for (auto read = from; read < last + 4; ++read)
                {
                    word = (word << 8) | static_cast<std::uint8_t> (bytes.readByte());
                    const auto at = read - 3;

                    if (at < from)
                        continue;

                    const auto frame = frameFrom (word);

                    if (! frame || (like && frame->kind != like->kind))
                        continue;

                    if (another (at, *frame, followed))
                        return at;

                    bytes.setPosition (read + 1);
                }

                return -1;
            }

            //  How many frames the table says there are, in the frame that is one. Nothing where it is a frame of sound.
            std::optional<std::int64_t> tableIn (std::int64_t at, const Frame& frame)
            {
                if (frame.tableAt == 0 || frame.bytes < frame.tableAt + 8 || ! bytes.setPosition (at + frame.tableAt))
                    return {};

                const auto name = static_cast<std::uint32_t> (bytes.readIntBigEndian());

                if (name != 0x58696e67 && name != 0x496e666f)     // "Xing", "Info"
                    return {};

                if ((bytes.readIntBigEndian() & 1) == 0 || frame.bytes < frame.tableAt + 12)
                    return 0;

                //  More than would fit in the file at the smallest a frame can be is no count of anything.
                const auto frames = static_cast<std::int64_t> (static_cast<std::uint32_t> (bytes.readIntBigEndian()));
                return frames <= total / 24 ? frames : 0;
            }

            /*  The size of the tag that begins here, or nought for none: an ID3v2, which gives
                its own in four times seven bits; the old one of 128 bytes, at the end of a
                file; an APE one's header, whose size leaves itself out. */
            std::int64_t tagAt (std::int64_t at)
            {
                std::uint8_t head[16] {};

                if (at + 16 > total || ! bytes.setPosition (at) || bytes.read (head, 16) != 16)
                    return 0;

                if (head[0] == 'I' && head[1] == 'D' && head[2] == '3' && ((head[6] | head[7] | head[8] | head[9]) & 0x80) == 0)
                    return 10 + ((std::int64_t { head[6] } << 21) | (std::int64_t { head[7] } << 14)
                                  | (std::int64_t { head[8] } << 7) | std::int64_t { head[9] });

                if (head[0] == 'T' && head[1] == 'A' && head[2] == 'G')
                    return 128;

                if (std::equal (head, head + 8, "APETAGEX"))
                    return 32 + (std::int64_t { head[12] } | (std::int64_t { head[13] } << 8)
                                  | (std::int64_t { head[14] } << 16) | (std::int64_t { head[15] } << 24));

                return 0;
            }
        };
    }

    MpegLength mpegLengthOf (juce::InputStream& file)
    {
        return Walk (file).measure();
    }
}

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

#include <wfg/engine/surface/SurfaceBridge.h>
#include <wfg/engine/surface/DcaColour.h>
#include <wfg/engine/surface/DcaKnob.h>

#include <wfg/engine/audio/EqColours.h>
#include <wfg/engine/cue/Runner.h>
#include <wfg/engine/cue/SendRides.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/surface/FaderCurve.h>
#include <wfg/engine/surface/McuCodec.h>
#include <wfg/engine/surface/SendTargets.h>
#include <wfg/engine/surface/SurfacePages.h>
#include <wfg/engine/surface/SurfaceProfile.h>
#include <wfg/engine/tree/DualCue.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/Touches.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <functional>
#include <limits>
#include <map>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace wfg::surface
{
    namespace
    {
        //======================================================================
        //  The numbers of the protocol this file uses, each named once.

        constexpr std::size_t stripsPerBank = 8;

        /*  The node a strip taken for a lane rides (namespace draft §20.9, DJ). */
        constexpr std::string_view laneRideAddress = "/godot/surface/laneRide";

        /*  A FLIPPED FADER'S RIDE (namespace draft §34, UO): the level's at
            `laneRideAddress`, a send's at `/godot/bus/<mix>/laneRide` - or an
            aux's at `/godot/slot/<aux>/laneRide` (§177, SendRides.h). */
        bool isSendLaneRide (std::string_view target)
        {
            const auto ride = cue::sendRideOf (target);
            return ride.has_value() && ride->row == "laneRide";
        }

        bool isLaneRide (std::string_view target)
        {
            return target == laneRideAddress || isSendLaneRide (target);
        }

        /** The lane a ride is: `level`, or the mix's or the aux's identifier. */
        std::string laneKeyOf (std::string_view target)
        {
            if (! isSendLaneRide (target))
                return "level";

            return cue::sendRideOf (target)->key;
        }

        /*  THE KNOB'S RIDE ABOVE A FLIPPED SEND FADER (namespace draft 152,
            BKX): the same mix's `panRide`, beside its `laneRide` - an aux's
            under its slot as its fader's is. */
        std::string panRideOf (std::string_view target)
        {
            const auto ride = cue::sendRideOf (target);
            return ride.has_value() ? cue::sendPanRideAddress (ride->key, ride->aux) : std::string {};
        }

        /*  WHERE A FLIPPED SEND FADER'S NAME IS PUBLISHED: a mix's under its
            bus, an aux's under its slot (§177). */
        std::string laneNameAddressOf (std::string_view target)
        {
            const auto ride = cue::sendRideOf (target);
            return ride.has_value() ? cue::sendRideBase (ride->key, ride->aux) + "name" : std::string {};
        }

        /*  HOW LONG A KNOB HOLDS ITS RIDE AFTER ITS LAST TURN (BKY): half a
            second, a knob having no touch to let go of. */
        constexpr std::int64_t panLetGoTicks = TickClock::rateHz / 2;

        /*  THE DEVICE ID ON A D700'S EVERY SYSEX, whatever the unit says it
            is: both of its banks accept 0x14 (protocol §2.1), and the bank is
            the port a message goes to, never the id inside it - and a Mackie
            Control's, on its master section.

            AN EXTENSION OF A PLAIN MACKIE IS 0x15 (namespace draft §172, BTD,
            mine): a Mackie XT, or an X-Touch Extender in MC mode, answers to
            its own id and lets a scribble strip written to 0x14 go by. So an
            `mcu` surface's lines after its master are sent 0x15 until the
            unit on the port has said what it is, and then what it said. */
        constexpr std::uint8_t deviceId = d700DeviceId;
        constexpr std::uint8_t extenderDeviceId = 0x15;

        constexpr int recNote = 0x00;           // + element: REC, where the strip's fader starts, lit a moment when set
        constexpr int soloNote = 0x08;          // + element: SOLO, the bank locked to the strip
        constexpr int muteNote = 0x10;          // + element: MUTE, the strip's kill, lit a moment when it kills
        constexpr int selectNote = 0x18;        // + element: SELECT, whose LED says the rotaries are aimed at its cue
        constexpr int vpotNote = 0x20;          // + element: the V-Pot - its press, and the D700's colour
        constexpr int sendButtonNote = 0x29;    // Send, lit while its page is up
        constexpr int panButtonNote = 0x2a;     // Pan, lit while a pan or a width page is up (namespace draft §113)
        constexpr int loopButtonNote = 0x56;    // Loop, Mackie's Cycle: lit while the Loop page is up (§113; its light is to confirm at the bench)

        /** The pages laid out one rotary a mix channel: the sends, their pans, their widths (§113). */
        constexpr bool isSendKind (Page page) noexcept
        {
            return page == Page::send || page == Page::pan || page == Page::width;
        }
        constexpr int fxButtonNote = 0x2b;      // FX (Mackie's Plug-In), lit while its page is up
        constexpr int eqButtonNote = 0x2c;      // EQ, lit while its page is up
        constexpr int bankLeftNote = 0x2e;      // BANK left and right: lit where there is a bank to go to, blinking towards a clip waiting (§127)
        constexpr int bankRightNote = 0x2f;
        constexpr int recordButtonNote = 0x5f;  // the transport's Rec: the aimed take records, or lays a layer
        constexpr int masterDialNote = 0x38;    // the D700's master dial: its colour, as its press (McuCodec)
        constexpr int masterDialFader = 8;      // and its turn, as the master fader's pitch bend E8

        constexpr int ringFillMode = 2;         // MCU "wrap" and the D700's channel 3: fill from the left
        constexpr int d700RingSteps = 127;      // a D700 ring's value, 0..127 (control guide §4.3)
        constexpr int mcuRingSteps = 11;        // MCU's ring positions, 0 lighting none

        //  A run's `meter` when nothing has left its track: the tree's word for silence.
        constexpr double meterSilentDb = -120.0;

        /*  WHAT THE CALLBACK THREAD MAY QUEUE BEFORE THE TICK THREAD HAS DRAINED
            IT. Hundreds of messages a tick is a busy surface; this many is a
            tick thread that has stopped, and a callback that went on
            allocating for it would take the machine down with the show. */
        constexpr std::size_t inboxLimit = 8192;

        constexpr std::uint8_t sysexStart = 0xf0;
        constexpr std::uint8_t firstRealTime = 0xf8;   // clock, active sensing: nothing a surface means

        /*  A cue's `velocityFloor` when the tree has none to say - the row's
            own default. Only a media cue has the row, and only a media cue
            has `pressure` either, so this is never what decides a level. */
        constexpr double defaultFloorDb = -40.0;

        /*  Where the tree says which cue the rotaries are aimed at: one for
            every surface, set by `surface.aim` (2026-09-25). */
        const std::string& aimAddress()
        {
            static const std::string address { "/godot/surface/aim" };
            return address;
        }

        /*  And the show's mix channels in output order: a Send page's rotaries. */
        /*  The number the master dial turns, for every surface, set by
            `surface.dial` (2026-09-26); empty when what it named is gone. */
        const std::string& dialAddress()
        {
            static const std::string address { "/godot/surface/dial" };
            return address;
        }

        /*  WHAT A POSITION WITH NO STRIP SAYS on a D700's third row (namespace
            draft §30.5): the field's eight characters exactly. */
        constexpr std::string_view vacantWord = "no strip";

        /*  A space-separated list of identifiers, as the tree publishes one. */
        std::vector<std::string> wordsOf (std::string_view text)
        {
            std::vector<std::string> out;
            std::size_t at = 0;

            while (at < text.size())
            {
                const auto start = text.find_first_not_of (' ', at);

                if (start == std::string_view::npos)
                    break;

                const auto end = text.find (' ', start);
                out.emplace_back (text.substr (start, end == std::string_view::npos ? std::string_view::npos
                                                                                     : end - start));
                at = end == std::string_view::npos ? text.size() : end;
            }

            return out;
        }

        /*  A send's rotary wears its cue's colour; one with none, a plain light. */
        constexpr Rgb neutralLight { 80, 80, 80 };

        /*  A level to a tenth of a decibel as text, digit by digit - what
            `send.create` is handed, so the log reads "-12.5" and not the last
            bit of a double. */
        std::string tenthsText (double decibels)
        {
            const auto tenths = std::llround (decibels * 10.0);
            const auto magnitude = tenths < 0 ? -tenths : tenths;
            return (tenths < 0 ? "-" : "") + std::to_string (magnitude / 10) + "."
                 + std::to_string (magnitude % 10);
        }

        /*  A theme's 0xAARRGGBB as the D700 takes a colour, each eight-bit
            component halved (control guide §4.4) - the EQ's band colours. */
        Rgb rgbOf (std::uint32_t argb, double share) noexcept
        {
            const auto component = [share] (std::uint32_t eight)
            {
                return static_cast<int> (std::lround (static_cast<double> (eight >> 1) * share));
            };

            return Rgb { component ((argb >> 16) & 0xffu), component ((argb >> 8) & 0xffu),
                         component (argb & 0xffu) };
        }

        /*  A colour at a share of its light, as the eye should see it - the
            LEDs' shaping comes after (`forTheLeds`). */
        Rgb dimmed (Rgb colour, double share) noexcept
        {
            const auto scaled = [share] (int component)
            {
                return static_cast<int> (std::lround (static_cast<double> (component) * share));
            };

            return Rgb { scaled (colour.red), scaled (colour.green), scaled (colour.blue) };
        }

        //======================================================================
        const std::string& noText()
        {
            static const std::string none;
            return none;
        }

        /*  THE TREE, READ WITHOUT COPYING. `Node::soleValue` hands a value
            back by copy, which for a string is an allocation; fifty times a
            second over every strip that is a lot of them for nothing. So the
            one value a node holds is read where it lies.

            The address is a `const std::string&` rather than a view, and every
            caller hands in a string that outlives the call: a view made on the
            way in would be a temporary argument to a function returning a
            reference, which is what GCC's -Wdangling-reference looks for. */
        const osc::Value* soleAt (const tree::TreeSnapshot* snapshot, const std::string& address)
        {
            if (snapshot == nullptr || address.empty())
                return nullptr;

            const auto* node = snapshot->find (address);

            if (node == nullptr || node->values.size() != 1)
                return nullptr;

            return &node->values.front();
        }

        const std::string& textAt (const tree::TreeSnapshot* snapshot, const std::string& address)
        {
            const auto* value = soleAt (snapshot, address);
            return value != nullptr && value->isString() ? value->getString() : noText();
        }

        /** The reader `sendTargetsOf` asks for, on one snapshot. */
        auto rowText (const tree::TreeSnapshot* snapshot)
        {
            return [snapshot] (const std::string& address) -> const std::string& { return textAt (snapshot, address); };
        }

        std::optional<double> numberAt (const tree::TreeSnapshot* snapshot, const std::string& address)
        {
            const auto* value = soleAt (snapshot, address);

            if (value == nullptr || ! value->isNumber() || value->isNonFinite())
                return std::nullopt;

            return value->asDouble();
        }

        bool flagAt (const tree::TreeSnapshot* snapshot, const std::string& address)
        {
            const auto* value = soleAt (snapshot, address);
            return value != nullptr && value->isBool() && value->getBool();
        }

        //======================================================================
        Event commandFrom (const std::string& origin, const char* name,
                           std::vector<osc::Value> args = {})
        {
            Event event;
            event.origin = origin;
            event.command = name;
            event.args = std::move (args);
            return event;
        }

        /*  A serial as a client can show it: the printable bytes kept, any
            other one a '?'. Seven bytes that are an identifier and not text,
            so nothing is folded or dropped - a lost byte would be a different
            serial. */
        std::string printable (const std::string& raw)
        {
            std::string out;
            out.reserve (raw.size());

            for (const auto c : raw)
            {
                const auto byte = static_cast<unsigned char> (c);
                out += (byte >= 0x20 && byte <= 0x7e) ? c : '?';
            }

            return out;
        }

        /*  A LEVEL AS A DISPLAY SHOWS IT: one decimal and the unit, "-6.2 dB",
            written digit by digit so no locale can move the point - and at the
            bottom the word rather than the number, "-inf dB", for the reason
            the client's `faderText` gives: -120.0 reads as a very quiet sound,
            and what it means is none. */
        void levelText (double decibels, std::string& out)
        {
            out.clear();

            if (decibels <= faderSilenceDb)
            {
                out.append ("-inf dB");
                return;
            }

            const auto tenths = std::lround (std::clamp (decibels, faderSilenceDb, faderLoudestDb) * 10.0);
            const auto magnitude = tenths < 0 ? -tenths : tenths;

            if (tenths < 0)
                out.push_back ('-');

            std::array<char, 24> digits {};
            const auto written = std::to_chars (digits.data(), digits.data() + digits.size(), magnitude / 10);
            out.append (digits.data(), written.ptr);
            out.push_back ('.');
            out.push_back (static_cast<char> ('0' + static_cast<int> (magnitude % 10)));
            out.append (" dB");
        }

        /*  The cue number a track-number field can show: a whole number from
            one to 127. "12.5" and "4a" are cue numbers and not track numbers,
            so they answer nothing and the strip shows its own. */
        std::optional<int> trackNumberOf (std::string_view number)
        {
            if (number.empty() || number.size() > 3)
                return std::nullopt;

            auto value = 0;

            for (const auto c : number)
            {
                if (c < '0' || c > '9')
                    return std::nullopt;

                value = value * 10 + (c - '0');
            }

            if (value < 1 || value > 127)
                return std::nullopt;

            return value;
        }

        int hexDigit (char c) noexcept
        {
            if (c >= '0' && c <= '9')   return c - '0';
            if (c >= 'a' && c <= 'f')   return c - 'a' + 10;
            if (c >= 'A' && c <= 'F')   return c - 'A' + 10;
            return -1;
        }

        int sevenBitsOf (double unit) noexcept
        {
            return static_cast<int> (std::lround (std::clamp (unit, 0.0, 1.0) * 127.0));
        }
    }

    //==========================================================================
    std::optional<Rgb> colourFromHex (std::string_view text)
    {
        if (text.size() != 7 || text.front() != '#')
            return std::nullopt;

        std::array<int, 3> parts {};

        for (std::size_t part = 0; part < parts.size(); ++part)
        {
            const auto high = hexDigit (text[1 + part * 2]);
            const auto low = hexDigit (text[2 + part * 2]);

            if (high < 0 || low < 0)
                return std::nullopt;

            //  EIGHT BITS HALVED: the D700 takes 0..127 (control guide §4.4).
            parts[part] = (high * 16 + low) >> 1;
        }

        return Rgb { parts[0], parts[1], parts[2] };
    }

    std::optional<Rgb> colourFromTimbre (std::string_view text)
    {
        std::array<double, 3> hsl {};
        std::size_t at = 0;

        for (auto& component : hsl)
        {
            while (at < text.size() && text[at] == ' ')
                ++at;

            const auto start = at;

            while (at < text.size() && text[at] != ' ')
                ++at;

            if (at == start)
                return std::nullopt;

            //  Written by `osc::formatDouble`, so read back by its twin.
            const auto parsed = osc::parseDouble (text.substr (start, at - start));

            if (! parsed.has_value())
                return std::nullopt;

            component = *parsed;
        }

        while (at < text.size() && text[at] == ' ')
            ++at;

        if (at != text.size())
            return std::nullopt;

        /*  THE HUE AND THE SATURATION AS ANALYSED, AND THE LIGHT AT FULL
            (author, 2026-09-23: keep the saturation - it shows how broad the
            spectrum is). The saturation is one minus the spectral flatness, a
            tone vivid and noise pale, and it is what an LED has to carry beside
            the hue. The timbre's lightness is its frequency axis again
            (Timbre.h: 0.15 low to 0.85 high); read as HSL it would make a
            bass bed a dark LED and a high effect a white one, washing the
            saturation out at both ends, so it is not read - except that
            nought is silence, and silence is dark. Brightness is left free for
            what the bench decides to put on it - and since 2026-09-25 that is
            the sound's variation, applied after this by `pulsed` - and a
            ceiling for a house that needs a dark booth.

            So HSV at full value: the chroma is the saturation, the hue's sector
            chooses which component carries it, and the rest is white. */
        const auto hue = std::fmod (std::fmod (hsl[0], 360.0) + 360.0, 360.0) / 60.0;
        const auto saturation = std::clamp (hsl[1], 0.0, 1.0);
        const auto lightness = std::clamp (hsl[2], 0.0, 1.0);

        if (! (lightness > 0.0))
            return Rgb {};

        const auto chroma = saturation;
        const auto second = chroma * (1.0 - std::abs (std::fmod (hue, 2.0) - 1.0));
        const auto lift = 1.0 - chroma;

        auto red = 0.0;
        auto green = 0.0;
        auto blue = 0.0;

        switch (std::clamp (static_cast<int> (hue), 0, 5))
        {
            case 0:  red = chroma;  green = second; break;
            case 1:  red = second;  green = chroma; break;
            case 2:  green = chroma; blue = second; break;
            case 3:  green = second; blue = chroma; break;
            case 4:  red = second;  blue = chroma;  break;
            default: red = chroma;  blue = second;  break;
        }

        return Rgb { sevenBitsOf (red + lift), sevenBitsOf (green + lift), sevenBitsOf (blue + lift) };
    }

    Rgb forTheLeds (Rgb colour) noexcept
    {
        auto red = std::clamp (colour.red, 0, 127) / 127.0;
        auto green = std::clamp (colour.green, 0, 127) / 127.0;
        auto blue = std::clamp (colour.blue, 0, 127) / 127.0;

        /*  THE TOTAL LIGHT HELD: white lights all three channels, and at the
            same brightness gave three times the light of a pure red (author,
            2026-09-25: "The white 'looks' louder"). */
        if (const auto total = red + green + blue; total > ledLightBudget)
        {
            const auto share = ledLightBudget / total;
            red *= share;
            green *= share;
            blue *= share;
        }

        //  Each channel trimmed, then the LEDs' response straightened.
        const auto shaped = [] (double value, double trim)
        {
            return static_cast<int> (std::lround (127.0 * std::pow (std::clamp (value * trim, 0.0, 1.0), ledGamma)));
        };

        return Rgb { shaped (red, ledRedTrim), shaped (green, ledGreenTrim), shaped (blue, ledBlueTrim) };
    }

    Rgb colourLevels (Rgb colour) noexcept
    {
        const auto levelOf = [] (int component) { return std::clamp (component, 0, 127) >> 4; };
        return Rgb { levelOf (colour.red), levelOf (colour.green), levelOf (colour.blue) };
    }

    //==========================================================================
    struct SurfaceBridge::State
    {
        /*  WHAT A STRIP'S FADER ASKED FOR THIS TICK, folded into one write: the
            later position replaces the earlier. A knob's detents are its own
            (namespace draft §50, `knobSteps`). */
        struct Write
        {
            enum class Kind { none, absolute };

            Kind kind = Kind::none;
            double db = 0.0;
        };

        /*  One display field, by the text it was last written FROM - not the
            fitted text, so a long name is compared rather than folded and cut
            again on every tick. */
        struct Row
        {
            bool known = false;
            std::string source;
        };

        struct Strip
        {
            std::string id;

            //  Where the tree says what the strip is doing: fixed by its id.
            std::string targetAt, wordAt, roleAt, cueAt, dcaAt, holderAt, bindingAt;

            //  Addresses that follow what is on the strip, made again only when
            //  that changes - at a handover, or when the show edits the strip.
            std::string cueId, cueNameAt, cueAutoAt, cueShortAt, cueNumberAt, cueColourAt, cuePressureAt,
                        cueFloorAt, cueDurationAt, cueStartAt;
            std::string dcaId, dcaNameAt, dcaShortAt;
            std::string holderId, timbreAt, envelopeAt, meterAt, soloAt, positionAt, tintAt;

            /*  A POOL ON THE STRIP (namespace draft §168): whether the cue on
                it is one - its `mode` - and the member its last press started,
                named beside the pool's own name; that member's name rows, made
                again when another member is the last started. */
            std::string cueModeAt, memberAt, memberId, memberNameAt, memberShortAt, memberAutoAt;

            /*  WHAT SELECT AIMS THE ROTARIES AT (namespace draft §49, ABG): the
                cue for a sound, a movie's locked sound - the half with an EQ,
                sends and inserts - and nothing for any other picture. */
            std::string aimId;

            /*  THE PULSE'S OWN MEMORY (2026-09-25): the slow average of the
                holder's envelope and the brightness being let go, for the run
                they were measured on - a new holder starts again. */
            std::string pulseFor;
            double pulseLevel = 0.0;
            double pulseAverage = 0.0;
            double pulseSpread = 0.0;
            double pulseShown = 0.0;

            /*  THE METER'S (2026-09-25): the loudest the holder sent since the
                last message, the step last sent (-1 for nobody knows), when,
                and the run its peak hold was last cleared for. */
            double meterPeak = meterSilentDb;
            int meterStep = -1;
            std::int64_t meterSentAt = std::numeric_limits<std::int64_t>::min() / 2;
            std::string meterFor;

            //  The hand.
            bool handDown = false;          // the fader's touch sense
            std::string touched;            // the address this surface's node.touch holds for it

            /*  A HAND ON A FLIPPED FADER WHEN THE FADERS FLIPPED BACK
                (2026-10-02, the review of K4, namespace draft §23.15, §34):
                `onLane`, while the hand is down on a strip riding a lane, is
                that lane's node; `deaf` once that target went from under it - a
                double Esc flips the faders back in its own drain, another
                surface's arrow moves the sends along - until the hand lifts.
                Deaf, the fader's positions write nothing: the hand was riding a
                lane, and its next move would otherwise be a write to what the
                strip rides now, at that lane's level. */
            std::string onLane;
            bool deaf = false;
            bool gateDown = false;          // a V-Pot press held on a sampler strip
            int padOrder = 0;               // midiPads: when this pad went down; 0 while it is up
            Write pending;

            //  What the surface was last told, or put there itself.
            int motor = -1;                 // where the fader is, as far as anybody knows; -1 for nobody
            std::int64_t reassertAt = -1;   // when a let-go fader is next sent its level again
            int reassertsLeft = 0;
            bool held = false;              // held by this surface at the last afterTick
            std::array<Row, 3> rows;
            int led = -1;
            int muteLed = -1;                       // the MUTE light as last sent; -1 for nobody knows
            std::int64_t muteLitUntil = -1;         // the tick the kill's flash goes out
            int soloLed = -1;                       // the SOLO light as last sent
            int recLed = -1;                        // the REC light as last sent
            std::int64_t recLitUntil = -1;          // the tick the starting level's flash goes out
            int ring = -1;
            int ringMode = -1;                      // the fill the ring was last sent in: a page changes it
            bool colourKnown = false;
            Rgb colourLevel;
            std::int64_t colourTick = std::numeric_limits<std::int64_t>::min() / 2;

            /*  A PAGE HAS JUST CHANGED UNDER IT (namespace draft §30.5): its
                next colour goes at once, past the rate limit, and only that
                one - the hand that pressed EQ is waiting for it. */
            bool colourPrompt = false;

            /*  ON AN EQ OR SEND PAGE (2026-09-25): what the hand did this tick,
                folded - detents add, a press is a press - and the control under
                this rotary, made when the page, its index or the aim changes. */
            int pageSteps = 0;
            bool pagePress = false;
            int control = -1;                       // which of the page's controls; -1 for none
            std::string controlAt;                  // its row on the aimed cue; on a Send page, empty for no send yet
            std::string switchAt;                   // the switch that takes its band, or its send, out
            std::string busId;                      // a Send page: the mix channel or aux under the rotary
            std::string busNameAt;
            std::string busUnnamed;                 // what its screen says when it has no name
            std::string placementAt;                // a pan or width page: the send's shape, /godot/send/<id>/placement; empty for no send
            std::string onAt;                       // a pan or width page: the send's switch, for the dimming
            std::string paramAt;                    // an FX page: /godot/plugin/<id>/param/<n>/, its name, steps, default
            std::string fxTextAt;                   // an FX page: /godot/fx/<id>/t<n>, the plugin's own words for it

            /*  THE KNOB ABOVE A DCA STRIP (namespace draft §50): what the hand
                did this tick - detents folded, a press is a press - which of
                the two it turns (-1 for where its DCA starts it, ABX; 0 the
                picture's curve, 1 the sound's offset), and until when its
                screen says it found nothing to turn. */
            int knobSteps = 0;
            bool knobPress = false;
            int knobMode = -1;
            std::int64_t knobFlashUntil = -1;

            /*  THE KNOB ABOVE A FLIPPED SEND'S FADER (namespace draft 152):
                what the hand did this tick, the ride it holds - a turn is a
                touch (BKY) - the tick it last turned, so a quiet half second
                lets go, and until when the screen shows the lean it turned to,
                or that there is nothing to turn. */
            int panSteps = 0;
            bool panPress = false;
            std::string panHeld;
            std::int64_t panTurnedAt = -1;
            std::int64_t panShownUntil = -1;

            /*  AN EQ OR DYNAMICS PAGE'S RIDE THIS ROTARY HOLDS while the faders
                are flipped (namespace draft 153): a turn is a touch, and half a
                second quiet, or another page, lets go. */
            std::string pageRideHeld;
            std::int64_t pageRideTurnedAt = -1;

            /*  Nothing of a hand on it is left; what it held is its caller's to say. */
            void letGo()
            {
                gateDown = handDown = deaf = false;
                onLane.clear();
                padOrder = 0;
                touched.clear();
                pending = Write {};
                knobSteps = panSteps = pageSteps = 0;
                knobPress = panPress = pagePress = false;
                panHeld.clear();
                pageRideHeld.clear();
            }
        };

        /*  One port of a surface: a bank of eight. */
        struct Bank
        {
            /*  Empty for a line whose port is not chosen yet (namespace draft
                §172, BTC): its faders count, and nothing is sent there. */
            std::string port;

            /*  And as the show declares it, reached or not (audit 2026-12-27,
                process-5): what the surface is, where `port` is what of it answers. */
            std::string declared;

            /*  This line alone to be painted whole - it is back, or its unit has
                just started - and the tick it was last asked who it is. */
            bool repaint = false;
            std::int64_t askedAt = std::numeric_limits<std::int64_t>::min() / 2;

            /*  THE DEVICE ID ITS SYSEX CARRIES (§172, BTD): what the unit on
                this port answers to - a Mackie Control 0x14, an extension 0x15
                - and what it said it was once it has spoken. */
            std::uint8_t sysexId = deviceId;

            bool numbersKnown = false;
            std::array<int, stripsPerBank> numbers {};

            //  The page buttons' lights on this port, as last sent; -1 for nobody knows.
            int eqLed = -1;
            int sendLed = -1;
            int fxLed = -1;
            int loopLed = -1;
            int panLed = -1;

            //  The transport's Rec, on the first port only - where the transport is (Phase 9c).
            int recLed = -1;

            /*  THE POSITIONS OF THIS BANK THAT HAVE NO STRIP (namespace draft
                §30.5): a D700 has sixteen faders and a show may give it
                twelve strips. What each was last sent, as a strip's caches
                hold it, so it is painted dark once and kept dark - only those
                past the surface's last strip are used. */
            std::array<Strip, stripsPerBank> vacant;
        };

        /*  WHAT A SURFACE'S ROTARIES SHOW (author, 2026-09-25), and where the
            controls of that page live - carried whole through a show edit, as
            the strips are, since every unlocked turn is one. */
        struct Paging
        {
            Page page = Page::show;
            int index = 0;
            int count = 1;
            std::size_t bank = 0;               // where its button was pressed, and where its light answers
            std::string edited;                 // what the page last wrote
            int moves = 0;                      // a hand's page presses and turns, counted (§101)

            /*  WHETHER THE EQ'S AND THE DYNAMICS' REC WERE ARMED when this
                surface last looked (namespace draft 169): the edge is what
                puts their page on the knobs, and takes it off again. */
            bool laneEq = false, laneDyn = false;

            //  What the controls' addresses were made for.
            std::string madeForAim;
            Page madeForPage = Page::show;
            int madeForIndex = -1;
            std::string madeForSends, madeForMixes, madeForFx;

            /*  AN FX PAGE (2026-09-26): which insert is up, as the first
                rotary's third row says it - "Verb 1/3" - its place in the
                chain for its colour, and whether the cue has none in at all. */
            std::string fxTitle;
            int fxInsert = 0;
            bool fxNone = false;

            /*  A LOOP PAGE (Phase 9c): the channel whose take is up, the rows
                every rotary of it reads, and whether the aimed cue has a take
                to show at all. */
            std::string loopChannel, loopInAt, loopOutAt, loopLengthAt, loopStateAt;
            bool loopNone = false;

            //  The aimed cue's rows every rotary of the page reads.
            std::string eqOnAt, dynOnAt, aimShortAt, aimNameAt, aimAutoAt, aimColourAt, aimSendsAt;
        };

        struct Surface
        {
            std::string id;
            std::string origin;             // "surface:" + id, made once
            std::string word;               // the profile as the show spelled it
            std::optional<Profile> profile;
            Topology topology;
            bool enabled = true;
            int channel = 0;
            int firstNote = 36;
            std::vector<int> padNotes;      // midiPads: strip n's note, past the claimed ones (§162)
            std::vector<Bank> banks;
            std::vector<Strip> strips;

            bool connected = false;
            bool repaint = false;           // ask who it is, and paint everything, at the next afterTick
            std::string problem;
            std::string serial;

            std::optional<std::int64_t> lastStop;
            int padCounter = 0;

            Paging paging;

            /*  THE MASTER DIAL (2026-09-26): its detents this tick, folded
                like a rotary's, whether its double click asked for the rest,
                and its light as last sent. */
            int dialSteps = 0;
            bool dialRest = false;

            /*  A D700's dial as a position (`d700DialPerDetent`): where it
                last said it was, -1 for not known, what was left of a detent,
                and whether it is to be sent back to the middle. */
            int dialAt = -1;
            int dialPart = 0;
            bool dialRecentre = false;
            bool dialColourKnown = false;
            Rgb dialColourLevel;
            std::int64_t dialColourTick = std::numeric_limits<std::int64_t>::min() / 2;

            /*  THE FADER BANK ON VIEW (namespace draft §127): which run of
                `faders()` strips the faders show, from nought. What the
                machine is doing, never the show's (PRD §4.10), so it starts
                at the first at every open, and a surface whose shape changes
                starts there again. `rebank` asks the next afterTick to send
                every strip on view whole; `digits` and the arrows' lights are
                what the assignment display and BANK left and right were last
                sent, nothing and -1 for nobody knows. */
            std::size_t view = 0;
            bool rebank = false;
            std::string digits;
            int bankLeftLed = -1;
            int bankRightLed = -1;

            bool isMackie() const noexcept
            {
                return profile == Profile::mcu || profile == Profile::d700;
            }

            //  How many faders the surface has: eight a declared port.
            std::size_t faders() const noexcept
            {
                return banks.size() * stripsPerBank;
            }

            /*  HOW MANY FADER BANKS ITS STRIPS MAKE: a plain Mackie's strips, as
                many at a time as it has faders, the last bank perhaps short. A
                D700 is never banked - its arrows move the standby (§17.17) -
                and nor is a surface without faders. */
            std::size_t bankCount() const noexcept
            {
                if (profile != Profile::mcu || faders() == 0 || strips.size() <= faders())
                    return 1;

                return (strips.size() + faders() - 1) / faders();
            }

            //  The strip under the first fader.
            std::size_t firstShown() const noexcept
            {
                return std::min (view * faders(), strips.size());
            }

            /*  How many rotaries a page has: every strip a declared port
                carries - a D700 with one of its two ports named has eight - of
                the bank on view, which on a short last bank is fewer. */
            int rotaries() const noexcept
            {
                return static_cast<int> (std::min (strips.size() - firstShown(), faders()));
            }
        };

        /*  A port a surface has claimed, and whether what arrives on it is
            heard - which it is while the surface is connected. */
        struct Owned
        {
            std::string port;
            std::size_t surface = 0;
            std::size_t bank = 0;
            bool hears = false;
            bool works = false;             // its port has a device, with rx and tx on
            bool pads = false;              // a midiPads surface's: Learn hears its raw notes (§162)
            std::vector<PadClaim> claims;   // midiPads: what is not the surface's on this port (§162)
        };

        struct Inbound
        {
            std::string port;
            midi::Bytes bytes;
        };

        using Submit = SurfaceBridge::Submit;

        State (midi::MidiSink& sinkToUse, SurfaceTable& tableToUse)
            : sink (sinkToUse), table (tableToUse), pageAskSeen (tableToUse.pageAsked().serial)
        {
            levelScratch.reserve (32);
            labelScratch.reserve (32);
            pageScratch.reserve (32);
            colourScratch.reserve (3);

            //  A sixteen-strip surface painted whole: three rows a strip and two banks' numbers.
            screens.reserve (64);
        }

        //======================================================================
        static Strip stripFor (const std::string& stripId)
        {
            Strip strip;
            strip.id = stripId;

            const auto base = "/godot/slot/" + stripId + "/";
            strip.targetAt = base + "target";
            strip.wordAt = base + "word";
            strip.roleAt = base + "role";
            strip.cueAt = base + "cue";
            strip.dcaAt = base + "dca";
            strip.holderAt = base + "holder";
            strip.bindingAt = base + "binding";
            return strip;
        }

        /*  THE SAME SURFACE, DRAWN THE SAME WAY: whether a new declaration can
            keep what the old one knew about the hardware. */
        static bool sameShape (const Surface& before, const Surface& after)
        {
            if (before.word != after.word || before.enabled != after.enabled
                || before.channel != after.channel || before.firstNote != after.firstNote
                || before.banks.size() != after.banks.size()
                || before.strips.size() != after.strips.size())
                return false;

            for (std::size_t i = 0; i < before.banks.size(); ++i)
                if (before.banks[i].declared != after.banks[i].declared)
                    return false;

            for (std::size_t i = 0; i < before.strips.size(); ++i)
                if (before.strips[i].id != after.strips[i].id)
                    return false;

            return true;
        }

        /*  A surface that has gone - unplugged, switched off, edited out of
            the show - lets go of what its hands held, because it cannot any
            more: a held pad would sound for ever and a touched node stay gated
            against everybody (PRD §3.16). Queued for the next beforeTick. */
        void owe (Surface& box)
        {
            auto touchedAny = false;

            for (auto& strip : box.strips)
            {
                if (strip.gateDown || strip.padOrder > 0)
                    owed.push_back (commandFrom (box.origin, "strip.release",
                                                 { osc::Value::string (strip.id) }));

                //  A flipped EQ or dynamics ride it was turning with them (draft 153; audit 2026-12-02).
                touchedAny = touchedAny || strip.handDown || ! strip.touched.empty() || ! strip.panHeld.empty()
                               || ! strip.pageRideHeld.empty();
                strip.letGo();
            }

            if (touchedAny)
                owed.push_back (commandFrom (box.origin, "node.releaseAll"));
        }

        /*  AND ONE LINE OF IT THAT HAS GONE, the others staying where they were
            (audit 2026-12-27, process-5): what its own hands held, by name - a
            releaseAll would let go of the master's too. */
        void oweLine (Surface& box, std::size_t bank)
        {
            //  A pad is its note's, whichever port it came by: each one held is let go of.
            if (box.profile == Profile::midiPads)
            {
                for (auto& strip : box.strips)
                    if (std::exchange (strip.padOrder, 0) > 0)
                        owed.push_back (commandFrom (box.origin, "strip.release", { osc::Value::string (strip.id) }));

                return;
            }

            for (int element = 0; element < static_cast<int> (stripsPerBank); ++element)
            {
                auto* strip = stripAt (box, bank, element);

                if (strip == nullptr)
                    break;

                if (strip->gateDown)
                    owed.push_back (commandFrom (box.origin, "strip.release", { osc::Value::string (strip->id) }));

                for (const auto* held : { &strip->touched, &strip->panHeld, &strip->pageRideHeld })
                    if (! held->empty())
                        owed.push_back (commandFrom (box.origin, "node.release", { osc::Value::string (*held) }));

                strip->letGo();
            }
        }

        /*  Everything the surface was shown is unknown again, so the next
            afterTick sends all of it. The colour keeps the tick it was last
            written at, so a repaint does not break the rate. */
        static void forgetShown (Strip& strip)
        {
            strip.motor = -1;
            strip.held = false;

            for (auto& row : strip.rows)
                row.known = false;

            strip.led = -1;
            strip.muteLed = -1;
            strip.ring = -1;
            strip.ringMode = -1;
            strip.colourKnown = false;
            strip.meterStep = -1;
            strip.meterFor.clear();
            strip.soloLed = -1;
            strip.recLed = -1;
        }

        /*  A PAGE CHANGED UNDER THE STRIP: its colour may go at once.

            NOTHING IS FORGOTTEN (namespace draft §30.5, RQ; until 2026-10-05 the
            screen, the ring and the colour were, and every one was sent again
            whatever it was). Each cache says what the surface shows whatever
            page drew it - a row by the text it was written from, through the
            same field on every page; a ring by its value and its fill; a
            colour by its levels - so what the new page draws differently is
            sent and what it draws the same is not: a cue's name on the third
            row of every rotary but the first, from one EQ page to the next.
            Never the motor either - a page is the rotaries', and the faders
            stay where they are. */
        static void pageChanged (Strip& strip)
        {
            strip.colourPrompt = true;
        }

        //======================================================================
        //  The EQ and Send pages (author, 2026-09-25).

        /*  The cue the rotaries are aimed at, as the tree last said. */
        /*  THE CUE A PAGE SHOWS (namespace draft 153): the EQ's and the
            dynamics' pages show the cue the faders are flipped to while they
            are - its rides on the rotaries - and every page the aimed cue
            otherwise. */
        std::string pageAim (Page page) const
        {
            if (page == Page::eq || page == Page::dyn)
                if (const auto flipped = std::string (textAt (published.get(), "/godot/surface/lane")); ! flipped.empty())
                    return flipped;

            return aimNow();
        }

        const std::string& aimNow() const
        {
            return textAt (published.get(), aimAddress());
        }

        /*  THE CHANNEL THE AIMED CUE PLAYS THROUGH (Phase 9c), when it is a mic
            cue with one - a media cue has no channel row. Empty otherwise. */
        std::string aimedChannel() const
        {
            const auto& aimed = aimNow();
            return aimed.empty() ? std::string {} : textAt (published.get(), "/godot/cue/" + aimed + "/channel");
        }

        /*  THE FADERS FLIPPED TO A CUE (namespace draft §34), as the tree says:
            whether they are, which lanes are armed, and whether a pass runs.
            Copies, not references - the addresses are temporaries. */
        struct LaneState
        {
            bool flipped = false;
            bool recording = false;
            std::string armed;      // the keys, space-separated, as `laneRec` says
            std::string shown;      // the lane looked at, as `laneShown` says (169, BSS)

            bool isArmed (const std::string& key) const
            {
                return (" " + armed + " ").find (" " + key + " ") != std::string::npos;
            }
        };

        LaneState laneState() const
        {
            const auto* at = published.get();

            LaneState out;
            out.flipped = ! textAt (at, "/godot/surface/lane").empty();
            out.recording = out.flipped && flagAt (at, "/godot/surface/laneRecording");
            out.armed = textAt (at, "/godot/surface/laneRec");
            out.shown = textAt (at, "/godot/surface/laneShown");
            return out;
        }

        /*  WHAT A CLIENT SEES OF THE PAGE: its word, which, how many, and what
            it last wrote - read by the tree's runtime half at every publish. */
        void publishPage (const Surface& box)
        {
            SurfaceTable::Page page;
            page.word = std::string (pageWord (box.paging.page));
            page.index = box.paging.index;
            page.count = box.paging.count;
            page.edited = box.paging.edited;
            page.moves = box.paging.moves;
            table.setPage (box.id, page);
        }

        /*  THE FX PAGES (2026-09-26, the author's decisions): the aimed cue's
            switched-in inserts in chain order - its `fx` row - each as many
            pages of its parameters, in the plugin's own order, as the rotaries
            need; one at least, so an insert whose plugin nobody has catalogued
            still says its name. An insert switched out is not walked: a turn
            must never switch a plugin in. */
        struct FxPage
        {
            std::string fxId, pluginId, name;
            int first = 0;          // the first parameter under the first rotary
            int count = 0;          // how many of the rotaries carry one
            int page = 0;           // which of this insert's pages
            int pages = 1;
            int insert = 0;         // its place among the cue's inserts
        };

        std::vector<FxPage> fxPagesOf (const std::string& aim, int rotaries) const
        {
            std::vector<FxPage> out;

            if (aim.empty() || rotaries <= 0)
                return out;

            const auto* at = published.get();
            auto insert = 0;

            for (const auto& fxId : wordsOf (textAt (at, "/godot/cue/" + aim + "/fx")))
            {
                const auto pluginId = textAt (at, "/godot/fx/" + fxId + "/plugin");
                const auto params = static_cast<int> (numberAt (at, "/godot/plugin/" + pluginId + "/paramCount").value_or (0.0));
                const auto pages = pageCount (params, rotaries);

                for (int page = 0; page < pages; ++page)
                    out.push_back ({ fxId, pluginId, textAt (at, "/godot/fx/" + fxId + "/name"),
                                     page * rotaries, std::clamp (params - page * rotaries, 0, rotaries),
                                     page, pages, insert });

                ++insert;
            }

            return out;
        }

        /*  What an FX page was made from: which inserts, and how many
            parameters each - an insert switched in or out, or a catalogue
            arriving, makes it again. */
        std::string fxKeyOf (const std::vector<FxPage>& pages) const
        {
            std::string key;

            for (const auto& page : pages)
                key += page.fxId + ':' + std::to_string (page.first + page.count) + ' ';

            return key;
        }

        /*  THE CONTROLS UNDER THE ROTARIES, made again when the page, its
            index or the aim changes - and every strip told so, so its colour
            is not kept waiting (`pageChanged`); the next paint sends what the
            new page shows differently. */
        void composePage (Surface& box, const std::string& aim) const
        {
            auto& paging = box.paging;
            const auto* at = published.get();
            const auto base = aim.empty() ? std::string {} : "/godot/cue/" + aim + "/";

            /*  A SEND PAGE IS ALSO MADE AGAIN when the show's mix channels,
                its auxes (§145) or the cue's sends change - a send made by the
                page's own turn, a bus or an aux added - since which send is
                under which rotary moved. */
            const auto sendKind = isSendKind (paging.page);
            const auto targets = sendKind ? sendTargetsOf (rowText (at)) : std::vector<SendTarget> {};
            const auto mixes = sendTargetsKey (targets);
            const auto sends = sendKind && ! base.empty() ? textAt (at, base + "sends") : std::string {};
            auto sendsKey = sends;

            /*  AND A PAN OR WIDTH PAGE WHEN A SEND'S SHAPE MOVES (namespace
                draft §113) - a file replaced by a mono one, a bus widened -
                since which row a rotary turns is the shape's. */
            if (paging.page == Page::pan || paging.page == Page::width)
            {
                std::string shapes;

                for (const auto& sendId : wordsOf (sends))
                    shapes += ":" + textAt (at, "/godot/send/" + sendId + "/placement");

                sendsKey += shapes;
            }

            /*  AND AN FX PAGE when the cue's inserts or their catalogues move;
                and a Loop page when the cue's channel does, or whether it
                records (Phase 9c). */
            const auto fxPages = paging.page == Page::fx ? fxPagesOf (aim, box.rotaries()) : std::vector<FxPage> {};
            auto fxKey = fxKeyOf (fxPages);

            if (paging.page == Page::loop && ! base.empty())
            {
                const auto loopChannel = textAt (at, base + "channel");
                fxKey += "loop:" + loopChannel + ":" + textAt (at, "/godot/slot/" + loopChannel + "/takeSeconds");
            }

            //  And an EQ or dynamics page made again as the faders flip to its cue or back (153).
            const auto riding = (paging.page == Page::eq || paging.page == Page::dyn) && ! aim.empty()
                                  && textAt (at, "/godot/surface/lane") == aim;

            if (riding)
                fxKey += "|riding";

            if (paging.madeForAim == aim && paging.madeForPage == paging.page
                  && paging.madeForIndex == paging.index
                  && paging.madeForMixes == mixes && paging.madeForSends == sendsKey
                  && paging.madeForFx == fxKey)
                return;

            const auto sameControls = paging.madeForAim == aim && paging.madeForPage == paging.page
                                        && paging.madeForIndex == paging.index && paging.madeForFx == fxKey;

            paging.madeForAim = aim;
            paging.madeForPage = paging.page;
            paging.madeForIndex = paging.index;
            paging.madeForMixes = mixes;
            paging.madeForSends = sendsKey;
            paging.madeForFx = fxKey;
            paging.fxTitle.clear();
            paging.fxInsert = 0;
            paging.fxNone = false;
            paging.loopChannel.clear();
            paging.loopInAt.clear();
            paging.loopOutAt.clear();
            paging.loopLengthAt.clear();
            paging.loopStateAt.clear();
            paging.loopNone = false;

            paging.eqOnAt = base.empty() ? std::string {} : base + "eqOn";
            paging.dynOnAt = base.empty() ? std::string {} : base + "dynOn";
            paging.aimShortAt = base.empty() ? std::string {} : base + "shortName";
            paging.aimNameAt = base.empty() ? std::string {} : base + "name";
            paging.aimAutoAt = base.empty() ? std::string {} : base + "autoName";
            paging.aimColourAt = base.empty() ? std::string {} : base + "colour";
            paging.aimSendsAt = base.empty() ? std::string {} : base + "sends";

            for (auto& strip : box.strips)
            {
                strip.control = -1;
                strip.controlAt.clear();
                strip.switchAt.clear();
                strip.busId.clear();
                strip.busNameAt.clear();
                strip.busUnnamed.clear();
                strip.placementAt.clear();
                strip.onAt.clear();
                strip.paramAt.clear();
                strip.fxTextAt.clear();

                /*  A hand's detents stay when only the sends moved under it -
                    the send its own turn made - and the screens are drawn
                    again from what changed. */
                if (! sameControls)
                {
                    strip.pageSteps = 0;
                    strip.pagePress = false;
                }

                pageChanged (strip);
            }

            if (base.empty())
                return;

            const auto rotaries = box.rotaries();

            if (isSendKind (paging.page))
            {
                //  Which of the cue's sends goes into which mix channel or aux.
                std::map<std::string, std::string> sendInto;

                for (const auto& sendId : wordsOf (sends))
                {
                    const auto busAt = "/godot/send/" + sendId + "/bus";
                    sendInto[textAt (at, busAt)] = sendId;
                }

                for (int position = 0; position < rotaries; ++position)
                {
                    const auto index = paging.index * rotaries + position;

                    if (index >= static_cast<int> (targets.size()))
                        break;

                    const auto& target = targets[static_cast<std::size_t> (index)];
                    auto& strip = box.strips[box.firstShown() + static_cast<std::size_t> (position)];
                    strip.control = index;
                    strip.busId = target.id;
                    strip.busNameAt = target.nameAt;
                    strip.busUnnamed = target.unnamed;

                    if (const auto found = sendInto.find (strip.busId); found != sendInto.end())
                    {
                        const auto sendBase = "/godot/send/" + found->second + "/";

                        if (paging.page == Page::send)
                        {
                            strip.controlAt = sendBase + "level";
                            strip.switchAt = sendBase + "on";
                            continue;
                        }

                        /*  A PAN OR WIDTH PAGE (namespace draft §113): the row
                            the send's shape hears - a pan where one channel
                            meets two, a balance where two meet two or one, a
                            width where two meet two - and nothing where the
                            shape has no such row. The press on a width is the
                            swap. */
                        const auto shapeWord = textAt (at, sendBase + "placement");
                        strip.placementAt = sendBase + "placement";
                        strip.onAt = sendBase + "on";

                        if (paging.page == Page::pan)
                        {
                            if (shapeWord == "pan")
                                strip.controlAt = sendBase + "pan";
                            else if (shapeWord == "stereo" || shapeWord == "fold")
                                strip.controlAt = sendBase + "balance";
                        }
                        else if (shapeWord == "stereo")
                        {
                            strip.controlAt = sendBase + "width";
                            strip.switchAt = sendBase + "swap";
                        }
                    }
                }

                return;
            }

            if (paging.page == Page::fx)
            {
                /*  THE INSERT AND THE PARAMETERS UNDER THIS PAGE: the rotaries
                    left to right are the plugin's parameters in its own order,
                    from where this page of it starts. */
                if (fxPages.empty())
                {
                    paging.fxNone = true;
                    return;
                }

                const auto& page = fxPages[static_cast<std::size_t> (std::clamp (paging.index, 0,
                                                                              static_cast<int> (fxPages.size()) - 1))];
                paging.fxInsert = page.insert;
                paging.fxTitle = page.name.empty() ? page.pluginId : page.name;

                if (page.pages > 1)
                    paging.fxTitle += " " + std::to_string (page.page + 1) + "/" + std::to_string (page.pages);

                for (int position = 0; position < page.count && position < rotaries; ++position)
                {
                    const auto parameter = page.first + position;
                    auto& strip = box.strips[box.firstShown() + static_cast<std::size_t> (position)];
                    strip.control = parameter;
                    strip.controlAt = "/godot/fx/" + page.fxId + "/p" + std::to_string (parameter);
                    strip.fxTextAt = "/godot/fx/" + page.fxId + "/t" + std::to_string (parameter);
                    strip.paramAt = "/godot/plugin/" + page.pluginId + "/param/" + std::to_string (parameter) + "/";
                }

                return;
            }

            if (paging.page == Page::loop)
            {
                /*  THE AIMED MIC CUE'S TAKE (Phase 9c, namespace draft §19.7):
                    in, out, the slide of both and the cue's level on the first
                    four rotaries - or "no take" on the first, for a cue whose
                    channel records nothing, which is an answer where a page
                    that stayed shut would be a question. */
                const auto channel = textAt (at, base + "channel");
                const auto slot = "/godot/slot/" + channel + "/";

                if (channel.empty() || ! (numberAt (at, slot + "takeSeconds").value_or (0.0) > 0.0))
                {
                    paging.loopNone = true;
                    return;
                }

                paging.loopChannel = channel;
                paging.loopInAt = slot + "loopIn";
                paging.loopOutAt = slot + "loopOut";
                paging.loopLengthAt = slot + "takeLength";
                paging.loopStateAt = slot + "take";

                for (int position = 0; position < loopControlCount && position < rotaries; ++position)
                {
                    auto& strip = box.strips[box.firstShown() + static_cast<std::size_t> (position)];
                    strip.control = position;
                    strip.controlAt = position == 0 ? paging.loopInAt
                                    : position == 1 ? paging.loopOutAt
                                    : position == 3 ? base + "level"
                                                    : std::string {};
                }

                return;
            }

            //  The EQ's map, or the dynamics' (§141, BIA): the same rotaries, the same presses.
            if (paging.page != Page::eq && paging.page != Page::dyn)
                return;

            /*  By slot, not by control (BSV): the dynamics leave a knob empty
                so the compressor and the gate each have a half. */
            for (int position = 0; position < rotaries; ++position)
            {
                const auto slot = paging.index * rotaries + position;

                if (slot >= knobSlotCount (paging.page))
                    break;

                const auto index = knobControl (paging.page, slot);
                const auto* found = pageControl (paging.page, index);

                if (found == nullptr)
                    continue;

                const auto& control = *found;
                auto& strip = box.strips[box.firstShown() + static_cast<std::size_t> (position)];
                strip.control = index;

                /*  FLIPPED, A NUMBER'S RIDE (153): the value as heard, which a
                    pass records from the first turn; a switch or a shape is
                    turned as written, a lane never holding one. */
                strip.controlAt = riding && cue::isParamLane (control.row) ? cue::paramRideAddress (control.row)
                                                                           : base + std::string (control.row);
                strip.switchAt = base + std::string (control.switchRow);
            }
        }

        /*  How many knobs a kind of page spreads over: the EQ's sixteen, the
            dynamics' sixteen - fourteen and two left empty (BSV) - or one a mix
            channel or aux of the show. */
        int controlsOf (Page page) const
        {
            if (page == Page::eq || page == Page::dyn)
                return knobSlotCount (page);

            if (isSendKind (page))
                return static_cast<int> (sendTargetsOf (rowText (published.get())).size());

            return 0;
        }

        /*  A PAGE SHOWN: which kind, which of them, and the bank whose button
            asked. Anything it had written is forgotten, so a client reading
            `edited` sees only what this page did. */
        /*  `byHand` false is a page the bridge put up itself - an EQ's or a
            dynamics' REC armed (169): not counted as a hand's move, so the
            window's foot is not taken from the waveform where that REC was
            pressed (§101: the last HAND holds the foot). */
        void showPage (Surface& box, Page page, int index, std::size_t bank, bool byHand = true)
        {
            auto& paging = box.paging;
            paging.page = page;
            paging.index = page == Page::show ? 0 : index;
            paging.bank = bank;
            paging.edited.clear();

            if (byHand)
                ++paging.moves;
            paging.count = page == Page::show || page == Page::loop ? 1
                         : page == Page::fx ? std::max (1, static_cast<int> (fxPagesOf (aimNow(), box.rotaries()).size()))
                                            : pageCount (controlsOf (page), box.rotaries());

            composePage (box, page == Page::show ? std::string {} : pageAim (page));
            publishPage (box);
        }

        /*  WHETHER THE AIMED CUE HAS A SEND TWO CHANNELS WIDE INTO TWO (§113):
            the one shape with a width to turn, so the Pan button walks on to
            the widths only when there is one. */
        bool hasStereoSend (const std::string& aim) const
        {
            const auto* at = published.get();

            for (const auto& sendId : wordsOf (textAt (at, "/godot/cue/" + aim + "/sends")))
                if (textAt (at, "/godot/send/" + sendId + "/placement") == "stereo")
                    return true;

            return false;
        }

        /*  EQ OR SEND PRESSED: that kind's first page, or its next, or - after
            its last - the surface's own page again ("revert to normal mode
            once all sends have been displayed"). With nothing aimed at there
            is nothing to show, and the press does nothing. */
        void turnPage (Surface& box, Page kind, std::size_t bank)
        {
            if (pageAim (kind).empty())
                return;

            /*  THE LOOP PAGE IS ONE PAGE (Phase 9c), shown for any aimed cue -
                "no take" on its first rotary is an answer - and Pan again
                leaves it. */
            if (kind == Page::loop)
            {
                showPage (box, box.paging.page == Page::loop ? Page::show : Page::loop, 0, bank);
                return;
            }

            /*  PAN WALKS ITS PAGES, THEN THE WIDTHS (namespace draft §113): the
                pans a page of mix channels at a time, then the widths the same
                way when the aimed cue has a send two channels wide into two -
                a page with nothing to turn is a question - and then the
                surface's own page. */
            if (kind == Page::pan)
            {
                if (controlsOf (kind) == 0)
                    return;

                const auto count = pageCount (controlsOf (kind), box.rotaries());
                const auto page = box.paging.page;

                if (page != Page::pan && page != Page::width)
                    showPage (box, Page::pan, 0, bank);
                else if (box.paging.index + 1 < count)
                    showPage (box, page, box.paging.index + 1, bank);
                else if (page == Page::pan && hasStereoSend (aimNow()))
                    showPage (box, Page::width, 0, bank);
                else
                    showPage (box, Page::show, 0, bank);

                return;
            }

            /*  EQ WALKS ON TO THE DYNAMICS (namespace draft §141, BIA): the EQ's
                pages, then the dynamics' - one on sixteen rotaries, two on eight
                - and then the surface's own page. Neither surface has a button
                to spare, so the stage after the EQ in the chain is the press
                after the EQ's. */
            if (kind == Page::eq)
            {
                const auto page = box.paging.page;
                const auto here = page == Page::eq || page == Page::dyn;
                const auto count = pageCount (controlsOf (page), box.rotaries());

                /*  WITH THE FADERS FLIPPED IT GOES BETWEEN THE TWO AND NOWHERE
                    ELSE (namespace draft 169, BSO; the author, 2026-12-19:
                    "Pressing Eq on the D700 has no effect. It doesn't switch
                    from the Eq to Dyn rotary display"). Watched on his D700,
                    every press did turn the page - from the dynamics to the
                    surface's own page, the pans, and only then to the EQ. The
                    pans have Pan to go to them now (BSN), so after the
                    dynamics' last page comes the EQ's first again. */
                const auto after = laneState().flipped ? Page::eq : Page::show;

                if (! here)
                    showPage (box, Page::eq, 0, bank);
                else if (box.paging.index + 1 < count)
                    showPage (box, page, box.paging.index + 1, bank);
                else if (page == Page::eq)
                    showPage (box, Page::dyn, 0, bank);
                else
                    showPage (box, after, 0, bank);

                return;
            }

            /*  AN FX PAGE IS SHOWN EVEN FOR A CUE WITH NO INSERT IN (2026-09-26)
                - "no FX" on its first rotary is an answer, where a press that
                did nothing would be a question. */
            if (kind == Page::fx)
            {
                const auto count = std::max (1, static_cast<int> (fxPagesOf (aimNow(), box.rotaries()).size()));

                if (box.paging.page != kind)
                    showPage (box, kind, 0, bank);
                else if (box.paging.index + 1 < count)
                    showPage (box, kind, box.paging.index + 1, bank);
                else
                    showPage (box, Page::show, 0, bank);

                return;
            }

            //  A show with no mix channel has no Send page to show.
            if (controlsOf (kind) == 0)
                return;

            const auto count = pageCount (controlsOf (kind), box.rotaries());

            if (box.paging.page != kind)
                showPage (box, kind, 0, bank);
            else if (box.paging.index + 1 < count)
                showPage (box, kind, box.paging.index + 1, bank);
            else
                showPage (box, Page::show, 0, bank);
        }

        /*  ARMING THE EQ OR THE DYNAMICS PUTS THEM ON THE KNOBS (namespace draft
            169; the author, 2026-12-19: "when arming the Eq can the rotaries
            show the Eqs ready for recording the automation? Same if Dyn is
            selected"). Until then the knobs stayed on the sends' pans until a
            hand pressed the surface's EQ button - a second thing to know, on
            another device, before a turn recorded anything. Now the REC that
            arms a family shows its page: the EQ's, or the dynamics' for the
            last of the two armed. A REC switched off while its page is up
            gives the knobs to the other family if that one is armed, else back
            to the surface's own page - the pans; so do the faders flipped
            back. The EQ button still walks EQ, dynamics, own page, by hand. */
        /*  THE PAGE THE WINDOW ASKED FOR (namespace draft 170, BSW), put up once
            on every surface with rotaries that is not on it already - not
            counted as a hand (§101), so it takes no foot. A surface that comes
            later is not given an ask made before it came (§4.9). While the
            faders are flipped the knobs are the automation's, and an ask is
            let go. */
        void followPageAsked()
        {
            const auto& asked = table.pageAsked();

            if (asked.serial == pageAskSeen)
                return;

            pageAskSeen = asked.serial;
            const auto page = pageOfWord (asked.word);

            if (! page.has_value() || laneState().flipped)
                return;

            for (auto& box : surfaces)
                if (box.connected && box.enabled && box.isMackie() && box.rotaries() > 0 && box.paging.page != *page)
                    showPage (box, *page, 0, box.paging.bank, false);
        }

        void followLaneFamilies (Surface& box)
        {
            const auto lane = laneState();
            const auto eq = lane.flipped && lane.isArmed (std::string (cue::eqLaneKey));
            const auto dyn = lane.flipped && lane.isArmed (std::string (cue::dynLaneKey));

            auto& paging = box.paging;
            const auto wasEq = paging.laneEq;
            const auto wasDyn = paging.laneDyn;
            paging.laneEq = eq;
            paging.laneDyn = dyn;

            if (box.rotaries() <= 0)
                return;

            if (eq && ! wasEq)
                showPage (box, Page::eq, 0, paging.bank, false);
            else if (dyn && ! wasDyn)
                showPage (box, Page::dyn, 0, paging.bank, false);
            else if (wasEq && ! eq && paging.page == Page::eq)
                showPage (box, dyn ? Page::dyn : Page::show, 0, paging.bank, false);
            else if (wasDyn && ! dyn && paging.page == Page::dyn)
                showPage (box, eq ? Page::eq : Page::show, 0, paging.bank, false);
        }

        /*  SELECT AIMS THE ROTARIES at the cue on the strip, and a lit one
            lets go (author, 2026-09-25). A strip with no cue - free, or a
            dca strip - has nothing to aim at. */
        /*  WHAT SELECT AIMS AT FOR THE CUE ON A STRIP (namespace draft §49,
            ABG): a picture its locked sound, if it has one - the half with an
            EQ, sends and inserts, by the rule the window's pick uses
            (tree/DualCue); every other cue itself, as before, `surface.aim`
            saying no to a kind with nothing a page could turn. */
        std::string aimOf (const std::string& cueId) const
        {
            const auto* at = published.get();

            if (cueId.empty() || at == nullptr)
                return cueId;

            return textAt (at, "/godot/cue/" + cueId + "/kind") == "video" ? tree::dualCueOf (*at, cueId).sound
                                                                             : cueId;
        }

        void aim (const Surface& box, Strip& strip, const Submit& submit)
        {
            follow (strip);

            /*  ON A FLIPPED STRIP SELECT PICKS THE CURVE LOOKED AT (namespace
                draft 169, BSS; the author, 2026-12-19: "What do all the select
                buttons do in the automation recording mode? ... toggling the
                select buttons affects all the channels. Could they be used to
                switch the display of the automation curve in the foot
                panel?"). Every flipped strip holds the one cue, so its aim was
                the same press on all of them, and their lights went on and
                off together. Now the strip's own lane is the one the waveform
                draws - a mix or aux the cue does not send to yet shows its
                lane empty (§178). PRESSED AGAIN ON A SEND'S STRIP it goes between
                the send's level and its pan, the knob's curve above that fader
                (152); a send that does not lean has no pan curve, which the
                engine says too, and the level's stays. */
            if (const auto& target = textAt (published.get(), strip.targetAt); isLaneRide (target))
            {
                const auto key = laneKeyOf (target);
                const auto again = isSendLaneRide (target) && laneState().shown == key;

                submit (commandFrom (box.origin, "lane.show", { osc::Value::string (again ? key + "/pan" : key) }));
                return;
            }

            //  Asked again at the press, which is rare: a sound locked since the strip took its cue counts.
            strip.aimId = aimOf (strip.cueId);

            //  A picture with no sound has nothing a page could turn (§49, ABG).
            if (strip.aimId.empty())
                return;

            const auto again = strip.aimId == aimNow();
            submit (commandFrom (box.origin, "surface.aim",
                                 { osc::Value::string (again ? std::string {} : strip.aimId) }));
        }

        //======================================================================
        /*  The addresses that depend on what is on the strip, made again when
            that changes. */
        void follow (Strip& strip) const
        {
            const auto* at = published.get();

            const auto under = [] (const std::string& base, const char* leaf)
            {
                return base.empty() ? std::string {} : base + leaf;
            };

            if (const auto& onStrip = textAt (at, strip.cueAt); onStrip != strip.cueId)
            {
                strip.cueId = onStrip;
                const auto base = onStrip.empty() ? std::string {} : "/godot/cue/" + onStrip + "/";
                strip.cueNameAt = under (base, "name");
                strip.cueAutoAt = under (base, "autoName");
                strip.cueShortAt = under (base, "shortName");
                strip.cueNumberAt = under (base, "number");
                strip.cueColourAt = under (base, "colour");
                strip.cuePressureAt = under (base, "pressure");
                strip.cueFloorAt = under (base, "velocityFloor");
                strip.cueDurationAt = under (base, "duration");
                strip.cueStartAt = under (base, "startOffset");
                strip.cueModeAt = under (base, "mode");

                strip.aimId = aimOf (onStrip);
            }

            if (const auto& marked = textAt (at, strip.dcaAt); marked != strip.dcaId)
            {
                strip.dcaId = marked;
                const auto base = marked.empty() ? std::string {} : "/godot/dca/" + marked + "/";
                strip.dcaNameAt = under (base, "name");
                strip.dcaShortAt = under (base, "shortName");

                //  A new DCA starts its knob again, where that DCA starts it (§50, ABX).
                strip.knobMode = -1;
                strip.knobFlashUntil = -1;
            }

            if (const auto& holder = textAt (at, strip.holderAt); holder != strip.holderId)
            {
                strip.holderId = holder;
                strip.timbreAt = holder.empty() ? std::string {} : "/godot/run/" + holder + "/timbre";
                strip.envelopeAt = holder.empty() ? std::string {} : "/godot/run/" + holder + "/envelope";
                strip.meterAt = holder.empty() ? std::string {} : "/godot/run/" + holder + "/meter";
                strip.soloAt = holder.empty() ? std::string {} : "/godot/run/" + holder + "/solo";
                strip.positionAt = holder.empty() ? std::string {} : "/godot/run/" + holder + "/position";
                strip.tintAt = holder.empty() ? std::string {} : "/godot/run/" + holder + "/tint";
                strip.memberAt = holder.empty() ? std::string {} : "/godot/run/" + holder + "/member";
            }

            if (const auto& member = textAt (at, strip.memberAt); member != strip.memberId)
            {
                strip.memberId = member;
                const auto base = member.empty() ? std::string {} : "/godot/cue/" + member + "/";
                strip.memberNameAt = under (base, "name");
                strip.memberShortAt = under (base, "shortName");
                strip.memberAutoAt = under (base, "autoName");
            }
        }

        /*  THE CLIP A POOL'S STRIP LAST STARTED, by name (namespace draft
            §168): its short name, else its name, else what it does - as the
            strip's own name is chosen - or nothing when the cue on the strip is
            no pool, or the pool has not been pressed yet. */
        std::string_view poolMemberName (const Strip& strip) const
        {
            const auto* at = published.get();

            if (strip.memberId.empty() || textAt (at, strip.cueModeAt) != "pool")
                return {};

            if (const auto& shortName = textAt (at, strip.memberShortAt); ! shortName.empty())
                return shortName;

            if (const auto& longName = textAt (at, strip.memberNameAt); ! longName.empty())
                return longName;

            return textAt (at, strip.memberAutoAt);
        }

        const std::string& targetOf (const Strip& strip) const
        {
            return textAt (published.get(), strip.targetAt);
        }

        static Strip* stripAt (Surface& box, std::size_t bank, int element)
        {
            if (element < 0 || element >= static_cast<int> (stripsPerBank))
                return nullptr;

            //  On the bank on view (§127): a fader's message is the strip it shows.
            const auto index = box.firstShown() + bank * stripsPerBank + static_cast<std::size_t> (element);
            return index < box.strips.size() ? &box.strips[index] : nullptr;
        }

        /*  The strip a pad plays: the strips fill the pads, from the first
            note up, past the ones a binding or a trigger has taken (§162). */
        static Strip* padFor (Surface& box, int note)
        {
            const auto found = std::find (box.padNotes.begin(), box.padNotes.end(), note);

            if (found == box.padNotes.end())
                return nullptr;

            const auto index = static_cast<std::size_t> (found - box.padNotes.begin());
            return index < box.strips.size() ? &box.strips[index] : nullptr;
        }

        /*  The pad pressed most recently and still down, which is where a
            channel's pressure goes: channel pressure names no note. */
        static Strip* latestPad (Surface& box)
        {
            Strip* latest = nullptr;

            for (auto& strip : box.strips)
                if (strip.padOrder > 0 && (latest == nullptr || strip.padOrder > latest->padOrder))
                    latest = &strip;

            return latest;
        }

        //======================================================================
        //  Inbound, on the tick thread.

        /*  A HAND STILL DOWN ON A STRIP WHOSE TARGET MOVED UNDER IT - a
            handover while the fader was held - moves its touch with it: the
            node the fader rides now is the one the touch table says this
            surface holds, the old one is given back rather than held for
            ever, and the release, when it comes, lands on the right node. */
        void followTouches (const Submit& submit)
        {
            for (auto& box : surfaces)
            {
                if (! box.connected)
                    continue;

                for (auto& strip : box.strips)
                {
                    /*  A HAND RESTING THROUGH A HANDOVER LETS GO OF THE NODE IT
                        HELD, and holds nothing until it lands again. A touch
                        starts a sampler clip (author, 2026-09-23), so a hand
                        that did not move must not start the clip that has just
                        arrived under it - a member armed again after its clip
                        ended, a bank taken over. The fader stays still under
                        it all the same, since `handDown` holds the motor, and
                        what it moves goes to the new node: a ride with no
                        touch, which starts nothing. */
                    /*  AND A HAND THAT WAS RIDING A LANE GOES DEAF when the
                        faders flip back under it (see `Strip::deaf`): what the
                        strip rides now never hears that hand, which has to
                        lift and land again to move it. Whatever it asked this
                        tick before the target moved is dropped. THE SAME WHERE
                        IT IS ANOTHER LANE THAT CAME (proofread 2026-12-28,
                        06-surfaces 2): the arrows wait for a hand on their own
                        surface, and move the sends of every one. */
                    if (strip.handDown)
                    {
                        const auto& target = targetOf (strip);

                        if (! strip.onLane.empty() && target != strip.onLane)
                        {
                            strip.deaf = true;
                            strip.pending = Write {};
                        }

                        strip.onLane = isLaneRide (target) ? target : std::string {};
                    }

                    if (! strip.handDown || strip.touched.empty() || targetOf (strip) == strip.touched)
                        continue;

                    submit (commandFrom (box.origin, "node.release", { osc::Value::string (strip.touched) }));
                    strip.touched.clear();
                }
            }
        }

        void handle (const Inbound& in, const Submit& submit, std::int64_t tick)
        {
            /*  READ WITHOUT THE LOCK, and safely: the tick thread is the only
                one that writes `owners`, and this is the tick thread. */
            const auto owner = std::find_if (owners.begin(), owners.end(),
                                             [&in] (const Owned& claim) { return claim.port == in.port; });

            if (owner == owners.end() || owner->surface >= surfaces.size())
                return;

            auto& box = surfaces[owner->surface];

            /*  Asked again here, because the declaration may have changed
                between the push and the drain. */
            if (! box.connected || ! box.profile.has_value())
                return;

            switch (*box.profile)
            {
                case Profile::mcu:
                case Profile::d700:
                    if (const auto event = decodeMcu (in.bytes))
                        mackie (box, owner->bank, *event, submit, tick);
                    break;

                case Profile::midiPads:
                    if (const auto event = decodePads (in.bytes))
                        pads (box, *event, submit);
                    break;

                case Profile::virtualPanel:
                    break;
            }
        }

        void mackie (Surface& box, std::size_t bank, const McuEvent& event, const Submit& submit,
                     std::int64_t tick)
        {
            switch (event.kind)
            {
                case McuEvent::Kind::fader:
                    if (auto* strip = stripAt (box, bank, event.strip))
                    {
                        /*  ONLY A HAND WRITES A LEVEL (author, 2026-09-25: "The
                            rec is using the wrong fader curve. Each press
                            lowers the level from where it was recorded"). A
                            position sent while nobody touches the fader is the
                            motor saying where it has got to - the D700 says so
                            on its way up to a start level - and taken as a
                            level it pulled each recalled start down to wherever
                            the motor was: a clip armed at -8.75 dB was written
                            -11.08, and REC kept that. The bridge's own motor
                            reckoning stands. A surface with no touch sense has
                            only hands to send positions, so every one counts. */
                        /*  A DEAF HAND (`Strip::deaf`) is where the fader is,
                            and nothing more, until it lifts. */
                        if (strip->deaf)
                        {
                            strip->motor = event.value;
                            break;
                        }

                        if (box.topology.hasTouch && ! strip->handDown)
                        {
                            /*  BUT STILL WHERE THE FADER IS: a report well away
                                from where it was sent means the surface moved it
                                on its own - a D700 puts a released fader back
                                where the host last put it - and believed, the
                                motor is sent back where the engine says. Close
                                to it is the motor settling, and left alone. */
                            if (strip->motor < 0 || std::abs (event.value - strip->motor) > motorSlack)
                                strip->motor = event.value;

                            break;
                        }

                        /*  A BINDING'S FADER (§162): the hand's place is the
                            binding's, through its curve and range - not a
                            level here. And while Learn listens, the fader a
                            hand moves becomes the listening binding's. */
                        if (textAt (published.get(), strip->roleAt) == "binding")
                        {
                            strip->motor = event.value;

                            if (const auto& binding = textAt (published.get(), strip->bindingAt);
                                ! binding.empty() && hooks.moved)
                                hooks.moved (binding, static_cast<double> (event.value) / static_cast<double> (faderTop));

                            break;
                        }

                        if (const auto learner = hooks.learning ? hooks.learning() : std::string {}; ! learner.empty())
                        {
                            strip->motor = event.value;
                            const auto stripBase = "/godot/slot/" + strip->id + "/";
                            submit (commandFrom (box.origin, "node.setMany",
                                                 { osc::Value::string (stripBase + "role"), osc::Value::string ("binding"),
                                                   osc::Value::string (stripBase + "binding"), osc::Value::string (learner),
                                                   osc::Value::string ("/godot/binding/" + learner + "/source"),
                                                   osc::Value::string ("strip") }));
                            submit (commandFrom (box.origin, "binding.learn", {}));
                            break;
                        }

                        /*  WHERE THE HAND PUT IT is where the fader is: the
                            motor is not sent there again when the engine
                            answers with the same value (the echo, §16.6). */
                        strip->motor = event.value;
                        strip->pending.kind = Write::Kind::absolute;
                        strip->pending.db = dbForFourteenBit (event.value, box.topology.faderLaw);
                    }
                    break;

                case McuEvent::Kind::touch:
                    if (auto* strip = stripAt (box, bank, event.strip))
                        touch (box, *strip, event.down, submit);
                    break;

                /*  ON THE SURFACE'S OWN PAGE A TURN MOVES NOTHING (author,
                    2026-09-25: "The rotaries don't have to move with the
                    faders. It's either or. We'll find other uses for the
                    rotaries."). A strip's level is its fader's.

                    ON AN EQ OR SEND PAGE it turns the control under it - the
                    use the author found the same day. The detents are folded
                    and written once a tick (flushPageWrites).

                    AND ABOVE A DCA STRIP it shapes what the DCA does (namespace
                    draft §50, the author's, 2026-10-09): the picture's curve or
                    the sound's offset of what plays under it (flushKnobWrites). */
                case McuEvent::Kind::encoder:
                    if (auto* strip = stripAt (box, bank, event.strip))
                    {
                        if (box.paging.page != Page::show)
                            strip->pageSteps += event.value;
                        else if (isSendLaneRide (textAt (published.get(), strip->targetAt)))
                            strip->panSteps += event.value;     // a flipped send's lean (152)
                        else if (textAt (published.get(), strip->roleAt) == "dca")
                            strip->knobSteps += event.value;
                    }
                    break;

                case McuEvent::Kind::button:
                    button (box, bank, event, submit, tick);
                    break;

                case McuEvent::Kind::hostConnectionQuery:
                    heardId (box, bank, event.deviceId);
                    identify (box, bank, event.serial);
                    break;

                /*  THE MASTER DIAL - a Mackie's jog wheel - turns the number
                    last clicked or touched in the window (author, 2026-09-26),
                    folded and written once a tick (flushDialWrites). */
                case McuEvent::Kind::jog:
                    box.dialSteps += event.value;
                    break;

                /*  A D700's master dial says where it is, as a master fader
                    would, while the Configurator's "volume encoders act as
                    fader/Pitchbend" is ticked (the bench, 2026-10-08; Asparion,
                    2026-10-09): the steps are its moves. Unticked, it is the
                    jog above. A Mackie's master fader is a fader, and nothing
                    in Go.dot is under it yet. */
                case McuEvent::Kind::masterFader:
                    if (box.profile == Profile::d700)
                        dialMoved (box, event.value);
                    break;

                /*  The master touch: nothing is under it. And no reply to the
                    handshake is ever sent (plan decision 6), so its answers do
                    not come. */
                case McuEvent::Kind::masterTouch:
                case McuEvent::Kind::hostConnectionConfirmation:
                case McuEvent::Kind::hostConnectionError:
                    break;
            }
        }

        /*  THE D700'S DIAL AS A POSITION: its move since it last spoke, in
            detents, the part of one left over kept for the next move. Where it
            was is not known until it speaks, or until it has been sent to the
            middle; a jump is where it is now and turns nothing. Nothing is
            sent to a dial that has not spoken as a fader since the surface was
            painted - unticked, it never does. */
        static void dialMoved (Surface& box, int position)
        {
            const auto moved = position - box.dialAt;

            if (box.dialAt < 0 || std::abs (moved) > d700DialJump)
            {
                box.dialPart = 0;
            }
            else
            {
                box.dialPart += moved;
                const auto detents = box.dialPart / d700DialPerDetent;
                box.dialPart -= detents * d700DialPerDetent;
                box.dialSteps += detents;
            }

            box.dialAt = position;

            constexpr auto quarter = (faderTop + 1) / 4;

            if (position < quarter || position > faderTop + 1 - quarter)
                box.dialRecentre = true;
        }

        void touch (const Surface& box, Strip& strip, bool down, const Submit& submit)
        {
            if (down)
            {
                if (strip.handDown)
                    return;

                strip.handDown = true;

                strip.onLane = isLaneRide (targetOf (strip)) ? targetOf (strip) : std::string {};

                if (const auto& target = targetOf (strip); ! target.empty())
                {
                    submit (commandFrom (box.origin, "node.touch", { osc::Value::string (target) }));
                    strip.touched = target;
                }

                return;
            }

            if (! strip.handDown)
                return;

            strip.handDown = false;
            strip.onLane.clear();
            strip.deaf = false;

            /*  What was TOUCHED is what is released, which is not always the
                target now: a handover may have moved it (followTouches). */
            if (! strip.touched.empty())
            {
                submit (commandFrom (box.origin, "node.release", { osc::Value::string (strip.touched) }));
                strip.touched.clear();
            }
        }

        void button (Surface& box, std::size_t bank, const McuEvent& event, const Submit& submit,
                     std::int64_t tick)
        {
            const auto action = actionFor (*box.profile, event.id);

            /*  FLIPPED, THE ARROWS MOVE THE SENDS ALONG (§179; the author,
                2026-12-21: "For the large shows with too many Mix and Aux
                channels use the arrow keys on the controller to move the
                displayed channels"): the D700's, which move the standby
                otherwise, and a Mackie's bank arrows, which bank its strips
                otherwise - by the strips on view less the level's, which keeps
                its own. A transport's rewind and forward still move the standby. */
            if ((event.id.button == Button::bankLeft || event.id.button == Button::bankRight)
                  && laneState().flipped)
            {
                /*  NEVER UNDER A HAND, as a bank is not (BFN; audit 2026-12-26,
                    B45): a finger resting on a fader went on to the send that
                    came under it, at the level of the one that left. */
                if (event.down && ! handOnView (box))
                {
                    const auto onView = std::min (box.strips.size() - box.firstShown(), box.faders());
                    const auto step = static_cast<std::int32_t> (std::max<std::size_t> (onView, 2) - 1);

                    submit (commandFrom (box.origin, "lane.page",
                                         { osc::Value::int32 (event.id.button == Button::bankRight ? step : -step) }));
                }

                return;
            }

            switch (action)
            {
                case Action::gate:
                    if (auto* strip = stripAt (box, bank, event.id.index))
                    {
                        /*  ON A PAGE THE PRESS IS THE CONTROL'S - a band in or
                            out - and never a clip. A gate held down from the
                            surface's own page is still let go. */
                        if (box.paging.page != Page::show && (event.down || ! strip->gateDown))
                        {
                            strip->pagePress = strip->pagePress || event.down;
                            break;
                        }

                        gate (box, *strip, event.down, submit);
                    }
                    break;

                case Action::aim:
                    if (event.down)
                        if (auto* strip = stripAt (box, bank, event.id.index))
                            aim (box, *strip, submit);
                    break;

                case Action::eqPage:
                    if (event.down)
                        turnPage (box, Page::eq, bank);
                    break;

                case Action::sendPage:
                    /*  WITH THE FADERS FLIPPED, SEND IS THE SAME WAY BACK AS PAN
                        (namespace draft 169, BSR; the author, 2026-12-19:
                        "Aren't pan and sends doing the same now in the
                        automation recording mode? Should we light both up and
                        have similar behaviour when pressing either?"). The
                        surface's own page is the flipped cue's mixer - its
                        sends on the faders, their pans on the knobs above -
                        so it is the Send page and the Pan page at once. */
                    if (event.down && laneState().flipped)
                    {
                        if (box.paging.page != Page::show)
                            showPage (box, Page::show, 0, bank);

                        break;
                    }

                    if (event.down)
                        turnPage (box, Page::send, bank);
                    break;

                case Action::fxPage:
                    if (event.down)
                        turnPage (box, Page::fx, bank);
                    break;

                case Action::loopPage:
                    if (event.down)
                        turnPage (box, Page::loop, bank);
                    break;

                case Action::panPage:
                    /*  WITH THE FADERS FLIPPED, PAN IS THE KNOBS' WAY BACK TO THE
                        PANS (namespace draft 169; the author, 2026-12-19: "Make
                        the Pan button on the surface also exit the Eq or Dyn
                        assignment"). The surface's own page is where the knob
                        above a send's fader rides that send's pan (152), so
                        the press leaves an EQ's or a dynamics' page for it -
                        and does not open the aimed cue's Pan pages, which
                        write the show and record nothing. Its light says the
                        knobs are the pans (`paintPageButtons`). */
                    if (event.down && laneState().flipped)
                    {
                        if (box.paging.page != Page::show)
                            showPage (box, Page::show, 0, bank);

                        break;
                    }

                    if (event.down)
                        turnPage (box, Page::pan, bank);
                    break;

                case Action::leavePage:
                    if (event.down && box.paging.page != Page::show)
                        showPage (box, Page::show, 0, box.paging.bank);
                    break;

                /*  THE KEY OF THE PAGE THAT IS UP, PRESSED AGAIN (a D700's lit
                    assign key says "Track" instead of its own note, see
                    `actionFor`): walked as that key's own press walks it. With
                    the surface on its own page no key of the four is lit by a
                    page - Pan is, while the knobs ride the flipped cue's pans
                    (BSN), and there a second press has nowhere to go. */
                case Action::pageAgain:
                    if (event.down)
                    {
                        const auto page = box.paging.page;

                        /*  FLIPPED, ON THE EQ'S OR THE DYNAMICS' PAGE, THE LIT KEY IS
                            SEND (BSU): EQ is left dark there so that its press
                            is its own note, and Send is the one key lit. */
                        if ((page == Page::eq || page == Page::dyn) && laneState().flipped)
                            showPage (box, Page::show, 0, bank);
                        else if (page == Page::eq || page == Page::dyn)
                            turnPage (box, Page::eq, bank);
                        else if (page == Page::send)
                            turnPage (box, Page::send, bank);
                        else if (page == Page::fx)
                            turnPage (box, Page::fx, bank);
                        else if (page == Page::pan || page == Page::width)
                            turnPage (box, Page::pan, bank);
                    }
                    break;

                case Action::go:
                    if (event.down)
                        submit (commandFrom (box.origin, "go"));
                    break;

                /*  THE DIAL'S CLICK LETS GO, and its double click puts the
                    number back to its rest (author, 2026-09-26). The firmware
                    tells the two apart, so each is one press here. A click on
                    a free dial sends nothing - there is nothing to let go. */
                case Action::dialLetGo:
                    if (event.down && ! textAt (published.get(), dialAddress()).empty())
                        submit (commandFrom (box.origin, "surface.dial",
                                             { osc::Value::string (std::string {}) }));
                    break;

                case Action::dialRest:
                    if (event.down)
                        box.dialRest = true;
                    break;

                case Action::stop:
                    if (event.down)
                    {
                        /*  ESC, AND ESC AGAIN (PRD §4.4): the second STOP inside
                            the window is the immediate level. Each reading is
                            one named command, so the log says which level was
                            reached and a replay reaches the same one. */
                        const auto again = box.lastStop.has_value() && tick >= *box.lastStop
                                             && tick - *box.lastStop <= doubleStopTicks;
                        box.lastStop = tick;
                        submit (commandFrom (box.origin, again ? "run.killAll" : "run.stopAll"));
                    }
                    break;

                case Action::kill:
                    if (event.down)
                        if (auto* strip = stripAt (box, bank, event.id.index))
                            kill (box, *strip, submit, tick);
                    break;

                case Action::solo:
                    if (event.down)
                        if (auto* strip = stripAt (box, bank, event.id.index))
                            solo (box, *strip, submit);
                    break;

                case Action::startLevel:
                    if (event.down)
                        if (auto* strip = stripAt (box, bank, event.id.index))
                            startLevel (box, *strip, submit, tick);
                    break;

                /*  REC PRESSES THE AIMED MIC CUE'S TAKE (Phase 9c, decision
                    CS), on the channel the tree says it plays through: a media
                    cue has no channel row, and a mic cue with none plays
                    through nothing. Whether the press records, loops or lays a
                    layer is the engine's account to decide, and to refuse in
                    words - nothing sounding there, every layer in use. */
                case Action::record:
                case Action::loop:
                    /*  WITH THE FADERS FLIPPED, REC IS THE LANES' (DI, §34):
                        it starts a pass, and stops the one running. The take's
                        Rec comes back when the faders flip back. */
                    if (event.down && action == Action::record)
                        if (const auto lane = laneState(); lane.flipped)
                        {
                            submit (commandFrom (box.origin, lane.recording ? "lane.stop" : "lane.record"));
                            break;
                        }

                    if (event.down)
                        if (const auto channel = aimedChannel(); ! channel.empty())
                            submit (commandFrom (box.origin, action == Action::record ? "take.record" : "take.loop",
                                                 { osc::Value::string (channel) }));
                    break;

                case Action::rewind:
                    if (event.down)
                        submit (commandFrom (box.origin, "standby.previous"));
                    break;

                case Action::forward:
                    if (event.down)
                        submit (commandFrom (box.origin, "standby.next"));
                    break;

                case Action::bankDown:
                case Action::bankUp:
                    if (event.down)
                        moveBank (box, action == Action::bankUp);
                    break;

                case Action::none:
                    break;
            }
        }

        /*  BANK LEFT OR RIGHT (namespace draft §127): the faders show the bank
            before or after, and nothing past the first or the last. NEVER UNDER
            A HAND: with a fader touched or a V-Pot held on the bank on view the
            press does nothing (BFN) - a fader that went on to another strip
            beneath the fingers would write the level it was at to a sound that
            never asked for it. The strips that come into view are sent whole;
            a rotary page stays up, on the rotaries of the bank now shown, at the
            same page when it has as many rotaries as before and its first when
            the bank is a short one. Nothing is a command: the bank is what the
            surface shows, as a page is. */
        static bool handOnView (const Surface& box)
        {
            const auto first = box.firstShown();

            for (std::size_t index = first; index < std::min (first + box.faders(), box.strips.size()); ++index)
                if (const auto& strip = box.strips[index]; strip.handDown || strip.gateDown || ! strip.touched.empty())
                    return true;

            return false;
        }

        void moveBank (Surface& box, bool up)
        {
            const auto count = box.bankCount();

            if (count <= 1 || (up && box.view + 1 >= count) || (! up && box.view == 0))
                return;

            if (handOnView (box))
                return;

            const auto rotariesBefore = box.rotaries();

            box.view = up ? box.view + 1 : box.view - 1;
            box.rebank = true;

            if (box.paging.page != Page::show)
            {
                box.paging.madeForIndex = -1;       // the controls go on the strips now shown
                showPage (box, box.paging.page, box.rotaries() == rotariesBefore ? box.paging.index : 0,
                          box.paging.bank);
            }
        }

        /*  MUTE KILLS, and does not mute (author, 2026-09-25): `run.kill` on
            the run holding the strip - what the cross in the running pane
            sends - while something sounds there. The member is armed on its
            fader again for the next touch, as after any end. A dca strip, a
            free one and a member armed and waiting have nothing to kill. */
        void kill (const Surface& box, Strip& strip, const Submit& submit, std::int64_t tick) const
        {
            const auto* at = published.get();

            if (strip.holderId.empty() || textAt (at, strip.roleAt) == "dca")
                return;

            const auto& word = textAt (at, strip.wordAt);

            if (word != "playing" && word != "held" && word != "stopping" && word != "closing")
                return;

            submit (commandFrom (box.origin, "run.kill", { osc::Value::string (strip.holderId) }));

            //  And the red light says it happened, for `killFlashTicks`.
            strip.muteLitUntil = tick + killFlashTicks;
        }

        /*  SOLO LOCKS THE BANK TO THE STRIP (author, 2026-09-25): `run.solo`
            on the run holding it, as a toggle - the engine says what it came
            to, and lets go of it when the clip stops. A dca strip and a free
            one have nothing to solo. */
        void solo (const Surface& box, const Strip& strip, const Submit& submit) const
        {
            if (strip.holderId.empty() || textAt (published.get(), strip.roleAt) == "dca")
                return;

            submit (commandFrom (box.origin, "run.solo", { osc::Value::string (strip.holderId) }));
        }

        /*  REC SETS WHERE THE FADER STARTS (author, 2026-09-25: "Pressing Rec
            on a sampler fader sets the starting level. Confirm with a LED
            pulse."): the level the strip's fader is at, written as its
            member's `initialLevel`. An edit to the show, so a locked show
            takes none, and then nothing is confirmed. */
        void startLevel (const Surface& box, Strip& strip, const Submit& submit, std::int64_t tick) const
        {
            const auto* at = published.get();

            /*  A FLIPPED FADER'S REC ARMS ITS LANE (2026-10-06, UI, the
                author's: "enable for each level/send independently by pressing
                the fader's Rec button"), or disarms it - before a pass or
                during one (UL). Its cue is the flipped one, no sampler member
                with a starting level to set. */
            if (const auto& target = textAt (at, strip.targetAt); isLaneRide (target))
            {
                const auto key = laneKeyOf (target);

                submit (commandFrom (box.origin, "lane.rec",
                                     { osc::Value::string (key),
                                       osc::Value::boolean (! laneState().isArmed (key)) }));
                return;
            }

            if (strip.cueId.empty() || textAt (at, strip.roleAt) == "dca"
                  || flagAt (at, "/godot/document/locked"))
                return;

            const auto& target = textAt (at, strip.targetAt);
            const auto level = target.empty() ? std::optional<double> {} : numberAt (at, target);

            if (! level.has_value())
                return;

            submit (commandFrom (box.origin, "node.set",
                                 { osc::Value::string ("/godot/cue/" + strip.cueId + "/initialLevel"),
                                   osc::Value::float64 (std::clamp (*level, -120.0, 12.0)) }));

            //  And its light says it happened, for `startLevelFlashTicks`.
            strip.recLitUntil = tick + startLevelFlashTicks;
        }

        /*  THE STRIP'S GATE, the V-Pot press: a hand on a sampler strip, or on
            a dca strip a switch of what its knob turns (namespace draft §50,
            ABK; ACA - it was the DCA back to nought, plan decision 12). */
        void gate (const Surface& box, Strip& strip, bool down, const Submit& submit) const
        {
            if (! down)
            {
                if (strip.gateDown)
                {
                    strip.gateDown = false;
                    submit (commandFrom (box.origin, "strip.release", { osc::Value::string (strip.id) }));
                }

                return;
            }

            /*  A FLIPPED STRIP'S KNOB PRESSED (namespace draft 152, BKY): a
                send's lean back to the centre, and never the strip fired - the
                faders are the cue's mixer while they are flipped. */
            if (const auto& target = textAt (published.get(), strip.targetAt); isLaneRide (target))
            {
                if (isSendLaneRide (target))
                    strip.panPress = true;

                return;
            }

            if (textAt (published.get(), strip.roleAt) == "dca")
            {
                strip.knobPress = true;
                return;
            }

            if (strip.gateDown)
                return;

            strip.gateDown = true;
            submit (commandFrom (box.origin, "strip.press", { osc::Value::string (strip.id) }));
        }

        /*  THE ID A PLAIN MACKIE'S UNIT SAYS IT IS, in its handshake (§172,
            BTD): from then on what its port's SysEx carries. Its screens were
            written to the id guessed before it spoke, which it may have let go
            by, so they are written again. A D700 keeps 0x14 on both banks,
            whatever each reports. */
        static void heardId (Surface& box, std::size_t bank, std::uint8_t said)
        {
            if (box.profile != Profile::mcu || bank >= box.banks.size() || said == 0 || said > 0x7f)
                return;

            auto& line = box.banks[bank];

            if (line.sysexId == said)
                return;

            line.sysexId = said;
            box.repaint = true;
        }

        //  The tick last painted, for what arrives between two.
        std::int64_t tickNow = 0;

        /*  THE SERIAL THE HANDSHAKE CARRIES (plan decision 6: read, never
            answered). The first bank's is the surface's; another bank's is
            kept only until the first bank has spoken. */
        void identify (Surface& box, std::size_t bank, const std::string& raw)
        {
            auto said = printable (raw);

            /*  A UNIT THAT INTRODUCES ITSELF WITHOUT HAVING BEEN ASKED HAS JUST
                STARTED (audit 2026-12-26, B134): behind an interface of its own
                its port never went, so nothing else says it came back blank,
                its faders where they fell. Painted whole - which asks it, so
                its answer to that is not another. Once in ten seconds at the
                most, whatever a unit says.

                WHATEVER ITS SERIAL, AND ITS OWN LINE (audit 2026-12-27,
                process-6): only the first line's was kept to compare with, so an
                extension, which has one of its own, stayed blank. A D700's two
                ports are one unit. */
            if (box.profile != Profile::virtualPanel && bank < box.banks.size() && ! said.empty()
                  && tickNow - box.banks[bank].askedAt >= 500)
            {
                if (box.profile == Profile::d700)
                    box.repaint = true;
                else
                    box.banks[bank].repaint = true;
            }

            if (said.empty() || said == box.serial || (bank != 0 && ! box.serial.empty()))
                return;

            box.serial = std::move (said);

            SurfaceTable::Status status;
            status.connected = box.connected;
            status.problem = box.problem;
            status.serial = box.serial;
            tableMoved = table.set (box.id, status) || tableMoved;
        }

        void pads (Surface& box, const PadEvent& event, const Submit& submit)
        {
            if (box.channel != 0 && event.channel != box.channel)
                return;

            switch (event.kind)
            {
                case PadEvent::Kind::noteOn:
                case PadEvent::Kind::noteOff:
                {
                    auto* strip = padFor (box, event.note);

                    if (strip == nullptr)
                        break;

                    /*  A NOTE-ON OF VELOCITY NOUGHT IS A RELEASE, as a note-off
                        is: the codec reports what the wire said, and this is
                        where it is read (McuCodec.h). */
                    if (event.kind == PadEvent::Kind::noteOn && event.value > 0)
                    {
                        strip->padOrder = ++box.padCounter;
                        submit (commandFrom (box.origin, "strip.press",
                                             { osc::Value::string (strip->id),
                                               osc::Value::int32 (event.value) }));
                    }
                    else if (strip->padOrder > 0)
                    {
                        strip->padOrder = 0;
                        submit (commandFrom (box.origin, "strip.release", { osc::Value::string (strip->id) }));
                    }

                    break;
                }

                case PadEvent::Kind::polyPressure:
                    if (auto* strip = padFor (box, event.note); strip != nullptr && strip->padOrder > 0)
                        press (*strip, event.value);
                    break;

                case PadEvent::Kind::channelPressure:
                    if (auto* strip = latestPad (box))
                        press (*strip, event.value);
                    break;
            }
        }

        /*  PRESSURE RIDES THE TRIM A FADER WOULD (decision AA): on velocity's
            line, through the Runner's own `levelForByte`, only while the pad is
            down and only when the member asks for it. A pressure of nought is
            ignored (plan decision 15) - most pads fall to it the instant the
            hit is over, and reading that as "to the floor" would make every
            hit a blip. */
        void press (Strip& strip, int amount)
        {
            if (amount <= 0)
                return;

            follow (strip);

            const auto* at = published.get();

            if (strip.cueId.empty() || ! flagAt (at, strip.cuePressureAt) || targetOf (strip).empty())
                return;

            const auto floorDb = numberAt (at, strip.cueFloorAt).value_or (defaultFloorDb);

            strip.pending.kind = Write::Kind::absolute;
            strip.pending.db = cue::Runner::levelForByte (amount, floorDb);
        }

        /*  THE TICK'S WRITES, one per strip, after every touch of the tick. */
        void flushWrites (const Submit& submit)
        {
            const auto* at = published.get();

            for (auto& box : surfaces)
                for (auto& strip : box.strips)
                {
                    if (strip.pending.kind == Write::Kind::none)
                        continue;

                    const auto asked = std::exchange (strip.pending, Write {});
                    const auto& target = textAt (at, strip.targetAt);

                    //  A strip riding nothing writes nothing.
                    if (target.empty())
                        continue;

                    submit (commandFrom (box.origin, "node.set",
                                         { osc::Value::string (target), osc::Value::float64 (asked.db) }));
                }
        }

        /*  THE TICK'S PAGE WRITES, one per rotary that moved or was pressed:
            the control under it turned by its law from what the tree last
            said, or switched. A turn against an end writes nothing. Every
            write is a `node.set` on the aimed cue's row - an edit to the show,
            one undo step per control per hand, which a locked show refuses. */
        void flushPageWrites (const Submit& submit, std::int64_t tick)
        {
            for (auto& box : surfaces)
            {
                const auto aimed = pageAim (box.paging.page);

                /*  THE RIDES A ROTARY HOLDS, let go after half a second without a
                    turn, or when its page no longer turns them (153). */
                for (auto& strip : box.strips)
                    if (! strip.pageRideHeld.empty()
                          && (tick - strip.pageRideTurnedAt > panLetGoTicks || strip.controlAt != strip.pageRideHeld
                                || box.paging.page == Page::show))
                    {
                        submit (commandFrom (box.origin, "node.release", { osc::Value::string (strip.pageRideHeld) }));
                        strip.pageRideHeld.clear();
                    }

                if (box.paging.page == Page::show || aimed.empty())
                {
                    for (auto& strip : box.strips)
                    {
                        strip.pageSteps = 0;
                        strip.pagePress = false;
                    }

                    continue;
                }

                composePage (box, aimed);
                const auto before = box.paging.edited;
                auto moved = false;

                for (auto& strip : box.strips)
                {
                    const auto steps = std::exchange (strip.pageSteps, 0);
                    const auto pressed = std::exchange (strip.pagePress, false);

                    if ((steps == 0 && ! pressed) || strip.control < 0)
                        continue;

                    moved = true;

                    /*  A RIDE IS TOUCHED BEFORE IT IS TURNED (153), as a knob's on
                        a flipped send: the touch is what latches a lane. */
                    if ((box.paging.page == Page::eq || box.paging.page == Page::dyn)
                          && ! cue::paramOfRideRow (std::string_view (strip.controlAt).substr (
                                   std::min (strip.controlAt.size(), std::string_view ("/godot/surface/").size()))).empty())
                    {
                        if (strip.pageRideHeld != strip.controlAt)
                        {
                            submit (commandFrom (box.origin, "node.touch", { osc::Value::string (strip.controlAt) }));
                            strip.pageRideHeld = strip.controlAt;
                        }

                        strip.pageRideTurnedAt = tick;
                    }

                    if (box.paging.page == Page::eq || box.paging.page == Page::dyn)
                        eqWrite (box, strip, steps, pressed, submit);
                    else if (box.paging.page == Page::send)
                        sendWrite (box, strip, steps, pressed, submit);
                    else if (box.paging.page == Page::fx)
                        fxWrite (box, strip, steps, pressed, submit);
                    else if (box.paging.page == Page::loop)
                        loopWrite (box, strip, steps, pressed, submit);
                    else if (box.paging.page == Page::pan || box.paging.page == Page::width)
                        placeWrite (box, strip, steps, pressed, submit);
                }

                /*  A HAND ON THE PAGE, counted whatever it wrote, so the window
                    takes its foot back for the surface that moved last - the
                    same rotary turned again included (namespace draft §101). */
                if (moved)
                    ++box.paging.moves;

                if (moved || box.paging.edited != before)
                    publishPage (box);
            }
        }

        /*  THE TICK'S DIAL WRITE, one per surface whose dial moved or was
            double-clicked: the number turned by its row's law from what the
            tree last said (`dialTurned`), or put back to its rest. A
            `node.set` like a rotary's, with the surface's origin, so a turn is
            one undo step per hand, and under the lock the row's own door
            decides - an EQ band or a send rides live, anything else is
            refused as it would be from the window. */
        void flushDialWrites (const Submit& submit)
        {
            const auto& dial = table.dial();
            const auto* at = published.get();

            for (auto& box : surfaces)
            {
                const auto steps = std::exchange (box.dialSteps, 0);
                const auto rest = std::exchange (box.dialRest, false);

                if ((steps == 0 && ! rest) || dial.address.empty())
                    continue;

                //  The tree empties the dial when what it named is gone.
                if (textAt (at, dialAddress()) != dial.address)
                    continue;

                const auto current = numberAt (at, dial.address);

                if (! current.has_value())
                    continue;

                auto next = *current;

                if (rest && dial.hasRest)
                    next = dial.rest;

                if (steps != 0)
                {
                    DialRange range;
                    range.integer = dial.integer;
                    range.hasMinimum = dial.hasMinimum;
                    range.minimum = dial.minimum;
                    range.hasMaximum = dial.hasMaximum;
                    range.maximum = dial.maximum;
                    range.unit = dial.unit;
                    next = dialTurned (range, next, steps, box.topology.faderLaw);
                }

                //  Turned against an end, or double-clicked at its rest, it is where it was.
                if (std::abs (next - *current) < 1.0e-9)
                    continue;

                submit (commandFrom (box.origin, "node.set",
                                     { osc::Value::string (dial.address),
                                       dial.integer ? osc::Value::int32 (static_cast<std::int32_t> (std::lround (next)))
                                                    : osc::Value::float64 (next) }));
            }
        }

        /*  WHAT THE KNOB ABOVE A DCA STRIP TURNS NOW (namespace draft §50,
            ABX): where a press left it, else where its DCA starts it - the
            picture's curve when pictures are assigned to it. */
        KnobMode knobModeOf (const Strip& strip)
        {
            if (strip.knobMode >= 0)
                return strip.knobMode == 0 ? KnobMode::curve : KnobMode::offset;

            const auto& contents = dcaContentsNow();
            const auto found = contents.find (strip.dcaId);
            return found != contents.end() ? knobStartMode (found->second) : KnobMode::offset;
        }

        const std::vector<DcaMark>& marksUnder (const std::string& dcaId)
        {
            static const std::vector<DcaMark> none;
            const auto& all = dcaMarksNow();
            const auto found = all.find (dcaId);
            return found != all.end() ? found->second : none;
        }

        /*  THE KNOBS OF A FLIPPED SEND'S STRIP (namespace draft 152, BKV-BKY):
            a send's lean, on the D700's knobs and a Mackie's V-pots alike. A
            turn moves the knob's ride two hundredths a detent (BCI) from where
            it reads - the lean as heard - and the first one TOUCHES it, which
            latches the lane in a pass whose mix's REC is armed (BKT); half a
            second with no turn lets go, the lean held (DH). A press sends the
            lean to the centre. A mix the cue does not send to, or a send with
            no lean, has no ride: the screen says so for a second, and nothing
            is written. */
        void flushPanRides (const Submit& submit, std::int64_t tick)
        {
            const auto* at = published.get();

            for (auto& box : surfaces)
                for (auto& strip : box.strips)
                {
                    const auto steps = std::exchange (strip.panSteps, 0);
                    const auto pressed = std::exchange (strip.panPress, false);
                    const auto& target = textAt (at, strip.targetAt);
                    const auto address = isSendLaneRide (target) ? panRideOf (target) : std::string {};

                    const auto letGo = [&]
                    {
                        if (strip.panHeld.empty())
                            return;

                        submit (commandFrom (box.origin, "node.release", { osc::Value::string (strip.panHeld) }));
                        strip.panHeld.clear();
                    };

                    //  Flipped back, or onto another lane: what the knob held is let go.
                    if (strip.panHeld != address)
                        letGo();

                    if (address.empty() || (steps == 0 && ! pressed))
                    {
                        if (! strip.panHeld.empty() && tick - strip.panTurnedAt > panLetGoTicks)
                            letGo();

                        continue;
                    }

                    const auto current = numberAt (at, address);

                    if (! current.has_value())
                    {
                        strip.panShownUntil = tick + knobFlashTicks;
                        continue;
                    }

                    auto next = *current;

                    if (pressed)
                        next = 0.0;

                    if (steps != 0)
                        next = turned (Law::pan, next, steps, placeLeanMin, placeLeanMax, box.topology.faderLaw);

                    if (strip.panHeld.empty())
                    {
                        submit (commandFrom (box.origin, "node.touch", { osc::Value::string (address) }));
                        strip.panHeld = address;
                    }

                    strip.panTurnedAt = tick;
                    strip.panShownUntil = tick + knobFlashTicks;

                    if (std::abs (next - *current) > 1.0e-9)
                        submit (commandFrom (box.origin, "node.set",
                                             { osc::Value::string (address), osc::Value::float64 (next) }));
                }
        }

        /*  THE TICK'S KNOB WRITES (namespace draft §50, ABK, ABP): a press
            switches what the knob turns; a turn moves the value shown - the
            nearest mark of the run that started last - by its detents and
            writes it to every mark under the DCA the mode moves, and moves
            every output and canvas the DCA rides by the same detents (§109,
            BBM), as ONE `node.setMany` from the surface's own origin. So a
            second of turning is one undo step (§30.11), and under the lock it
            rides live (ABQ). Nothing on a page, nothing while the faders are
            flipped to lanes, and nothing written with nothing to move - the
            screen says so for a second. */
        void flushKnobWrites (const Submit& submit, std::int64_t tick)
        {
            const auto flipped = laneState().flipped;

            for (auto& box : surfaces)
                for (auto& strip : box.strips)
                {
                    const auto steps = std::exchange (strip.knobSteps, 0);
                    const auto pressed = std::exchange (strip.knobPress, false);

                    if ((steps == 0 && ! pressed) || box.paging.page != Page::show || flipped
                          || strip.dcaId.empty() || textAt (published.get(), strip.roleAt) != "dca")
                        continue;

                    auto mode = knobModeOf (strip);

                    if (pressed)
                    {
                        mode = mode == KnobMode::curve ? KnobMode::offset : KnobMode::curve;
                        strip.knobMode = mode == KnobMode::curve ? 0 : 1;
                    }

                    const auto& marks = marksUnder (strip.dcaId);
                    const auto reading = knobReading (marks, mode);

                    if (! reading.any)
                    {
                        strip.knobFlashUntil = tick + knobFlashTicks;
                        continue;
                    }

                    if (steps == 0)
                        continue;

                    const auto writes = knobWrites (marks, mode, steps);

                    if (writes.empty())
                        continue;

                    std::vector<osc::Value> args;
                    args.reserve (writes.size() * 2);

                    for (const auto& [address, text] : writes)
                    {
                        args.push_back (osc::Value::string (address));
                        args.push_back (osc::Value::string (text));
                    }

                    submit (commandFrom (box.origin, "node.setMany", std::move (args)));
                }
        }

        /*  WHAT THE KNOB SHOWS NOW (namespace draft §50, ABZ): its words and
            its ring while something plays under the DCA; its words alone for a
            second after a press or a turn that found nothing to move; and with
            neither, nothing - the strip says what it said before. */
        struct KnobShown
        {
            bool words = false;
            bool ring = false;
            KnobMode mode = KnobMode::offset;
            KnobReading reading;
        };

        KnobShown knobShown (const Strip& strip, std::int64_t tick)
        {
            KnobShown out;

            if (strip.dcaId.empty())
                return out;

            out.mode = knobModeOf (strip);
            const auto& marks = marksUnder (strip.dcaId);

            if (! marks.empty())
            {
                out.reading = knobReading (marks, out.mode);
                out.words = true;
                out.ring = out.reading.any;
            }
            else if (tick < strip.knobFlashUntil)
            {
                out.words = true;
            }

            return out;
        }

        /*  A ROTARY OF THE EQ PAGE OR THE DYNAMICS' (§141, BIA): a turn by its
            law, a press its switch or its choice of two. Under the lock both
            ride live (BIE). */
        void eqWrite (Surface& box, const Strip& strip, int steps, bool pressed, const Submit& submit) const
        {
            const auto* at = published.get();
            const auto* found = pageControl (box.paging.page, strip.control);

            if (found == nullptr)
                return;

            const auto& control = *found;

            const auto write = [&] (const std::string& address, osc::Value value)
            {
                submit (commandFrom (box.origin, "node.set",
                                     { osc::Value::string (address), std::move (value) }));
                box.paging.edited = address;
            };

            if (pressed)
            {
                if (control.press == Press::toggleSwitch && soleAt (at, strip.switchAt) != nullptr)
                    write (strip.switchAt, osc::Value::boolean (! flagAt (at, strip.switchAt)));
                else if (control.press == Press::toggleShape && soleAt (at, strip.controlAt) != nullptr)
                    write (strip.controlAt,
                           osc::Value::string (std::string (pressedShape (textAt (at, strip.controlAt),
                                                                          control.shelf))));
            }

            if (steps == 0)
                return;

            if (control.law == Law::shape)
            {
                const auto& shape = textAt (at, strip.controlAt);
                const auto next = turnedShape (shape, steps, control.shelf);

                if (soleAt (at, strip.controlAt) != nullptr && next != shape)
                    write (strip.controlAt, osc::Value::string (std::string (next)));

                return;
            }

            const auto current = numberAt (at, strip.controlAt);

            if (! current.has_value())
                return;

            const auto next = turned (control.law, *current, steps, control.minimum, control.maximum,
                                      box.topology.faderLaw);

            //  Turned against an end, the value is where it was.
            if (std::abs (next - *current) < 1.0e-9)
                return;

            write (strip.controlAt, osc::Value::float64 (next));
        }

        /*  A SEND'S ROTARY: a turn is its level along the fader's law, a press
            its switch. A mix channel the cue does not send to yet is made one
            by the hand - `send.create` at the level a turn up from silence
            reaches, or at nought for a press, the row's default - and under
            the lock that send rides live (the author, 2026-09-25). A turn
            down from nothing makes nothing. */
        void sendWrite (Surface& box, const Strip& strip, int steps, bool pressed, const Submit& submit) const
        {
            const auto* at = published.get();

            if (strip.controlAt.empty())
            {
                if (! pressed && steps <= 0)
                    return;

                const auto level = pressed ? 0.0
                                           : turned (Law::level, faderSilenceDb, steps, faderSilenceDb,
                                                     faderLoudestDb, box.topology.faderLaw);

                submit (commandFrom (box.origin, "send.create",
                                     { osc::Value::string (box.paging.madeForAim),
                                       osc::Value::string (strip.busId),
                                       osc::Value::string (std::string {}),
                                       osc::Value::string (tenthsText (level)) }));
                box.paging.edited = box.paging.aimSendsAt;
                return;
            }

            const auto write = [&] (const std::string& address, osc::Value value)
            {
                submit (commandFrom (box.origin, "node.set",
                                     { osc::Value::string (address), std::move (value) }));
                box.paging.edited = address;
            };

            if (pressed && soleAt (at, strip.switchAt) != nullptr)
                write (strip.switchAt, osc::Value::boolean (! flagAt (at, strip.switchAt)));

            if (steps == 0)
                return;

            const auto current = numberAt (at, strip.controlAt);

            if (! current.has_value())
                return;

            const auto next = turned (Law::level, *current, steps, faderSilenceDb, faderLoudestDb,
                                      box.topology.faderLaw);

            if (std::abs (next - *current) < 1.0e-9)
                return;

            write (strip.controlAt, osc::Value::float64 (next));
        }

        /*  A SEND'S PLACE ON A ROTARY (namespace draft §113): a pan or a
            balance turned two hundredths a detent and pressed back to the
            centre; a width turned the same and pressed to swap the sides. A
            mix the cue does not send to, or a shape with no such row, turns
            nothing - the Send page is where a send is made. Under the lock
            the rows ride live, as a send's level does. */
        void placeWrite (Surface& box, const Strip& strip, int steps, bool pressed, const Submit& submit) const
        {
            const auto* at = published.get();

            if (strip.controlAt.empty())
                return;

            const auto write = [&] (const std::string& address, osc::Value value)
            {
                submit (commandFrom (box.origin, "node.set",
                                     { osc::Value::string (address), std::move (value) }));
                box.paging.edited = address;
            };

            const auto onWidth = box.paging.page == Page::width;
            const auto current = numberAt (at, strip.controlAt);

            if (pressed)
            {
                if (onWidth)
                {
                    if (soleAt (at, strip.switchAt) != nullptr)
                        write (strip.switchAt, osc::Value::boolean (! flagAt (at, strip.switchAt)));
                }
                else if (current.has_value() && std::abs (*current) > 1.0e-9)
                {
                    write (strip.controlAt, osc::Value::float64 (0.0));
                }
            }

            if (steps == 0 || ! current.has_value())
                return;

            const auto next = onWidth
                                ? turned (Law::stereoWidth, *current, steps, placeWidthMin, placeWidthMax, box.topology.faderLaw)
                                : turned (Law::pan, *current, steps, placeLeanMin, placeLeanMax, box.topology.faderLaw);

            if (std::abs (next - *current) < 1.0e-9)
                return;

            write (strip.controlAt, osc::Value::float64 (next));
        }

        /*  A PLUGIN PARAMETER'S ROTARY (2026-09-26, the author's decisions): a
            turn moves it along its travel - a step a detent for a stepped one -
            and a press puts it back where the set entry's preset leaves it,
            the catalogue's `default`. Normalised 0..1, as the insert's p<n>
            takes it, and one write a rotary a tick. */
        void fxWrite (Surface& box, const Strip& strip, int steps, bool pressed, const Submit& submit) const
        {
            const auto* at = published.get();
            const auto current = numberAt (at, strip.controlAt);

            if (! current.has_value())
                return;

            auto next = *current;

            if (pressed)
                next = std::clamp (numberAt (at, strip.paramAt + "default").value_or (next), 0.0, 1.0);

            if (steps != 0)
                next = turnedParameter (next, steps,
                                        static_cast<int> (numberAt (at, strip.paramAt + "steps").value_or (0.0)));

            //  Turned against an end, or pressed at its rest, it is where it was.
            if (std::abs (next - *current) < 1.0e-9)
                return;

            submit (commandFrom (box.origin, "node.set",
                                 { osc::Value::string (strip.controlAt), osc::Value::float64 (next) }));
            box.paging.edited = strip.controlAt;
        }

        /*  A LOOP PAGE'S ROTARY (Phase 9c, namespace draft §19.7): a point
            turned by the loop law (`loopPointTurned`) and written through the
            take's door, which keeps it in the take and two crossfades from
            the other; the slide moving both by the same amount, held within
            the take so the length is kept - the point moving away from the
            other written first, so the door never sees the loop shorter than
            it is; the level along the fader. A press puts a point at its end
            of the take and the level at nought. */
        void loopWrite (Surface& box, const Strip& strip, int steps, bool pressed, const Submit& submit) const
        {
            const auto* at = published.get();
            const auto& paging = box.paging;

            const auto write = [&box, &submit] (const std::string& address, double value)
            {
                submit (commandFrom (box.origin, "node.set",
                                     { osc::Value::string (address), osc::Value::float64 (value) }));
                box.paging.edited = address;
            };

            const auto toMillisecond = [] (double seconds) { return std::round (seconds * 1000.0) / 1000.0; };

            const auto in = numberAt (at, paging.loopInAt).value_or (0.0);
            const auto out = numberAt (at, paging.loopOutAt).value_or (0.0);
            const auto length = numberAt (at, paging.loopLengthAt).value_or (0.0);

            switch (static_cast<LoopControl> (strip.control))
            {
                case LoopControl::in:
                {
                    const auto next = pressed ? 0.0 : loopPointTurned (in, steps);

                    if (std::abs (next - in) >= 1.0e-9)
                        write (paging.loopInAt, next);

                    break;
                }

                case LoopControl::out:
                {
                    const auto next = pressed ? length : loopPointTurned (out, steps);

                    if (std::abs (next - out) >= 1.0e-9)
                        write (paging.loopOutAt, next);

                    break;
                }

                case LoopControl::slide:
                {
                    if (steps == 0)
                        break;

                    const auto by = std::clamp (loopPointTurned (in, steps) - in, -in, std::max (0.0, length - out));

                    if (std::abs (by) < 1.0e-9)
                        break;

                    const auto first = by > 0.0 ? paging.loopOutAt : paging.loopInAt;
                    const auto second = by > 0.0 ? paging.loopInAt : paging.loopOutAt;

                    write (first, toMillisecond ((by > 0.0 ? out : in) + by));
                    write (second, toMillisecond ((by > 0.0 ? in : out) + by));
                    break;
                }

                case LoopControl::level:
                {
                    const auto current = numberAt (at, strip.controlAt);

                    if (! current.has_value())
                        break;

                    const auto next = pressed ? 0.0
                                              : turned (Law::level, *current, steps, faderSilenceDb, faderLoudestDb,
                                                        box.topology.faderLaw);

                    if (std::abs (next - *current) >= 1.0e-9)
                        write (strip.controlAt, next);

                    break;
                }
            }
        }

        //======================================================================
        //  Outbound, on the tick thread.

        /*  EVERY SEND COMES THROUGH HERE, and every SysEx is asked whether it
            is one of the six the D700 is known to survive before it leaves. A
            refusal is a programming error: counted, never sent. */
        void send (const std::string& port, const midi::Bytes& bytes)
        {
            //  A line with no port yet is sent nothing (§172, BTC).
            if (bytes.empty() || port.empty())
                return;

            if (bytes.front() == sysexStart)
            {
                if (! isSafeSysEx (bytes))
                {
                    refused.fetch_add (1, std::memory_order_relaxed);
                    return;
                }

                if (holdingScreens)
                {
                    screens.push_back ({ &port, bytes });
                    return;
                }
            }

            sink.send (port, bytes);
        }

        /*  The same for bytes made for this send alone - a display row, the
            track numbers - which a held screen keeps without a copy. */
        void send (const std::string& port, midi::Bytes&& bytes)
        {
            if (port.empty())
                return;

            if (holdingScreens && ! bytes.empty() && bytes.front() == sysexStart && isSafeSysEx (bytes))
            {
                screens.push_back ({ &port, std::move (bytes) });
                return;
            }

            send (port, static_cast<const midi::Bytes&> (bytes));
        }

        /*  THE SCREENS GO LAST (namespace draft §30.5). Every SysEx a paint
            makes - the D700's rows and track numbers, an MCU's scribble strip
            - is held while the paint runs and sent after everything else it
            made: one thread sends to both ports, and on Windows a SysEx holds
            it about a third of a millisecond a byte (§12.11), so a page
            change's forty-eight rows ahead of the lights kept the hand
            waiting some three hundred milliseconds for the rings, and half
            that for the light of the key it pressed. Held in the order made,
            each on the port it was made for - a bank's port, which outlives
            the paint. */
        void holdScreens() noexcept
        {
            holdingScreens = true;
        }

        void releaseScreens()
        {
            holdingScreens = false;

            for (const auto& held : screens)
                sink.send (*held.first, held.second);

            screens.clear();
        }

        /*  THREE MESSAGES, BLUE LAST, each its own send: a sink hands a port
            one message at a time, and `d700Colour` answers all three in one. */
        void sendColour (const std::string& port, int note, Rgb colour)
        {
            const auto three = d700Colour (note, colour.red, colour.green, colour.blue);

            if (three.size() != 9)
                return;

            for (std::size_t start = 0; start < three.size(); start += 3)
            {
                colourScratch.assign (three.begin() + static_cast<std::ptrdiff_t> (start),
                                      three.begin() + static_cast<std::ptrdiff_t> (start + 3));
                send (port, colourScratch);
            }
        }

        /*  A MOTOR NEVER CROSSES ITS WHOLE TRAVEL IN ONE MESSAGE, and is never
            clamped short of either end (control guide §4.1): each tick it moves
            at most `motorStepPerTick` towards where it should be.

            Where nobody knows where the fader is - a surface just connected,
            the firmware having left it anywhere - the first move stops a step
            short of either end, so that whatever the distance, the fader is not
            driven into its stop at full speed; the next tick takes it the rest
            of the way. */
        void moveMotor (const std::string& port, int element, Strip& strip, int desired, bool letGo)
        {
            if (strip.motor < 0)
            {
                const auto first = std::clamp (desired, motorStepPerTick, faderTop - motorStepPerTick);
                send (port, faderPosition (element, first));
                strip.motor = first;
                return;
            }

            /*  THE ECHO: the fader is already there - often because the hand
                put it there and this is the engine agreeing. The one exception
                is the tick the hand lets go, when the value is sent once
                whatever it is, so the fader ends up agreeing with the engine
                (the touch table's own rule, PRD §3.16 amended). */
            if (desired == strip.motor && ! letGo)
                return;

            const auto next = strip.motor
                            + std::clamp (desired - strip.motor, -motorStepPerTick, motorStepPerTick);

            send (port, faderPosition (element, next));
            strip.motor = next;
        }

        /*  HOW FAR THE STRIP'S CLIP HAS GOT, in `steps`: its position through
            the span it plays - from its start offset to the end of its file,
            the running pane's bar - while it sounds, and nought otherwise. A
            dca strip and a free one hold no clip. */
        int progressOf (const Strip& strip, std::string_view word, int steps) const
        {
            const auto sounding = word == "playing" || word == "held" || word == "stopping" || word == "closing";

            if (! sounding || strip.cueId.empty())
                return 0;

            const auto* at = published.get();
            const auto position = numberAt (at, strip.positionAt);
            const auto length = numberAt (at, strip.cueDurationAt);
            const auto from = numberAt (at, strip.cueStartAt).value_or (0.0);

            if (! position.has_value() || ! length.has_value() || ! (*length > from))
                return 0;

            const auto through = std::clamp ((*position - from) / (*length - from), 0.0, 1.0);
            return static_cast<int> (std::lround (through * static_cast<double> (steps)));
        }

        /*  A FLASH AS THE LIGHT IS SENT: blinked here, a quarter of a second
            each way (`blinkHalfTicks`), since the D700 lights a flash
            steadily. Every other state goes as it is. */
        static Led blinked (Led wanted, std::int64_t tick) noexcept
        {
            if (wanted != Led::flash)
                return wanted;

            return (tick / blinkHalfTicks) % 2 == 0 ? Led::on : Led::off;
        }

        /*  THE FLASH OF A LANE'S REC THAT IS NOT ARMED (namespace draft 169):
            lit a quarter of a second in every second - mostly dark, so it is
            never taken for the steady light of an armed one. */
        static Led unarmedFlash (std::int64_t tick) noexcept
        {
            return tick % unarmedPeriodTicks < unarmedLitTicks ? Led::on : Led::off;
        }

        /*  WHAT A FLIPPED STRIP'S SCREEN SAYS OF ITS LANE (namespace draft 169;
            the author, 2026-12-18: "can the displays of the controler show
            ARMED/unarmed?"). The tree's words are `lane`, `rec`, `recording`
            and `off`, and until 169 the screens showed them as they were -
            "lane" for a lane not armed and "rec" for one that was, which named
            the strip and not its state. Seven characters at most, for an MCU
            scribble strip's row; capitals for the two states that can write
            and lower case for the two that cannot, so the case says it too
            (PRD §4.8). */
        static std::string_view laneWords (std::string_view word) noexcept
        {
            return word == "recording" ? std::string_view ("WRITING")
                 : word == "rec"       ? std::string_view ("ARMED")
                 : word == "off"       ? std::string_view ("off")
                                       : std::string_view ("unarmed");
        }

        static bool changed (Row& row, std::string_view source)
        {
            if (row.known && row.source == source)
                return false;

            row.known = true;
            row.source.assign (source.data(), source.size());
            return true;
        }

        void paint (Surface& box, const tree::TouchTable& touches, std::int64_t tick)
        {
            tickNow = tick;

            for (std::size_t line = 0; line < box.banks.size(); ++line)
            {
                /*  WHO IS THERE: a Mackie unit answers with the handshake's
                    opening, which carries its serial - the one identifier that
                    survives the operating system renumbering the ports. */
                if (auto& bank = box.banks[line]; box.repaint || bank.repaint)
                {
                    send (bank.port, deviceQuery (bank.sysexId));
                    bank.repaint = false;
                    bank.askedAt = tick;
                    bank.numbersKnown = false;
                    bank.eqLed = -1;
                    bank.sendLed = -1;
                    bank.fxLed = -1;
                    bank.loopLed = -1;
                    bank.recLed = -1;
                    bank.panLed = -1;       // §113's, missing until the audit of 2026-12-26 (B135)

                    for (auto& spot : bank.vacant)
                        forgetShown (spot);

                    for (int element = 0; element < static_cast<int> (stripsPerBank); ++element)
                        if (auto* strip = stripAt (box, line, element))
                            forgetShown (*strip);

                    //  What the first line alone has: the dial, the display and the bank arrows.
                    if (line == 0)
                    {
                        box.dialColourKnown = false;
                        box.dialAt = -1;
                        box.dialPart = 0;
                        box.digits.clear();
                        box.bankLeftLed = -1;
                        box.bankRightLed = -1;
                    }
                }
            }

            if (box.repaint)
            {
                box.repaint = false;
                box.rebank = false;

                for (auto& strip : box.strips)
                    forgetShown (strip);
            }

            /*  ANOTHER FADER BANK ON VIEW (§127): what the faders, screens and
                lights show now belongs to other strips, so all of it is sent
                again - the strips that left the view are drawn again whole
                when they come back. Nobody asks who the unit is: it has not
                changed. */
            if (box.rebank)
            {
                box.rebank = false;

                for (auto& bank : box.banks)
                    for (auto& spot : bank.vacant)
                        forgetShown (spot);

                for (auto& strip : box.strips)
                    forgetShown (strip);
            }

            //  An EQ's or a dynamics' REC armed or let go: their page on the knobs, or off (169).
            followLaneFamilies (box);

            /*  A PAGE WITH NOTHING TO SHOW - its cue let go of, or gone - is
                the surface's own page again. */
            const auto aimed = pageAim (box.paging.page);

            if (box.paging.page != Page::show && aimed.empty())
                showPage (box, Page::show, 0, box.paging.bank);

            composePage (box, box.paging.page == Page::show ? std::string {} : aimed);

            /*  WHAT A HAND IS WAITING FOR GOES FIRST (namespace draft §30.5, RP;
                author 2026-10-05: "I'm not sure it was very responsive"). The
                page keys' lights, before anything else - a press is answered by
                its own key - then every strip's motor, ring, colour and lights,
                and the screens last of all (`releaseScreens`): the bytes that
                hold the one sending thread longest go where they keep nothing
                else waiting. Until then the key's light left behind its bank's
                eight strips, rows and all: some 460 SysEx bytes, a hundred and
                fifty milliseconds on the wire. */
            for (std::size_t bank = 0; bank < box.banks.size(); ++bank)
                paintPageButtons (box, bank, tick);

            holdScreens();

            for (std::size_t bank = 0; bank < box.banks.size(); ++bank)
            {
                std::array<int, stripsPerBank> numbers {};

                for (std::size_t element = 0; element < stripsPerBank; ++element)
                {
                    const auto index = box.firstShown() + bank * stripsPerBank + element;
                    numbers[element] = static_cast<int> (index) + 1;

                    if (index < box.strips.size())
                        paintStrip (box, box.strips[index], box.banks[bank].port,
                                    static_cast<int> (element), touches, tick, numbers[element]);
                    else
                        paintVacant (box, box.banks[bank].vacant[element], box.banks[bank].port,
                                     static_cast<int> (element), tick);
                }

                /*  THE D700'S TRACK-NUMBER FIELD: all eight of a bank in one
                    message, sent when any of them changed. */
                if (box.topology.nativeDisplay)
                {
                    auto& shown = box.banks[bank];

                    if (! shown.numbersKnown || shown.numbers != numbers)
                    {
                        send (shown.port, d700TrackNumbers (numbers));
                        shown.numbers = numbers;
                        shown.numbersKnown = true;
                    }
                }
            }

            if (! box.banks.empty())
                paintRecButton (box, tick);

            /*  Flipped, the arrows are the sends' (§179) and lit by them;
                otherwise a banked Mackie's, and dark on anything else. */
            if (! box.banks.empty())
            {
                if (laneState().flipped)
                    paintSendArrows (box, true);
                else if (box.bankCount() > 1)
                    paintBanks (box, tick);
                else
                    paintSendArrows (box, false);
            }

            if (box.topology.hasRgb && ! box.banks.empty())
                paintDial (box, tick);

            /*  A D700'S DIAL BACK TO THE MIDDLE, where it is known to be from
                then on (`d700DialMiddle`). */
            if (box.dialRecentre && ! box.banks.empty())
            {
                send (box.banks.front().port, faderPosition (masterDialFader, d700DialMiddle));
                box.dialAt = d700DialMiddle;
                box.dialPart = 0;
                box.dialRecentre = false;
            }

            releaseScreens();
        }

        /*  WHICH FADER BANK IS UP, AND WHERE SOMETHING WAITS (namespace draft
            §127). On the first port, where a Mackie's assignment display and
            its BANK arrows are, and only on a surface with banks to move
            between - one whose strips fit its faders is sent none of it.

            THE DISPLAY SAYS THE BANK ON VIEW, "b1", "b2" ... "10": a number,
            never a colour (§4.8). THE ARROWS ARE LIT where there is a bank to
            move to, and dark at the end.

            AND WHILE A CLIP WAITS ON A BANK NOBODY IS LOOKING AT - a strip
            there `armed` for its fader, or `pending` for one - THE SURFACE
            STAYS WHERE IT IS AND POINTS (BFL, the author's): the arrow towards
            that bank blinks, and the display blinks its number, the nearest
            such bank's, until the faders are moved there. Nothing moves under
            the hands. */
        /*  THE ARROWS LIT WHERE THERE ARE MORE SENDS TO PAGE TO (§179; the
            author, 2026-12-21: "light the D700 arrows when there's more to
            page"): while the faders are flipped, the left where the first send
            on view is not the show's first, the right where the last on view
            is not its last - the mixes, then the auxes, in the order the Send
            pages walk and the lanes are laid (`sendTargetsOf`). Read off the
            strips' own targets, so the lights say what the faders hold. Dark
            when nothing is flipped and there are no banks to light them for. */
        void paintSendArrows (Surface& box, bool flipped)
        {
            const auto* at = published.get();
            auto left = false;
            auto right = false;

            if (flipped)
            {
                const auto targets = sendTargetsOf ([at] (const std::string& address)
                                                    { return textAt (at, address); });
                const auto first = box.firstShown();
                const auto last = std::min (first + box.faders(), box.strips.size());
                std::string firstKey, lastKey;

                for (auto index = first; index < last; ++index)
                    if (const auto& target = textAt (at, box.strips[index].targetAt); isSendLaneRide (target))
                    {
                        lastKey = laneKeyOf (target);

                        if (firstKey.empty())
                            firstKey = lastKey;
                    }

                if (! targets.empty() && ! firstKey.empty())
                {
                    left = firstKey != targets.front().id;
                    right = lastKey != targets.back().id;
                }
            }

            const auto& port = box.banks.front().port;
            const auto leftLight = left ? Led::on : Led::off;
            const auto rightLight = right ? Led::on : Led::off;

            //  An arrow never lit is not sent dark: a surface that never pages is sent none of it.
            if (static_cast<int> (leftLight) != box.bankLeftLed && (left || box.bankLeftLed != -1))
            {
                send (port, led (bankLeftNote, leftLight));
                box.bankLeftLed = static_cast<int> (leftLight);
            }

            if (static_cast<int> (rightLight) != box.bankRightLed && (right || box.bankRightLed != -1))
            {
                send (port, led (bankRightNote, rightLight));
                box.bankRightLed = static_cast<int> (rightLight);
            }
        }

        void paintBanks (Surface& box, std::int64_t tick)
        {
            const auto* at = published.get();
            const auto count = box.bankCount();
            const auto faders = box.faders();

            std::optional<std::size_t> waitingBelow, waitingAbove;

            for (std::size_t index = 0; index < box.strips.size(); ++index)
            {
                const auto bank = index / faders;

                if (bank == box.view)
                    continue;

                const auto& word = textAt (at, box.strips[index].wordAt);

                if (word != "armed" && word != "pending")
                    continue;

                if (bank < box.view)
                    waitingBelow = bank;                            // the last one below is the nearest
                else if (! waitingAbove.has_value())
                    waitingAbove = bank;
            }

            const auto& port = box.banks.front().port;

            const auto arrow = [tick] (bool waits, bool more)
            {
                return waits ? blinked (Led::flash, tick) : more ? Led::on : Led::off;
            };

            const auto leftLight = arrow (waitingBelow.has_value(), box.view > 0);
            const auto rightLight = arrow (waitingAbove.has_value(), box.view + 1 < count);

            if (static_cast<int> (leftLight) != box.bankLeftLed)
            {
                send (port, led (bankLeftNote, leftLight));
                box.bankLeftLed = static_cast<int> (leftLight);
            }

            if (static_cast<int> (rightLight) != box.bankRightLed)
            {
                send (port, led (bankRightNote, rightLight));
                box.bankRightLed = static_cast<int> (rightLight);
            }

            /*  The number: the waiting bank's, blinking, the nearer of two
                - the one above when they are as near. */
            std::optional<std::size_t> waiting;

            if (waitingAbove.has_value() && waitingBelow.has_value())
                waiting = *waitingAbove - box.view <= box.view - *waitingBelow ? waitingAbove : waitingBelow;
            else
                waiting = waitingAbove.has_value() ? waitingAbove : waitingBelow;

            const auto shownBank = waiting.value_or (box.view);
            const auto dark = waiting.has_value() && blinked (Led::flash, tick) == Led::off;

            std::string wanted = dark            ? std::string ("  ")
                             : shownBank < 9   ? "b" + std::to_string (shownBank + 1)
                                               : std::to_string (std::min<std::size_t> (shownBank + 1, 99));

            if (wanted == box.digits)
                return;

            for (int position = 0; position < 2; ++position)
                if (box.digits.size() != 2 || box.digits[static_cast<std::size_t> (position)]
                                                != wanted[static_cast<std::size_t> (position)])
                    if (const auto message = assignmentDigit (position, wanted[static_cast<std::size_t> (position)]))
                        send (port, *message);

            box.digits = std::move (wanted);
        }

        /*  A POSITION WITH NO STRIP IS DARK, AND SAYS SO (namespace draft
            §30.5, RR). The author's D700 has sixteen faders and their show
            twelve strips; the four past the last were never painted, so the
            firmware's idle animation ran under them as if they were somebody's.
            Its fader flies to the bottom, its ring, surround and meter are out,
            its buttons dark, its top rows blank and its third row "no strip"
            - eight characters, the field's width - and an MCU's seven-wide rows
            blank, which a cut word would not improve on. Touched, turned or
            pressed it does nothing (`stripAt` finds no strip there). The
            surround is written dark again with every other colour's re-assert,
            since the idle animation takes back what is not driven. */
        /*  THE ID A SCREEN ON THIS PORT IS WRITTEN TO (§172, BTD): its line's.
            A surface's ports are its own and one each, so the port names the
            line; one it does not name - which no paint sends to - is 0x14. */
        static std::uint8_t sysexIdOn (const Surface& box, const std::string& port) noexcept
        {
            for (const auto& line : box.banks)
                if (line.port == port)
                    return line.sysexId;

            return deviceId;
        }

        void paintVacant (const Surface& box, Strip& spot, const std::string& port, int element, std::int64_t tick)
        {
            if (box.topology.hasFaders)
                moveMotor (port, element, spot, 0, false);

            if (box.topology.nativeDisplay)
            {
                if (changed (spot.rows[0], std::string_view {}))
                    send (port, d700DisplayRow (element, 0, {}));

                if (changed (spot.rows[1], std::string_view {}))
                    send (port, d700DisplayRow (element, 1, {}));

                if (changed (spot.rows[2], vacantWord))
                    send (port, d700DisplayRow3 (element, vacantWord));

                if (spot.ring != 0 || spot.ringMode != ringFillMode)
                    send (port, d700Ring (element, 0, ringFillMode));
            }
            else
            {
                if (changed (spot.rows[0], std::string_view {}))
                    send (port, lcdCell (sysexIdOn (box, port), 0, element, {}));

                if (changed (spot.rows[1], std::string_view {}))
                    send (port, lcdCell (sysexIdOn (box, port), 1, element, {}));

                if (spot.ring != 0 || spot.ringMode != ringFillMode)
                    send (port, ringMcu (element, 0, ringFillMode, false));
            }

            spot.ring = 0;
            spot.ringMode = ringFillMode;

            const auto darken = [this, &port, element] (int& lastSent, int noteBase)
            {
                if (lastSent == static_cast<int> (Led::off))
                    return;

                send (port, led (noteBase + element, Led::off));
                lastSent = static_cast<int> (Led::off);
            };

            darken (spot.led, selectNote);
            darken (spot.muteLed, muteNote);
            darken (spot.soloLed, soloNote);
            darken (spot.recLed, recNote);

            if (box.topology.hasRgb)
                paintColour (port, vpotNote + element, spot, Rgb {}, tick);

            if (box.topology.hasMeters)
                paintMeter (port, element, spot, {}, tick);
        }

        /*  THE DIAL SAYS WHETHER IT HAS A NUMBER (2026-09-26): dark when it is
            free, lit when it turns something - in the colour of the cue it is
            on, white for anything without one. The window names what it is
            (§4.8: never the colour alone). Sent on the first port, where the
            master section is, at a strip's pace. */
        void paintDial (Surface& box, std::int64_t tick)
        {
            const auto* at = published.get();
            const auto& address = textAt (at, dialAddress());

            Rgb colour {};

            if (! address.empty())
            {
                colour = Rgb { 127, 127, 127 };

                if (address.rfind ("/godot/cue/", 0) == 0)
                {
                    const auto slash = address.find ('/', 11);

                    if (slash != std::string::npos)
                        if (const auto own = colourFromHex (textAt (at, address.substr (0, slash) + "/colour")))
                            colour = *own;
                }
            }

            const auto levels = colourLevels (colour);
            const auto since = tick - box.dialColourTick;
            const auto due = ! box.dialColourKnown || levels != box.dialColourLevel
                             || since >= idleColourReassertTicks;

            if (! due || since < colourIntervalTicks)
                return;

            sendColour (box.banks.front().port, masterDialNote, forTheLeds (colour));
            box.dialColourKnown = true;
            box.dialColourLevel = levels;
            box.dialColourTick = tick;
        }

        /*  EQ AND SEND SAY WHICH PAGE IS UP, on the bank whose button asked:
            lit steadily with one page of the kind, and with more, blinked
            once, twice... every second and a half (`pageButtonLit`). Dark on
            the surface's own page. */
        void paintPageButtons (Surface& box, std::size_t bank, std::int64_t tick)
        {
            auto& shown = box.banks[bank];
            const auto here = bank == box.paging.bank;
            const auto lit = pageButtonLit (box.paging.index, box.paging.count, tick);

            const auto flipped = laneState().flipped;
            const auto onEq = box.paging.page == Page::eq || box.paging.page == Page::dyn;
            /*  The EQ button lit on the dynamics too: its press walked there
                (BIA). NOT ON A D700 WITH THE FADERS FLIPPED (BSU): there Send
                is the key lit on these pages, and a D700 says one note,
                Track's, for whichever lit key is pressed - so only one may be.
                The screens say the EQ's or the dynamics' names. */
            const auto eqDark = flipped && box.profile == Profile::d700;
            const auto eq = here && onEq && lit && ! eqDark ? Led::on : Led::off;
            //  Lit with Pan while the surface is the flipped cue's mixer: its sends and their pans (BSR).
            const auto flippedMixer = box.paging.page == Page::show && flipped;
            /*  AND SEND STAYS LIT WHILE THE FADERS ARE THE CUE'S SENDS, whatever
                the knobs show (namespace draft 169, BST; the author, 2026-12-19:
                "Maybe the Send toggle can stay lit when there are active send
                level automations being recorded even if the rotaries show Eq
                or Dyn. Pressing Send goes to the default Sends+Pan."). An EQ's
                or dynamics' page takes the knobs and leaves the faders: the
                light says the sends are still under the hand, and its press is
                the way back to their pans. ON A D700 TOO (BSU; the author, the
                same evening, of a D700 where it went dark there: "the Send
                button would not light eventhough the faders are still showing
                sends. I think this helps make it obvious we're in the
                automation mode and a send level is engaged."): its lit key
                sends Track's note and not its own (BSQ), so there EQ is the
                one left dark, and Track's note on these pages is Send's. */
            const auto sends = flipped || (here && box.paging.page == Page::send && lit) ? Led::on : Led::off;
            const auto fx = here && box.paging.page == Page::fx && lit ? Led::on : Led::off;
            const auto loop = here && box.paging.page == Page::loop && lit ? Led::on : Led::off;
            /*  AND PAN LIT, ON EVERY BANK, WHILE THE KNOBS ARE THE FLIPPED CUE'S
                PANS (namespace draft 169; the author, 2026-12-19: "light the pan
                button on the controler when the rotaries are assigned to the
                pans"): the faders flipped and the surface on its own page,
                where each knob rides the pan of the send under it (152). */
            const auto pan = flippedMixer
                               || (here && (box.paging.page == Page::pan || box.paging.page == Page::width) && lit)
                               ? Led::on : Led::off;

            if (static_cast<int> (loop) != shown.loopLed)
            {
                send (shown.port, led (loopButtonNote, loop));
                shown.loopLed = static_cast<int> (loop);
            }

            if (static_cast<int> (pan) != shown.panLed)
            {
                send (shown.port, led (panButtonNote, pan));
                shown.panLed = static_cast<int> (pan);
            }

            if (static_cast<int> (fx) != shown.fxLed)
            {
                send (shown.port, led (fxButtonNote, fx));
                shown.fxLed = static_cast<int> (fx);
            }

            if (static_cast<int> (eq) != shown.eqLed)
            {
                send (shown.port, led (eqButtonNote, eq));
                shown.eqLed = static_cast<int> (eq);
            }

            if (static_cast<int> (sends) != shown.sendLed)
            {
                send (shown.port, led (sendButtonNote, sends));
                shown.sendLed = static_cast<int> (sends);
            }
        }

        /*  REC SAYS WHAT THE AIMED MIC CUE'S TAKE IS DOING (Phase 9c): lit
            while it records, blinking while a layer is laid, dark otherwise -
            on the first port, where the transport is (to confirm at the bench).
            The take panel says the same in words (§4.8). */
        void paintRecButton (Surface& box, std::int64_t tick)
        {
            auto& shown = box.banks.front();
            const auto channel = aimedChannel();
            const auto state = channel.empty() ? std::string {}
                                               : textAt (published.get(), "/godot/slot/" + channel + "/take");
            const auto lane = laneState();

            /*  THE LANES' PASS FIRST (DI, §34): while the faders are flipped
                the key is the lanes', so its light says whether a pass runs. */
            const auto wanted = lane.flipped           ? (lane.recording ? Led::on : Led::off)
                              : state == "recording"   ? Led::on
                              : state == "overdubbing" ? blinked (Led::flash, tick)
                                                       : Led::off;

            if (static_cast<int> (wanted) != shown.recLed)
            {
                send (shown.port, led (recordButtonNote, wanted));
                shown.recLed = static_cast<int> (wanted);
            }
        }

        void paintStrip (const Surface& box, Strip& strip, const std::string& port, int element,
                         const tree::TouchTable& touches, std::int64_t tick, int& number)
        {
            const auto* at = published.get();
            follow (strip);

            const auto& target = textAt (at, strip.targetAt);
            const auto& word = textAt (at, strip.wordAt);
            const auto isDca = textAt (at, strip.roleAt) == "dca";
            const auto level = target.empty() ? std::optional<double> {} : numberAt (at, target);

            //------------------------------------------------------------------
            /*  THE MOTOR, left alone while this surface holds it - the finger
                on it is the one setting it (PRD §3.16) - and a strip riding
                nothing flies to the bottom, where the next clip's fader starts
                (§3.9a: the start value is reasserted at every handover). */
            const auto heldNow = strip.handDown || (! target.empty() && touches.isHeld (box.origin, target));
            const auto letGo = strip.held && ! heldNow;
            strip.held = heldNow;

            /*  AND AGAIN A MOMENT AFTER A LET-GO (`motorReasserts`): the one
                position sent as the hand lifts can reach a D700 too soon to
                count, and the fader goes back where the host put it before. */
            if (letGo)
            {
                strip.reassertAt = tick + motorReassertTicks;
                strip.reassertsLeft = motorReasserts;
            }

            auto again = false;

            if (! heldNow && strip.reassertsLeft > 0 && tick >= strip.reassertAt)
            {
                again = true;
                --strip.reassertsLeft;
                strip.reassertAt = tick + motorReassertTicks;
            }

            if (heldNow)
                strip.reassertsLeft = 0;

            if (! heldNow)
            {
                auto desired = level.has_value() ? fourteenBitForDb (*level, box.topology.faderLaw) : 0;

                //  A binding's fader stands where its binding's value puts it (§162).
                if (textAt (at, strip.roleAt) == "binding" && hooks.travel)
                    if (const auto& binding = textAt (at, strip.bindingAt); ! binding.empty())
                        if (const auto travel = hooks.travel (binding); travel.has_value())
                            desired = static_cast<int> (std::lround (std::clamp (*travel, 0.0, 1.0)
                                                                     * static_cast<double> (faderTop)));

                moveMotor (port, element, strip, desired, letGo || again);
            }

            /*  PICKED: the rotaries are aimed at this strip's cue (author,
                2026-09-25: "while a sample is selected (select button)"). */
            /*  AND ON A FLIPPED STRIP, THE LANE LOOKED AT (namespace draft 169,
                BSS): its level's curve or its pan's is the one the waveform
                draws. One strip lit, where the aim lit every one of them. */
            const auto& aimed = aimNow();
            const auto laneKey = isLaneRide (target) ? laneKeyOf (target) : std::string {};
            const auto shownLane = laneKey.empty() ? std::string {} : laneState().shown;
            const auto picked = ! laneKey.empty() ? (shownLane == laneKey || shownLane == laneKey + "/pan")
                                                  : ! strip.aimId.empty() && strip.aimId == aimed;

            if (box.paging.page != Page::show)
                paintControl (box, strip, port, element, tick);
            else
                paintOwn (box, strip, port, element, tick, number, word, isDca, level, picked);

            //------------------------------------------------------------------
            /*  MUTE, LIT FOR HALF A SECOND after a kill it sent - the only
                thing its light says (SurfaceProfile.h, `killFlashTicks`). */
            const auto muteLit = tick < strip.muteLitUntil ? Led::on : Led::off;

            if (static_cast<int> (muteLit) != strip.muteLed)
            {
                send (port, led (muteNote + element, muteLit));
                strip.muteLed = static_cast<int> (muteLit);
            }

            /*  SOLO, flashing while a soloed clip waits for its start, lit while
                it sounds, and dark once the solo has gone with the clip. */
            const auto soloed = ! isDca && flagAt (at, strip.soloAt);
            const auto soloLit = blinked (! soloed ? Led::off
                                                   : (word == "playing" || word == "held") ? Led::on : Led::flash,
                                          tick);

            if (static_cast<int> (soloLit) != strip.soloLed)
            {
                send (port, led (soloNote + element, soloLit));
                strip.soloLed = static_cast<int> (soloLit);
            }

            /*  REC, lit a moment after it set the starting level - and on a
                flipped fader, BLINKING WHILE ITS LANE WAITS TO BE ARMED, steady
                once it is, through a pass that writes it too (the author,
                2026-10-18, who recorded a pass with nothing armed: "the Rec
                switches on the controller can flash when ready, steady on when
                armed while the automation recording is on"; namespace draft
                §87, it was §34 UR's steady-when-armed, blinking-while-written).
                A send switched off stays dark: nothing there to ride. AND THE
                FLASH OF ONE NOT ARMED IS ITS OWN, mostly dark (namespace draft
                169, the author, 2026-12-18: "slightly slower (longer off gaps)
                so it's unmistakenably not armed"). The strip's screen says
                "unarmed", "ARMED" or "WRITING" (§4.8, `laneWords`). */
            const auto onLane = isLaneRide (target);
            const auto armed = word == "rec" || word == "recording";
            const auto recLit = tick < strip.recLitUntil ? Led::on
                              : onLane && armed           ? Led::on
                              : onLane && word == "lane"  ? unarmedFlash (tick)
                                                          : Led::off;

            if (static_cast<int> (recLit) != strip.recLed)
            {
                send (port, led (recNote + element, recLit));
                strip.recLed = static_cast<int> (recLit);
            }

            /*  SELECT IS THE PICK (author, 2026-09-25) - on a D700 the thin
                white bar at the top of the screen - and no longer says the
                strip sounds: the ring's progress and the pulsing colour say
                that, and the screen says the word. */
            const auto lit = picked ? Led::on : Led::off;

            if (static_cast<int> (lit) != strip.led)
            {
                send (port, led (selectNote + element, lit));
                strip.led = static_cast<int> (lit);
            }

            //------------------------------------------------------------------
            if (box.topology.hasMeters && isDca)
                paintDcaMeter (port, element, strip, tick);
            else if (box.topology.hasMeters)
                paintMeter (port, element, strip, word, tick);
        }

        /*  THE SURFACE'S OWN PAGE: the strip's name, level and role on its
            screen, its clip's progress on its ring, and its sound's colour. */
        void paintOwn (const Surface& box, Strip& strip, const std::string& port, int element,
                       std::int64_t tick, int& number, std::string_view word, bool isDca,
                       std::optional<double> level, bool picked)
        {
            const auto* at = published.get();

            /*  WHAT THE STRIP IS CALLED: the authored short name, else the name
                - cut to the field, the truncation §3.16 says a display should
                not have to rely on, and the reason `shortName` exists - else
                the word. */
            std::string_view name = word;

            if (isDca)
            {
                if (const auto& shortName = textAt (at, strip.dcaShortAt); ! shortName.empty())
                    name = shortName;
                else if (const auto& longName = textAt (at, strip.dcaNameAt); ! longName.empty())
                    name = longName;
            }
            else if (const auto& target = textAt (at, strip.targetAt); isLaneRide (target))
            {
                /*  A FLIPPED FADER IS CALLED BY ITS LANE (§34): the level, or
                    the mix or the aux its send goes to, by its name - or its
                    identifier, for one nobody named (§177). */
                laneName = laneKeyOf (target) == "level"
                             ? std::string ("Level")
                             : textAt (at, laneNameAddressOf (target));

                if (laneName.empty())
                    laneName = laneKeyOf (target);

                name = laneName;
            }
            else if (! strip.cueId.empty())
            {
                if (const auto& shortName = textAt (at, strip.cueShortAt); ! shortName.empty())
                    name = shortName;
                else if (const auto& longName = textAt (at, strip.cueNameAt); ! longName.empty())
                    name = longName;
                else
                    name = textAt (at, strip.cueAutoAt);    // called by what it does (namespace draft §53)
            }

            if (box.topology.nativeDisplay)
            {
                /*  THE D700'S OWN THREE ROWS, never MCU's 0x12 (§16.6): the
                    name in twelve; the level while the strip rides something
                    that has one, else the word; and what the strip is for, in
                    eight. The field choice is (proposed) and the author's to
                    reassign. */
                if (changed (strip.rows[0], name))
                    send (port, d700DisplayRow (element, 0, name));

                /*  A DCA STRIP SAYS WHAT ITS FADER DOES TO WHAT IT RIDES (the
                    author, 2026-10-17; namespace draft §80): the level for
                    sound, the opacity for a picture, both for both. */
                if (level.has_value() && isDca && ! strip.dcaId.empty())
                {
                    const auto& assigned = dcaContentsNow();
                    const auto found = assigned.find (strip.dcaId);

                    levelScratch = dcaLevelWords (*level, marksUnder (strip.dcaId),
                                                  found != assigned.end() ? found->second : DcaContents {}, 12);
                }
                else if (level.has_value())
                    levelText (*level, levelScratch);
                else
                    levelScratch.assign (word);

                /*  A FLIPPED SEND'S KNOB, A SECOND AFTER IT TURNED (namespace
                    draft 152, BKY): the lean it rides - "L 30", "C", "R 30" -
                    or that the send has none to ride. */
                const auto sendLane = isSendLaneRide (textAt (at, strip.targetAt));
                const auto lean = sendLane ? numberAt (at, panRideOf (textAt (at, strip.targetAt)))
                                           : std::optional<double> {};

                if (sendLane && tick < strip.panShownUntil)
                {
                    if (lean.has_value())
                        valueText (Law::pan, *lean, false, levelScratch);
                    else
                        levelScratch.assign ("no pan");
                }

                if (changed (strip.rows[1], levelScratch))
                    send (port, d700DisplayRow (element, 1, levelScratch));

                /*  "sampler" and not "pads" (2026-09-25): a D700 strip is a
                    fader, and the author read "pads" on it as something the
                    fader could not do. And "picked" on the strip the rotaries
                    are aimed at - the SELECT light says so too, and a light is
                    never the only carrier (§4.8). And "lane" on the strip taken
                    to record a level lane, for as long as it is taken (§20.9
                    said so; built 2026-10-05, namespace draft §30.4): it rides
                    the lane, whatever its role says it rides otherwise. Since
                    2026-10-06 the faders flip to a cue (§34): "lane", "rec"
                    when its REC is armed, "REC" while a pass writes it, and
                    "off" for a send switched off - and since 2026-12-18
                    (namespace draft 169) in the words the author asked for:
                    "unarmed", "ARMED", "WRITING", "off" (`laneWords`). */
                const auto onLane = isLaneRide (textAt (at, strip.targetAt));
                std::string_view role = onLane                        ? laneWords (word)
                                      : isDca                         ? "dca"
                                      : strip.cueId.empty()           ? "free"
                                      : picked                        ? "picked"
                                                                      : "sampler";

                /*  A POOL'S STRIP NAMES THE CLIP ITS LAST PRESS STARTED in the
                    row that says what the strip is for (namespace draft §168),
                    the pool's own name above it: "pool" before any press. */
                if (! onLane && ! isDca && ! strip.cueId.empty() && ! picked
                      && textAt (at, strip.cueModeAt) == "pool")
                {
                    const auto member = poolMemberName (strip);
                    role = member.empty() ? std::string_view ("pool") : member;
                }

                /*  A DCA'S STRIP SAYS WHAT IS ASSIGNED TO IT (§39): "dca A"
                    for sound only, "dca V" for pictures only, "dca AV" for
                    both, plain "dca" for nothing - letters, not a colour (§4.8). */
                /*  AND WHILE SOMETHING PLAYS UNDER IT, WHAT ITS KNOB TURNS
                    (namespace draft §50, ABZ): "pic +20", "snd -3.5" - in the
                    same row, since the letters say what is assigned and the
                    knob what is playing. */
                const auto knob = isDca && ! onLane ? knobShown (strip, tick) : KnobShown {};

                if (isDca && ! onLane && knob.words)
                {
                    roleScratch = knobWords (knob.mode, knob.reading, 8);
                    role = roleScratch;
                }
                else if (isDca && ! onLane)
                {
                    const auto& contents = dcaContentsNow();
                    const auto found = contents.find (strip.dcaId);
                    const auto letters = found != contents.end() ? contentLetters (found->second) : std::string_view {};

                    if (! letters.empty())
                    {
                        roleScratch.assign ("dca ");
                        roleScratch.append (letters);
                        role = roleScratch;
                    }
                }

                if (changed (strip.rows[2], role))
                    send (port, d700DisplayRow3 (element, role));

                //  THE KNOB'S RING, from its centre: straight, or nought dB, in the middle (§50, ABZ).
                if (knob.ring)
                {
                    const auto ring = d700ParameterRing (knobRingFraction (knob.mode, knob.reading.value), true);

                    if (ring.value != strip.ring || ring.mode != strip.ringMode)
                    {
                        send (port, d700Ring (element, ring.value, ring.mode));
                        strip.ring = ring.value;
                        strip.ringMode = ring.mode;
                    }
                }

                /*  THE RING IS THE CLIP'S PROGRESS (author, 2026-09-25: "So
                    use the rotary LED ring then"). Asked for as the thin white
                    bar at the top of the screen - which is the D700's own mark
                    of a lit SELECT, on or off and nothing between, so it cannot
                    be one. Filled from the left as far as the clip has got, in
                    the D700's 128 steps, and empty when nothing sounds; the
                    ring no longer repeats the fader ("either or"). Sent when it
                    moves, and again whenever the strip is painted whole. Above
                    a DCA strip with something playing under it, the knob's own
                    ring instead (namespace draft §50). */
                //  A FLIPPED SEND'S RING IS ITS LEAN, from the centre (152, BKY).
                if (lean.has_value())
                {
                    const auto ring = d700RingFor (Law::pan, *lean, placeLeanMin, placeLeanMax, box.topology.faderLaw);

                    if (ring.value != strip.ring || ring.mode != strip.ringMode)
                    {
                        send (port, d700Ring (element, ring.value, ring.mode));
                        strip.ring = ring.value;
                        strip.ringMode = ring.mode;
                    }
                }
                else if (! knob.ring)
                {
                    const auto ring = progressOf (strip, word, d700RingSteps);

                    if (ring != strip.ring || strip.ringMode != ringFillMode)
                    {
                        send (port, d700Ring (element, ring, ringFillMode));
                        strip.ring = ring;
                        strip.ringMode = ringFillMode;
                    }
                }

                /*  THE CUE'S NUMBER in the strip's number field when it is one
                    the field can show, else the strip's own. */
                if (! strip.cueId.empty())
                    if (const auto shown = trackNumberOf (textAt (at, strip.cueNumberAt)))
                        number = *shown;
            }
            else
            {
                /*  MCU's scribble strip, two rows of seven, always padded - its
                    buffer is flat, and a short write leaves the last one's tail
                    showing (control guide §4.6). */
                if (changed (strip.rows[0], name))
                    send (port, lcdCell (sysexIdOn (box, port), 0, element, name));

                /*  A DCA STRIP'S SECOND ROW IS ITS KNOB'S while something plays
                    under it, in seven: "p +20", "s -3.5" (namespace draft §50). */
                const auto onLane = isLaneRide (textAt (at, strip.targetAt));
                const auto knob = isDca && ! onLane ? knobShown (strip, tick) : KnobShown {};

                //  A flipped send's V-pot: its lean a second after a turn, and its ring (152).
                const auto sendLane = isSendLaneRide (textAt (at, strip.targetAt));
                const auto lean = sendLane ? numberAt (at, panRideOf (textAt (at, strip.targetAt)))
                                           : std::optional<double> {};

                if (sendLane && tick < strip.panShownUntil)
                {
                    if (lean.has_value())
                        valueText (Law::pan, *lean, true, levelScratch);
                    else
                        levelScratch.assign ("no pan");

                    if (changed (strip.rows[1], levelScratch))
                        send (port, lcdCell (sysexIdOn (box, port), 1, element, levelScratch));
                }
                else if (knob.words)
                {
                    levelScratch = knobWords (knob.mode, knob.reading, 7);

                    if (changed (strip.rows[1], levelScratch))
                        send (port, lcdCell (sysexIdOn (box, port), 1, element, levelScratch));
                }
                else
                {
                    /*  A POOL'S STRIP, while its clips play, names the one its
                        last press started under the pool's own name (namespace
                        draft §168): MCU has two rows of seven and no row for
                        what a strip is for, so the clip takes the word's place
                        while the word would only say "playing" - held,
                        stopping and closing are still said. */
                    const auto member = word == "playing" && ! isDca && ! onLane ? poolMemberName (strip)
                                                                                 : std::string_view {};

                    //  A flipped strip says its lane's state in the D700's words (169).
                    const auto shown = onLane ? laneWords (word) : member.empty() ? word : member;

                    if (changed (strip.rows[1], shown))
                        send (port, lcdCell (sysexIdOn (box, port), 1, element, shown));
                }

                //  The knob's ring from its centre, else the clip's progress in MCU's eleven steps.
                if (lean.has_value())
                {
                    const auto ring = mcuRingFor (Law::pan, *lean, placeLeanMin, placeLeanMax, box.topology.faderLaw);

                    if (ring.value != strip.ring || ring.mode != strip.ringMode)
                    {
                        send (port, ringMcu (element, ring.value, ring.mode, false));
                        strip.ring = ring.value;
                        strip.ringMode = ring.mode;
                    }
                }
                else if (knob.ring)
                {
                    const auto ring = mcuParameterRing (knobRingFraction (knob.mode, knob.reading.value), true);

                    if (ring.value != strip.ring || ring.mode != strip.ringMode)
                    {
                        send (port, ringMcu (element, ring.value, ring.mode, false));
                        strip.ring = ring.value;
                        strip.ringMode = ring.mode;
                    }
                }
                else
                {
                    const auto ring = progressOf (strip, word, mcuRingSteps);

                    if (ring != strip.ring || strip.ringMode != ringFillMode)
                    {
                        send (port, ringMcu (element, ring, ringFillMode, false));
                        strip.ring = ring;
                        strip.ringMode = ringFillMode;
                    }
                }
            }

            //------------------------------------------------------------------
            if (box.topology.hasRgb)
            {
                /*  WHAT IT SOUNDS LIKE while it sounds, the authored colour
                    otherwise - §3.30's (proposed) policy, built as the default -
                    and dark with neither. */
                std::optional<Rgb> wanted;
                const auto sounding = word == "playing" || word == "held";

                /*  A DCA'S RING SHOWS WHAT IT RIDES (namespace draft §38, WR):
                    its members' sound and pictures as one colour, moving with
                    the loudest one's envelope while anything sounds; dark with
                    nothing up, as it always was. */
                if (isDca)
                {
                    const auto& lights = dcaLightsNow();

                    if (const auto found = lights.find (strip.dcaId); found != lights.end())
                    {
                        if (! found->second.loudestRun.empty())
                        {
                            const auto envelope = "/godot/run/" + found->second.loudestRun + "/envelope";
                            wanted = pulsed (found->second.colour.value_or (Rgb {}), strip, textAt (at, envelope));
                        }
                        else
                        {
                            wanted = restingLight (found->second);
                            strip.pulseFor.clear();
                        }
                    }
                    else
                    {
                        strip.pulseFor.clear();
                    }

                    paintColour (port, vpotNote + element, strip, wanted.value_or (Rgb {}), tick);
                    return;
                }

                if (sounding)
                {
                    wanted = colourFromTimbre (textAt (at, strip.timbreAt));

                    if (wanted.has_value())
                        wanted = pulsed (*wanted, strip, textAt (at, strip.envelopeAt));
                }
                else
                {
                    strip.pulseFor.clear();
                }

                /*  A PICTURE'S STRIP IS ITS PICTURE'S COLOUR (namespace draft §49,
                    ABG): the tint the renderer reads off what it shows, steady -
                    a picture has no envelope to pulse with. */
                if (! wanted.has_value() && sounding)
                    wanted = colourFromHex (textAt (at, strip.tintAt));

                if (! wanted.has_value() && ! strip.cueId.empty())
                    wanted = colourFromHex (textAt (at, strip.cueColourAt));

                /*  AT REST WITH NOTHING AIMED, DIMMED (author, 2026-10-05: "Dim
                    the RGB LEDs in the rotaries when no media file is
                    selected"; namespace draft §30.5, RO): SELECT on any strip
                    brings every rotary back to full. Not a sounding strip's
                    light, whose quiet end would go dark (`noAimLight`). */
                if (wanted.has_value() && ! sounding && aimNow().empty())
                    wanted = dimmed (*wanted, noAimLight);

                paintColour (port, vpotNote + element, strip, wanted.value_or (Rgb {}), tick);
            }
        }

        /*  AN EQ OR SEND PAGE: the control under the rotary - what it is on the
            screen's first row, "off" beside it when its band is out; its value
            on the second; the page on the first rotary's third row and the
            aimed cue's name on the others'. Its ring stands at its value, and
            its surround wears its band's colour, dimmed while the band is out
            (author, 2026-09-25: "Put the colours of the parameters (EQ band)
            on the rotaries. Use the LEDs around the rotaries to show the
            value"). A rotary past the page's last control is dark and blank. */
        void paintControl (const Surface& box, Strip& strip, const std::string& port, int element,
                           std::int64_t tick)
        {
            const auto* at = published.get();
            const auto native = box.topology.nativeDisplay;
            const auto& paging = box.paging;

            labelScratch.clear();
            levelScratch.clear();
            Ring ring { 0, ringFillMode };
            Rgb colour {};

            if (strip.control >= 0 && (paging.page == Page::eq || paging.page == Page::dyn)
                && pageControl (paging.page, strip.control) != nullptr)
            {
                /*  The EQ's or the dynamics': out while the whole is out or its
                    half is - a dynamics stage is out until it is switched in. */
                const auto& control = *pageControl (paging.page, strip.control);
                const auto& wholeAt = paging.page == Page::dyn ? paging.dynOnAt : paging.eqOnAt;
                const auto eqIn = soleAt (at, wholeAt) == nullptr || flagAt (at, wholeAt);
                const auto out = ! eqIn || ! flagAt (at, strip.switchAt);

                labelScratch.assign (native ? control.label : control.shortLabel);

                if (native && out)
                    labelScratch.append (" off");

                if (control.law == Law::shape)
                {
                    const auto& shape = textAt (at, strip.controlAt);
                    levelScratch.assign (shapeText (shape, ! native));
                    ring = native ? d700ShapeRing (shape) : mcuShapeRing (shape);
                }
                else if (const auto value = numberAt (at, strip.controlAt))
                {
                    valueText (control.law, *value, ! native, levelScratch);
                    ring = native ? d700RingFor (control.law, *value, control.minimum, control.maximum,
                                                 box.topology.faderLaw)
                                  : mcuRingFor (control.law, *value, control.minimum, control.maximum,
                                                box.topology.faderLaw);
                }

                //  Seven characters have no room for both: an MCU says "off" instead of the value.
                if (! native && out)
                    levelScratch.assign ("off");

                colour = rgbOf (audio::eqColours[static_cast<std::size_t> (control.colour)],
                                out ? pageOffLight : 1.0);
            }
            else if (strip.control >= 0 && paging.page == Page::send)
            {
                /*  A SEND: the mix channel's name, "off" beside it when the
                    send is switched out; its level, or "no send" into a
                    channel the cue does not reach yet; its ring where a fader
                    would stand; the cue's own colour, dimmed while out. */
                const auto present = ! strip.controlAt.empty();
                const auto level = present ? numberAt (at, strip.controlAt) : std::optional<double> {};
                const auto out = ! present || ! flagAt (at, strip.switchAt);
                const auto& busName = textAt (at, strip.busNameAt);

                labelScratch.assign (busName.empty() ? std::string_view (strip.busUnnamed) : std::string_view (busName));

                if (native && present && out)
                    labelScratch.append (" off");

                if (level.has_value())
                {
                    valueText (Law::level, *level, ! native, levelScratch);
                    ring = native ? d700RingFor (Law::level, *level, faderSilenceDb, faderLoudestDb,
                                                 box.topology.faderLaw)
                                  : mcuRingFor (Law::level, *level, faderSilenceDb, faderLoudestDb,
                                                box.topology.faderLaw);
                }
                else
                {
                    levelScratch.assign (native ? "no send" : "none");
                }

                if (! native && present && out)
                    levelScratch.assign ("off");

                const auto own = colourFromHex (textAt (at, paging.aimColourAt)).value_or (neutralLight);
                const auto share = out ? pageOffLight : 1.0;
                colour = Rgb { static_cast<int> (std::lround (own.red * share)),
                               static_cast<int> (std::lround (own.green * share)),
                               static_cast<int> (std::lround (own.blue * share)) };
            }
            else if (strip.control >= 0 && (paging.page == Page::pan || paging.page == Page::width))
            {
                /*  A SEND'S PLACE (namespace draft §113): the mix channel's
                    name, "swap" beside it on the width page while the sides
                    are exchanged; its pan or balance, or its width; "no send"
                    into a channel the cue does not reach, "mono" where the
                    shape has no such row; the ring from the centre for a lean
                    and from the left for a width; the cue's colour, dimmed
                    while the send is out. */
                const auto present = ! strip.placementAt.empty();
                const auto lean = paging.page == Page::pan;
                const auto placed = ! strip.controlAt.empty() ? numberAt (at, strip.controlAt) : std::optional<double> {};
                const auto out = ! present || ! flagAt (at, strip.onAt);
                const auto& busName = textAt (at, strip.busNameAt);

                labelScratch.assign (busName.empty() ? std::string_view (strip.busUnnamed) : std::string_view (busName));

                if (native && ! lean && ! strip.switchAt.empty() && flagAt (at, strip.switchAt))
                    labelScratch.append (" swap");

                if (placed.has_value())
                {
                    const auto law = lean ? Law::pan : Law::stereoWidth;
                    const auto low = lean ? placeLeanMin : placeWidthMin;
                    const auto high = lean ? placeLeanMax : placeWidthMax;
                    valueText (law, *placed, ! native, levelScratch);

                    /*  A WIDTH SAYS IT IS ONE, on every knob (namespace draft
                        169; the author, 2026-12-19, of the Pan button's second
                        page: "panned hard right ... What's the hard right
                        pan?"). A width's ring fills from the left, so a send
                        at its full width reads as a pan thrown to the right,
                        and only the first knob's third row said "Width". */
                    if (! lean)
                        levelScratch.insert (0, native ? "width " : "W ");

                    ring = native ? d700RingFor (law, *placed, low, high, box.topology.faderLaw)
                                  : mcuRingFor (law, *placed, low, high, box.topology.faderLaw);
                }
                else
                {
                    levelScratch.assign (! present ? (native ? "no send" : "none") : "mono");
                }

                const auto own = colourFromHex (textAt (at, paging.aimColourAt)).value_or (neutralLight);
                const auto share = out ? pageOffLight : 1.0;
                colour = Rgb { static_cast<int> (std::lround (own.red * share)),
                               static_cast<int> (std::lround (own.green * share)),
                               static_cast<int> (std::lround (own.blue * share)) };
            }
            else if (strip.control >= 0 && paging.page == Page::fx)
            {
                /*  A PLUGIN PARAMETER (2026-09-26): its name as the plugin
                    gives it - the seven-character one on an MCU - and its
                    value in the plugin's own words; its ring from the centre
                    when its middle is its rest; the surround in the insert's
                    colour, so two inserts a page apart are told apart. */
                const auto name = textAt (at, strip.paramAt + (native ? "name" : "shortName"));
                const auto fallback = textAt (at, strip.paramAt + "name");
                labelScratch.assign (! name.empty() ? name
                                     : ! fallback.empty() ? fallback
                                                          : "p" + std::to_string (strip.control + 1));
                levelScratch.assign (textAt (at, strip.fxTextAt));

                if (const auto value = numberAt (at, strip.controlAt))
                {
                    const auto bipolar = flagAt (at, strip.paramAt + "bipolar");
                    ring = native ? d700ParameterRing (*value, bipolar) : mcuParameterRing (*value, bipolar);
                }

                colour = rgbOf (audio::eqColours[static_cast<std::size_t> (paging.fxInsert % 6)], 1.0);
            }
            else if (strip.control >= 0 && paging.page == Page::loop)
            {
                /*  THE TAKE (Phase 9c): a point says where it stands and rings
                    there in the take; the slide says how long the loop is and
                    rings at its middle; the level reads as a send's. The cue's
                    own colour, dimmed while there is no closed take to loop. */
                const auto& words = loopControls[static_cast<std::size_t> (strip.control)];
                labelScratch.assign (native ? words.label : words.shortLabel);

                const auto in = numberAt (at, paging.loopInAt).value_or (0.0);
                const auto out = numberAt (at, paging.loopOutAt).value_or (0.0);
                const auto length = numberAt (at, paging.loopLengthAt).value_or (0.0);
                const auto noLoop = ! (length > 0.0);

                switch (static_cast<LoopControl> (strip.control))
                {
                    case LoopControl::in:
                        secondsText (in, ! native, levelScratch);
                        ring = native ? d700PositionRing (in, length) : mcuPositionRing (in, length);
                        break;

                    case LoopControl::out:
                        secondsText (out, ! native, levelScratch);
                        ring = native ? d700PositionRing (out, length) : mcuPositionRing (out, length);
                        break;

                    case LoopControl::slide:
                        secondsText (std::max (0.0, out - in), ! native, levelScratch);
                        ring = native ? d700PositionRing ((in + out) / 2.0, length)
                                      : mcuPositionRing ((in + out) / 2.0, length);
                        break;

                    case LoopControl::level:
                        if (const auto value = numberAt (at, strip.controlAt))
                        {
                            valueText (Law::level, *value, ! native, levelScratch);
                            ring = native ? d700RingFor (Law::level, *value, faderSilenceDb, faderLoudestDb,
                                                         box.topology.faderLaw)
                                          : mcuRingFor (Law::level, *value, faderSilenceDb, faderLoudestDb,
                                                        box.topology.faderLaw);
                        }
                        break;
                }

                //  Nothing to loop yet: the points say so rather than nought.
                if (noLoop && static_cast<LoopControl> (strip.control) != LoopControl::level)
                    levelScratch.assign (native ? "no loop yet" : "none");

                const auto own = colourFromHex (textAt (at, paging.aimColourAt)).value_or (neutralLight);
                const auto share = noLoop ? pageOffLight : 1.0;
                colour = Rgb { static_cast<int> (std::lround (own.red * share)),
                               static_cast<int> (std::lround (own.green * share)),
                               static_cast<int> (std::lround (own.blue * share)) };
            }
            else if (paging.page == Page::fx && paging.fxNone && &strip == &box.strips.front())
            {
                //  A cue with no insert in says so, on the first rotary.
                labelScratch.assign (native ? "no FX in" : "no FX");
            }
            else if (paging.page == Page::loop && paging.loopNone && &strip == &box.strips.front())
            {
                //  A cue with no take - not a mic cue, or its channel records nothing - says so.
                labelScratch.assign ("no take");
            }

            if (native)
            {
                if (changed (strip.rows[0], labelScratch))
                    send (port, d700DisplayRow (element, 0, labelScratch));

                if (changed (strip.rows[1], levelScratch))
                    send (port, d700DisplayRow (element, 1, levelScratch));

                /*  THE THIRD ROW NAMES THE PAGE on the first rotary - "EQ",
                    "EQ 1/2", "EQ out" while the cue's whole EQ is out - and the
                    cue on the others, so a glance says whose EQ this is. */
                pageScratch.clear();

                const auto sayNone = &strip == &box.strips.front()
                                       && ((paging.page == Page::fx && paging.fxNone)
                                           || (paging.page == Page::loop && paging.loopNone));

                if (strip.control >= 0 || sayNone)
                {
                    if (paging.page == Page::fx && &strip == &box.strips.front())
                    {
                        //  Which insert, and which of its pages: "Verb 1/3"; "FX" with none.
                        pageScratch.assign (paging.fxNone ? std::string ("FX") : paging.fxTitle);
                    }
                    else if (&strip == &box.strips.front())
                    {
                        const auto eqOut = paging.page == Page::eq
                                             && soleAt (at, paging.eqOnAt) != nullptr && ! flagAt (at, paging.eqOnAt);
                        const auto dynOut = paging.page == Page::dyn
                                              && soleAt (at, paging.dynOnAt) != nullptr && ! flagAt (at, paging.dynOnAt);
                        pageScratch.assign (paging.page == Page::send ? "Send"
                                            : paging.page == Page::loop ? "Loop"
                                            : paging.page == Page::pan ? "Pan"
                                            : paging.page == Page::width ? "Width"
                                            : paging.page == Page::dyn ? (dynOut ? "Dyn out" : "Dyn")
                                            : eqOut ? "EQ out" : "EQ");

                        if (! eqOut && ! dynOut && paging.count > 1)
                        {
                            pageScratch.push_back (' ');
                            pageScratch.append (std::to_string (paging.index + 1));
                            pageScratch.push_back ('/');
                            pageScratch.append (std::to_string (paging.count));
                        }
                    }
                    else if (const auto& shortName = textAt (at, paging.aimShortAt); ! shortName.empty())
                    {
                        pageScratch.assign (shortName);
                    }
                    else if (const auto& longName = textAt (at, paging.aimNameAt); ! longName.empty())
                    {
                        pageScratch.assign (longName);
                    }
                    else
                    {
                        pageScratch.assign (textAt (at, paging.aimAutoAt));
                    }
                }

                if (changed (strip.rows[2], pageScratch))
                    send (port, d700DisplayRow3 (element, pageScratch));

                if (ring.value != strip.ring || ring.mode != strip.ringMode)
                {
                    send (port, d700Ring (element, ring.value, ring.mode));
                    strip.ring = ring.value;
                    strip.ringMode = ring.mode;
                }
            }
            else
            {
                if (changed (strip.rows[0], labelScratch))
                    send (port, lcdCell (sysexIdOn (box, port), 0, element, labelScratch));

                if (changed (strip.rows[1], levelScratch))
                    send (port, lcdCell (sysexIdOn (box, port), 1, element, levelScratch));

                if (ring.value != strip.ring || ring.mode != strip.ringMode)
                {
                    send (port, ringMcu (element, ring.value, ring.mode, false));
                    strip.ring = ring.value;
                    strip.ringMode = ring.mode;
                }
            }

            if (box.topology.hasRgb)
                paintColour (port, vpotNote + element, strip, colour, tick);
        }

        /*  THE METER, AFTER THE FADER (SurfaceProfile.h, `meterStepsDb`): the
            loudest the strip's run sent since the last message, every
            `meterEveryTicks` while the strip sounds, and dark once when it
            stops. A run starts with the peak hold cleared, so a clip does not
            wear the loudest moment of the one before it. */
        void paintMeter (const std::string& port, int element, Strip& strip, std::string_view word,
                         std::int64_t tick)
        {
            const auto sounding = ! strip.holderId.empty()
                               && (word == "playing" || word == "held" || word == "stopping" || word == "closing");

            if (! sounding)
            {
                darkMeter (port, element, strip);
                return;
            }

            if (strip.meterFor != strip.holderId)
            {
                strip.meterFor = strip.holderId;
                send (port, meterClearPeak (element));
            }

            if (const auto db = numberAt (published.get(), strip.meterAt); db.has_value())
                strip.meterPeak = std::max (strip.meterPeak, *db);

            if (tick - strip.meterSentAt < meterEveryTicks)
                return;

            const auto step = meterStepFor (strip.meterPeak);
            send (port, meter (element, step));

            strip.meterStep = step;
            strip.meterSentAt = tick;
            strip.meterPeak = meterSilentDb;
        }

        //  Dark once, its peak hold cleared, when nothing is there to meter.
        void darkMeter (const std::string& port, int element, Strip& strip)
        {
            strip.meterPeak = meterSilentDb;
            strip.meterFor.clear();

            if (strip.meterStep != 0)
            {
                send (port, meter (element, 0));
                send (port, meterClearPeak (element));
                strip.meterStep = 0;
            }
        }

        /*  A DCA STRIP'S METER (namespace draft §128, the author 2026-11-03,
            reading the X-Touch's: "could the DCA also show signal?"). What its
            ring is made of (§38, DcaColour.h), as a level:
              * WHILE ANYTHING UNDER IT SOUNDS, the loudest sounding member's
                meter, after its fader - the run its ring moves with - by the
                sampler strips' law (`meterStepsDb`);
              * WITH PICTURES ONLY, how bright the brightest of them is, as the
                share of the steps it fills, and NEVER UNDER ONE LIT STEP: a
                picture up but see-through still says it is up (the author's);
              * with nothing up, dark.
            Sent every `meterEveryTicks` as the sampler strips' are, since a
            Mackie meter falls by itself; one peak hold for the DCA, cleared
            when it starts to show something. */
        void paintDcaMeter (const std::string& port, int element, Strip& strip, std::int64_t tick)
        {
            const auto& lights = dcaLightsNow();
            const auto found = strip.dcaId.empty() ? lights.end() : lights.find (strip.dcaId);

            if (found == lights.end())
            {
                darkMeter (port, element, strip);
                return;
            }

            if (strip.meterFor != strip.dcaId)
            {
                strip.meterFor = strip.dcaId;
                send (port, meterClearPeak (element));
            }

            const auto& light = found->second;

            if (! light.loudestRun.empty())
                if (const auto db = numberAt (published.get(), "/godot/run/" + light.loudestRun + "/meter"); db.has_value())
                    strip.meterPeak = std::max (strip.meterPeak, *db);

            if (tick - strip.meterSentAt < meterEveryTicks)
                return;

            const auto steps = static_cast<double> (meterStepsDb.size());
            const auto step = ! light.loudestRun.empty()
                                ? meterStepFor (strip.meterPeak)
                                : std::max (1, static_cast<int> (std::lround (std::clamp (light.pictureLight, 0.0, 1.0) * steps)));

            send (port, meter (element, step));

            strip.meterStep = step;
            strip.meterSentAt = tick;
            strip.meterPeak = meterSilentDb;
        }

        /*  THE COLOUR AT THE BRIGHTNESS ITS SOUND'S MOVEMENT GIVES IT - see
            the `pulse` numbers in SurfaceProfile.h. An envelope the tree does
            not have yet leaves the colour as it is. */
        static Rgb pulsed (Rgb colour, Strip& strip, const std::string& envelopeText)
        {
            const auto envelope = osc::parseDouble (envelopeText);

            if (! envelope.has_value())
                return colour;

            if (strip.pulseFor != strip.holderId)
            {
                strip.pulseFor = strip.holderId;
                strip.pulseLevel = *envelope;
                strip.pulseAverage = *envelope;
                strip.pulseSpread = pulseScaleLeastDb / pulseSpreadsForFull;
                strip.pulseShown = 0.0;
            }

            //  One-pole means over their seconds of ticks: the level, a faster one, and how far it strays.
            const auto rate = static_cast<double> (TickClock::rateHz);
            const auto mean = [rate] (double& into, double value, double seconds)
            {
                into += (value - into) / std::max (1.0, seconds * rate);
            };

            mean (strip.pulseLevel, *envelope, pulseLevelSeconds);
            mean (strip.pulseAverage, *envelope, pulseAverageSeconds);

            const auto height = *envelope - strip.pulseAverage;
            mean (strip.pulseSpread, std::abs (height), pulseSpreadSeconds);

            //  THE LEVEL'S SHARE: where the long average sits between the floor and the ceiling.
            const auto level = std::clamp ((strip.pulseLevel - pulseLevelFloorDb)
                                              / (pulseLevelCeilingDb - pulseLevelFloorDb), 0.0, 1.0);

            //  THE MOVEMENT'S: steady in the middle, a hit at the top, a dip at the bottom.
            const auto full = std::clamp (pulseSpreadsForFull * strip.pulseSpread, pulseScaleLeastDb, pulseScaleMostDb);
            const auto movement = std::clamp (0.5 + 0.5 * height / full, 0.0, 1.0);

            const auto now = pulseFloor + (1.0 - pulseFloor)
                                            * (pulseLevelShare * level + (1.0 - pulseLevelShare) * movement);

            //  Up at once, down at the release: a flash outlives the rate limit.
            strip.pulseShown = std::max (now, strip.pulseShown - pulseReleasePerTick);

            const auto scale = [&strip] (int component)
            {
                return static_cast<int> (std::lround (static_cast<double> (component) * strip.pulseShown));
            };

            return Rgb { scale (colour.red), scale (colour.green), scale (colour.blue) };
        }

        /*  COLOUR, QUANTISED, RATE-LIMITED AND RE-ASSERTED (§16.6): written
            when it moved a visible step, never more often than
            `colourIntervalTicks` apart on one element, and written again every
            `idleColourReassertTicks` unchanged - the firmware's idle animation
            takes an undriven LED back. */
        void paintColour (const std::string& port, int note, Strip& strip, Rgb colour, std::int64_t tick)
        {
            /*  A VISIBLE STEP IS JUDGED ON THE COLOUR AS SEEN, before the
                LEDs' shaping squeezes the dim end together. */
            const auto levels = colourLevels (colour);
            const auto since = tick - strip.colourTick;

            const auto due = ! strip.colourKnown || levels != strip.colourLevel
                             || since >= idleColourReassertTicks;

            /*  ONCE ON A PAGE CHANGE the rate limit lets it through (namespace
                draft §30.5): the hand that pressed EQ waited up to a hundred
                milliseconds for the band colours otherwise. The page's first
                paint uses the pass whether or not it sends - a colour the
                rotary already wears is not sent again. */
            const auto prompt = std::exchange (strip.colourPrompt, false);

            if (! due || (since < colourIntervalTicks && ! prompt))
                return;

            sendColour (port, note, forTheLeds (colour));
            strip.colourKnown = true;
            strip.colourLevel = levels;
            strip.colourTick = tick;
        }

        //======================================================================
        midi::MidiSink& sink;
        SurfaceTable& table;
        int pageAskSeen = 0;                // the window's last page ask acted on (170, BSW)
        SurfaceBridge::BindingHooks hooks;

        std::vector<Surface> surfaces;

        /*  WHICH PORT IS WHOSE. Written by `declare` on the tick thread under
            `inboxLock`; read under it by `arrived`, and without it by the
            tick thread, which is its only writer. */
        std::vector<Owned> owners;

        std::vector<Event> owed;
        std::shared_ptr<const tree::TreeSnapshot> published;
        std::atomic<std::size_t> refused { 0 };

        /*  EVERY DCA'S LIGHT (namespace draft §38, WR), worked out once for
            the snapshot it was read from - not once per strip. */
        std::shared_ptr<const tree::TreeSnapshot> dcaLightsFrom;
        std::map<std::string, DcaLight> dcaLightCache;

        const std::map<std::string, DcaLight>& dcaLightsNow()
        {
            if (dcaLightsFrom != published)
            {
                dcaLightsFrom = published;
                dcaLightCache = published != nullptr ? dcaLights (*published) : std::map<std::string, DcaLight> {};
            }

            return dcaLightCache;
        }

        /*  AND THE MARKS PLAYING UNDER EACH (namespace draft §50), what the
            knob above a DCA strip reads and writes - once per snapshot, as the
            lights are. */
        std::shared_ptr<const tree::TreeSnapshot> dcaMarksFrom;
        std::map<std::string, std::vector<DcaMark>> dcaMarkCache;

        const std::map<std::string, std::vector<DcaMark>>& dcaMarksNow()
        {
            if (dcaMarksFrom != published)
            {
                dcaMarksFrom = published;
                dcaMarkCache = published != nullptr ? dcaMarksUnder (*published)
                                                    : std::map<std::string, std::vector<DcaMark>> {};
            }

            return dcaMarkCache;
        }

        /*  AND WHAT IS ASSIGNED TO EACH (§39), which reads the whole tree: so
            once per show change, by the document's revision, and not per
            snapshot. */
        /*  THE REVISION IS A NUMBER (`document/revision`, h): read as text it
            was always empty, and the letters were worked out once and never
            again - a cue marked after the desk first drew stayed unsaid. Found
            by the knob's cases (namespace draft §50), which start from them. */
        std::int64_t dcaContentsAt = -2;
        std::map<std::string, DcaContents> dcaContentCache;

        const std::map<std::string, DcaContents>& dcaContentsNow()
        {
            const auto revision = published != nullptr
                                    ? static_cast<std::int64_t> (numberAt (published.get(), "/godot/document/revision")
                                                                   .value_or (-1.0))
                                    : std::int64_t { -1 };

            if (revision != dcaContentsAt)
            {
                dcaContentsAt = revision;
                dcaContentCache = published != nullptr ? dcaContents (*published)
                                                       : std::map<std::string, DcaContents> {};
            }

            return dcaContentCache;
        }

        std::string roleScratch;
        bool tableMoved = false;

        std::string levelScratch;
        std::string laneName;           // a flipped fader's lane, by name (§34)
        std::string labelScratch;
        std::string pageScratch;
        midi::Bytes colourScratch;

        //  The screens a paint holds back until its lights have gone (`releaseScreens`).
        bool holdingScreens = false;
        std::vector<std::pair<const std::string*, midi::Bytes>> screens;

        std::mutex inboxLock;
        std::vector<Inbound> inbox;
        std::vector<Inbound> draining;
    };

    //==========================================================================
    SurfaceBridge::SurfaceBridge (midi::MidiSink& sink, SurfaceTable& table)
        : impl (std::make_unique<State> (sink, table))
    {
    }

    SurfaceBridge::~SurfaceBridge() = default;

    void SurfaceBridge::portsRebound (const std::vector<std::string>& portIds)
    {
        auto& s = *impl;

        for (auto& box : s.surfaces)
        {
            const auto isAnew = [&portIds] (const State::Bank& bank)
            {
                return ! bank.port.empty() && std::find (portIds.begin(), portIds.end(), bank.port) != portIds.end();
            };

            if (std::none_of (box.banks.begin(), box.banks.end(), isAnew))
                continue;

            /*  A LINE OF IT, AND NOT ITS NEIGHBOURS (audit 2026-12-27, process-5;
                proofread 2026-12-28, C3): an extension's cable let go of what the
                master's hands held, from here, before the declaration that spares
                them was read. A D700's two ports are one unit, and go together. */
            if (box.profile != Profile::d700
                  && std::any_of (box.banks.begin(), box.banks.end(), [&] (const State::Bank& bank) { return ! bank.port.empty() && ! isAnew (bank); }))
            {
                for (std::size_t line = 0; line < box.banks.size(); ++line)
                    if (isAnew (box.banks[line]))
                    {
                        s.oweLine (box, line);
                        box.banks[line].repaint = true;

                        //  The first line's is the surface's.
                        if (line == 0)
                            box.serial.clear();
                    }

                continue;
            }

            /*  WHAT WAS BEHIND THE PORT HAS GONE, whatever comes now: its hands
                are let go of, its serial forgotten, and a surface connected
                after the declaration that follows is asked who it is and
                painted whole - which `declare` carries over from here when the
                shape is the same. */
            s.owe (box);
            box.serial.clear();
            box.repaint = true;
        }
    }

    bool SurfaceBridge::declare (std::vector<SurfaceSpec> specs, const PortStates& portState)
    {
        auto& s = *impl;
        auto moved = false;

        std::vector<State::Surface> next;
        next.reserve (specs.size());

        /*  THE PORTS CLAIMED, in declaration order: a port carries one
            surface, and the first to name it has it. Two surfaces driving the
            same motors would fight each other and the hand. */
        std::vector<State::Owned> claimed;

        for (auto& spec : specs)
        {
            State::Surface box;
            box.id = spec.id;
            box.origin = "surface:" + spec.id;
            box.word = spec.profile;
            box.profile = profileFor (spec.profile);
            box.topology = box.profile.has_value() ? topologyOf (*box.profile) : Topology {};
            box.enabled = spec.enabled;
            box.channel = spec.channel;
            box.firstNote = spec.firstNote;
            box.padNotes = padNotes (spec.firstNote, spec.channel, spec.ports, spec.claims, spec.strips.size());

            box.strips.reserve (spec.strips.size());

            for (const auto& stripId : spec.strips)
                box.strips.push_back (State::stripFor (stripId));

            //------------------------------------------------------------------
            //  Whether it can be talked to tonight, and if not, why not.
            if (! box.profile.has_value())
            {
                box.problem = "the profile \"" + spec.profile + "\" is not one Go.dot can drive";
            }
            else if (*box.profile == Profile::virtualPanel)
            {
                box.connected = true;
            }
            else if (! box.enabled)
            {
                box.problem = "it is switched off in the show";
            }
            else if (std::all_of (spec.ports.begin(), spec.ports.end(),
                                  [] (const std::string& port) { return port.empty() || port == unsetPort; }))
            {
                const auto word = std::string (profileWord (*box.profile));
                box.problem = std::string (*box.profile == Profile::mcu ? "an " : "a ") + word
                            + " surface needs its ports: none is declared";
            }
            else
            {
                auto works = 0;

                for (std::size_t bank = 0; bank < spec.ports.size(); ++bank)
                {
                    /*  A LINE WITH NO PORT YET (§172, BTC) keeps its place and
                        its faders' - the strips after it stay on the lines
                        they were on - and is sent nothing and heard on no
                        port. It is no fault of the lines that have one, which
                        go on working: the window says which line waits. */
                    if (spec.ports[bank] == unsetPort)
                    {
                        box.banks.emplace_back();
                        continue;
                    }

                    const auto& port = spec.ports[bank];
                    const auto found = portState ? portState (port) : PortState {};
                    const auto name = "the port \"" + (found.name.empty() ? port : found.name) + "\"";

                    State::Bank carried;
                    carried.port = carried.declared = port;

                    //  A plain Mackie's extension answers to its own id (BTD).
                    if (*box.profile == Profile::mcu && bank > 0)
                        carried.sysexId = extenderDeviceId;

                    box.banks.push_back (std::move (carried));

                    std::string trouble;

                    const auto owner = std::find_if (claimed.begin(), claimed.end(),
                                                     [&port] (const State::Owned& claim)
                                                     { return claim.port == port; });

                    if (owner != claimed.end())
                    {
                        trouble = owner->surface == next.size() ? name + " is named twice"
                                                                : name + " already carries another surface";
                    }
                    else
                    {
                        State::Owned claim;
                        claim.port = port;
                        claim.surface = next.size();
                        claim.bank = bank;

                        claim.pads = box.profile == Profile::midiPads;

                        //  A pad surface's notes a binding or a trigger has taken, on this port (§162).
                        if (box.profile == Profile::midiPads)
                            for (const auto& taken : spec.claims)
                                if (taken.port.empty() || taken.port == port)
                                    claim.claims.push_back (taken);

                        if (! found.bound)
                            trouble = name + " has no device behind it";
                        else if (! found.rx)
                            trouble = name + " has rx turned off";
                        else if (! found.tx)
                            trouble = name + " has tx turned off";

                        claim.works = trouble.empty();
                        claimed.push_back (std::move (claim));
                    }

                    /*  EACH LINE FOR ITSELF (BXQ; audit 2026-12-26, B44): one
                        that cannot be reached keeps its place and its faders',
                        as one with no port yet does, and is sent nothing - and
                        the others go on. An extension on its own cable going
                        missing had taken the master's GO and Esc with it. */
                    if (trouble.empty())
                        ++works;
                    else
                        box.banks.back().port.clear();

                    if (box.problem.empty())
                        box.problem = std::move (trouble);
                }

                box.connected = works > 0;
            }

            //------------------------------------------------------------------
            /*  WHAT CARRIES OVER from the declaration before. The same surface,
                connected before and after, drawn the same way, keeps everything
                - its caches, its hands, its serial - so a show edit repaints
                nothing. Anything else starts again: what its hands held is let
                go, and a surface that is connected now is painted whole. */
            const auto previous = std::find_if (s.surfaces.begin(), s.surfaces.end(),
                                                [&box] (const State::Surface& old)
                                                { return ! old.id.empty() && old.id == box.id; });

            if (previous != s.surfaces.end())
            {
                if (previous->connected && box.connected && State::sameShape (*previous, box))
                {
                    const auto lines = std::move (box.banks);
                    box.strips = std::move (previous->strips);
                    box.banks = std::move (previous->banks);
                    box.repaint = previous->repaint;
                    box.serial = previous->serial;
                    box.lastStop = previous->lastStop;
                    box.padCounter = previous->padCounter;

                    /*  AND ITS PAGE: every unlocked turn of a rotary is an
                        edit to the show, which declares again - a page that
                        did not carry over would close at the first detent. */
                    box.paging = std::move (previous->paging);

                    //  AND ITS FADER BANK (§127), which the same shape still has.
                    box.view = previous->view;
                    box.rebank = previous->rebank;
                    box.digits = std::move (previous->digits);
                    box.bankLeftLed = previous->bankLeftLed;
                    box.bankRightLed = previous->bankRightLed;

                    /*  A LINE THAT WENT, OR CAME BACK, AND THE OTHERS AS THEY WERE
                        (audit 2026-12-27, process-5): the master's bank on view
                        and what its hands hold are its own, and an extension's
                        cable had taken both. */
                    for (std::size_t line = 0; line < box.banks.size(); ++line)
                    {
                        if (box.banks[line].port == lines[line].port)
                            continue;

                        if (lines[line].port.empty())
                        {
                            s.oweLine (box, line);
                            box.banks[line].port.clear();

                            //  A page opened from there is shut from the first line now.
                            if (box.paging.bank == line)
                                box.paging.bank = 0;
                        }
                        else
                        {
                            box.banks[line] = lines[line];
                            box.banks[line].repaint = true;
                        }
                    }

                    /*  AND ITS DIAL (audit 2026-12-26, B130): where it was, what
                        was left of a detent, and its colour. Each number a dial
                        writes is an edit that declares again, and the next
                        position then said only where it was: half the turn lost. */
                    box.dialSteps = previous->dialSteps;
                    box.dialRest = previous->dialRest;
                    box.dialAt = previous->dialAt;
                    box.dialPart = previous->dialPart;
                    box.dialRecentre = previous->dialRecentre;
                    box.dialColourKnown = previous->dialColourKnown;
                    box.dialColourLevel = previous->dialColourLevel;
                    box.dialColourTick = previous->dialColourTick;

                    /*  A PAD HELD WHILE THE NOTES MOVED UNDER IT (audit 2026-12-26,
                        B132) - a binding or a trigger took one - is let go of now:
                        its own note plays another strip from here, or none, and
                        its release would be heard on that one, or not at all.
                        One whose own note stayed plays on under the finger (audit
                        2026-12-27, process-7). */
                    const auto noteOf = [] (const std::vector<int>& notes, std::size_t at) { return at < notes.size() ? notes[at] : -1; };

                    for (std::size_t at = 0; at < box.strips.size(); ++at)
                        if (noteOf (previous->padNotes, at) != noteOf (box.padNotes, at))
                            if (auto& strip = box.strips[at]; strip.padOrder > 0)
                            {
                                strip.padOrder = 0;
                                s.owed.push_back (commandFrom (box.origin, "strip.release",
                                                                      { osc::Value::string (strip.id) }));
                            }
                }
                else
                {
                    s.owe (*previous);
                    box.repaint = box.connected;

                    if (previous->connected && box.connected)
                        box.serial = previous->serial;
                }

                previous->id.clear();       // matched: not forgotten below
            }
            else
            {
                box.repaint = box.connected;
            }

            if (! box.connected)
                box.serial.clear();

            SurfaceTable::Status status;
            status.connected = box.connected;
            status.problem = box.problem;
            status.serial = box.serial;
            moved = s.table.set (box.id, status) || moved;
            s.publishPage (box);

            next.push_back (std::move (box));
        }

        //  The surfaces the show no longer declares let go, and are forgotten.
        for (auto& old : s.surfaces)
            if (! old.id.empty())
            {
                s.owe (old);
                s.table.forget (old.id);
                moved = true;
            }

        for (auto& claim : claimed)
            claim.hears = claim.works && next[claim.surface].connected;

        {
            const std::lock_guard<std::mutex> lock { s.inboxLock };
            s.owners = std::move (claimed);
        }

        s.surfaces = std::move (next);
        return moved;
    }

    //==========================================================================
    std::vector<int> padNotes (int firstNote, int channel, const std::vector<std::string>& ports,
                               const std::vector<PadClaim>& claims, std::size_t count)
    {
        const auto taken = [&] (int note)
        {
            return std::any_of (claims.begin(), claims.end(), [&] (const PadClaim& claim)
            {
                return claim.note == note
                         && (claim.channel == 0 || channel == 0 || claim.channel == channel)
                         && (claim.port.empty() || std::find (ports.begin(), ports.end(), claim.port) != ports.end());
            });
        };

        std::vector<int> notes;

        for (auto note = std::max (firstNote, 0); note <= 127 && notes.size() < count; ++note)
            if (! taken (note))
                notes.push_back (note);

        return notes;
    }

    bool claimTakes (const std::vector<PadClaim>& claims, const std::string& port, const midi::Bytes& message)
    {
        if (message.size() < 2)
            return false;

        const auto status = message[0] & 0xF0;

        if (status != 0x80 && status != 0x90 && status != 0xA0)
            return false;

        const auto channel = (message[0] & 0x0F) + 1;
        const auto note = message[1] & 0x7F;

        return std::any_of (claims.begin(), claims.end(), [&] (const PadClaim& claim)
        {
            return claim.note == note && (claim.channel == 0 || claim.channel == channel)
                     && (claim.port.empty() || claim.port == port);
        });
    }

    bool SurfaceBridge::arrived (const std::string& portId, const midi::Bytes& message)
    {
        auto& s = *impl;
        const std::lock_guard<std::mutex> lock { s.inboxLock };

        for (const auto& owner : s.owners)
        {
            if (owner.port != portId)
                continue;

            /*  A PAD A BINDING OR A TRIGGER HAS TAKEN (§162) is not the
                surface's: the binding, the trigger and the patches hear it. */
            if (! owner.claims.empty() && claimTakes (owner.claims, portId, message))
                return false;

            /*  OWNED EITHER WAY, so no trigger fires on a surface's traffic;
                queued only when the surface is heard, and never a real-time
                byte - a clock or an active sensing means nothing here. */
            if (owner.hears && ! message.empty() && message.front() < firstRealTime
                && s.inbox.size() < inboxLimit)
                s.inbox.push_back ({ portId, message });

            return true;
        }

        return false;
    }

    bool SurfaceBridge::beforeTick (const Submit& submit, std::int64_t tick)
    {
        auto& s = *impl;
        s.tableMoved = false;

        static const Submit nowhere = [] (Event) { return true; };
        const auto& to = submit ? submit : nowhere;

        //  What surfaces that went away still owed, first.
        for (auto& event : s.owed)
            to (std::move (event));

        s.owed.clear();

        s.followTouches (to);

        {
            const std::lock_guard<std::mutex> lock { s.inboxLock };
            std::swap (s.inbox, s.draining);
        }

        for (const auto& in : s.draining)
            s.handle (in, to, tick);

        s.draining.clear();

        s.flushWrites (to);
        s.flushPageWrites (to, tick);
        s.flushDialWrites (to);
        s.flushKnobWrites (to, tick);
        s.flushPanRides (to, tick);
        return s.tableMoved;
    }

    void SurfaceBridge::afterTick (std::shared_ptr<const tree::TreeSnapshot> snapshot,
                                   const tree::TouchTable& touches, std::int64_t tick)
    {
        auto& s = *impl;
        s.published = std::move (snapshot);

        if (s.published == nullptr)
            return;

        s.followPageAsked();

        /*  ONLY A MACKIE SURFACE IS SHOWN ANYTHING: a pad controller has
            nothing to show here, and the virtual panel draws itself. */
        for (auto& box : s.surfaces)
            if (box.connected && box.enabled && box.isMackie())
                s.paint (box, touches, tick);
    }

    std::size_t SurfaceBridge::refusedSysEx() const noexcept
    {
        return impl->refused.load (std::memory_order_relaxed);
    }

    void SurfaceBridge::bindTo (BindingHooks hooks)
    {
        impl->hooks = std::move (hooks);
    }

    bool SurfaceBridge::learnsThroughStrips (const std::string& portId) const
    {
        const std::lock_guard<std::mutex> lock { impl->inboxLock };

        return std::any_of (impl->owners.begin(), impl->owners.end(),
                            [&portId] (const State::Owned& owner) { return owner.port == portId && ! owner.pads; });
    }
}

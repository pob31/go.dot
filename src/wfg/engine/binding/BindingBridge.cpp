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

#include <wfg/engine/binding/BindingBridge.h>

#include <wfg/engine/clock/TickClock.h>
#include <wfg/engine/command/Command.h>
#include <wfg/engine/command/CommandRegistry.h>
#include <wfg/engine/surface/SurfaceProfile.h>
#include <wfg/engine/tree/Node.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <mutex>
#include <optional>
#include <set>
#include <string_view>
#include <utility>
#include <vector>

namespace wfg::binding
{
    namespace
    {
        constexpr double tickSeconds = 1.0 / static_cast<double> (TickClock::rateHz);

        //  Below this a push or a difference is none.
        constexpr double nothing = 1.0e-12;

        /*  WHAT THE INPUT THREADS HEARD OF ONE BINDING since the last tick: the
            latest place of an absolute or a rate control, and the lowest and
            highest it passed through - a fader swept across the value inside
            one tick has crossed it, though only its last place is written -
            and the steps of a relative one summed. */
        struct Heard
        {
            std::optional<double> input;
            double low = 0.0;
            double high = 0.0;
            int steps = 0;

            /*  The MIDI port its place came in on (A44): a binding may listen
                on any, and a push is let go of when the port it came from
                loses its input. */
            std::string port;

            /*  A COMMAND BINDING'S BUTTON (§162): how many presses, and whether
                it was down after the last thing heard - known only from a
                control that says when it is let go. */
            int presses = 0;
            std::optional<bool> down;
            bool saysRelease = false;

            void take (double place) noexcept
            {
                low = input.has_value() ? std::min (low, place) : place;
                high = input.has_value() ? std::max (high, place) : place;
                input = place;
            }
        };

        /*  A 14-BIT PAIR'S TWO HALVES AS LAST HEARD: the coarse on the
            binding's number, the fine on the number plus 32. A coarse value
            clears the fine, as MIDI says it does, so a box that sends only the
            coarse half still moves the whole range. */
        struct Pair
        {
            int coarse = 0;
            int fine = 0;
        };

        /*  A RUN THAT HAS STARTED AND NOT FINISHED (AQY): its pre-wait, its
            action, a stop not yet landed, its post-wait. `armed` and
            `preparing` are a run made ready ahead of a GO, which nothing that
            asks whether a cue is running counts (PRD §3.12). */
        bool isGoing (std::string_view state) noexcept
        {
            return state == "waiting" || state == "playing" || state == "stopping" || state == "postWait";
        }

        const std::string& textAt (const tree::TreeSnapshot& snapshot, const std::string& address)
        {
            static const std::string none;
            const auto* node = snapshot.find (address);

            if (node == nullptr || node->values.size() != 1 || ! node->values.front().isString())
                return none;

            return node->values.front().getString();
        }

        /*  WHAT A BINDING MOVES, read off the tree: its range and unit, whether
            it is a whole number, and where it is. Only a number one value wide
            that may be written and read; anything else is moved by nothing. */
        struct Target
        {
            TargetRange range;
            std::optional<double> current;
        };

        std::optional<Target> targetOf (const tree::TreeSnapshot& snapshot, const std::string& address)
        {
            const auto* node = snapshot.find (address);

            if (node == nullptr || node->access != tree::Access::readWrite || node->typeTags.size() != 1)
                return std::nullopt;

            const auto tag = node->typeTags.front();

            if (tag != 'i' && tag != 'h' && tag != 'f' && tag != 'd')
                return std::nullopt;

            Target target;
            target.range.integer = tag == 'i' || tag == 'h';
            target.range.hasMinimum = node->hasMinimum();
            target.range.minimum = node->minimum();
            target.range.hasMaximum = node->hasMaximum();
            target.range.maximum = node->maximum();
            target.range.unit = node->unit();

            if (const auto value = node->soleValue(); value.has_value() && value->isNumber() && ! value->isNonFinite())
                target.current = value->asDouble();

            return target;
        }

        Event writeOf (const Binding& binding, const std::string& address, double value, bool integer)
        {
            constexpr auto lowest = static_cast<double> (std::numeric_limits<std::int32_t>::min());
            constexpr auto highest = static_cast<double> (std::numeric_limits<std::int32_t>::max());

            Event event;
            event.origin = "binding:" + binding.id;
            event.command = "node.set";
            event.args = { osc::Value::string (address),
                           integer ? osc::Value::int32 (static_cast<std::int32_t> (std::lround (std::clamp (value, lowest, highest))))
                                   : osc::Value::float64 (value) };
            return event;
        }

        /*  WHAT LEARN HEARD (ARD): a MIDI control - its port, channel, kind and
            number - or an OSC address and the argument that carries a value. */
        struct Learned
        {
            std::string binding;
            bool osc = false;
            std::string port;
            int channel = 1;
            MidiType type = MidiType::controlChange;
            int number = 0;
            std::string address;
            int argument = 0;
        };

        const char* wordOf (MidiType type) noexcept
        {
            switch (type)
            {
                case MidiType::controlChange:   return "controlChange";
                case MidiType::controlChange14: return "controlChange14";
                case MidiType::noteVelocity:    return "noteVelocity";
                case MidiType::pitchBend:       return "pitchBend";
                case MidiType::channelPressure: return "channelPressure";
            }

            return "controlChange";
        }

        /*  THE ROWS IT WRITES, as one `node.setMany` - one record, one undo
            step - by the binding that listened. */
        Event learnedRows (const Learned& learned)
        {
            const auto row = [&learned] (const char* name)
            {
                return osc::Value::string ("/godot/binding/" + learned.binding + "/" + name);
            };

            Event event;
            event.origin = "binding:" + learned.binding;
            event.command = "node.setMany";

            if (learned.osc)
                event.args = { row ("source"), osc::Value::string ("osc"),
                               row ("address"), osc::Value::string (learned.address),
                               row ("argument"), osc::Value::int32 (learned.argument) };
            else
                event.args = { row ("source"), osc::Value::string ("midi"),
                               row ("port"), osc::Value::string (learned.port),
                               row ("channel"), osc::Value::int32 (learned.channel),
                               row ("type"), osc::Value::string (wordOf (learned.type)),
                               row ("number"), osc::Value::int32 (learned.number) };

            return event;
        }

        bool isWide (MidiType type) noexcept
        {
            return type == MidiType::controlChange14 || type == MidiType::pitchBend;
        }

        //  A place on the control's travel as the value it sends: 0..127, or 0..16383 for 14 bits.
        int midiValueOf (MidiType type, double fraction) noexcept
        {
            const auto top = isWide (type) ? 16383.0 : 127.0;
            return static_cast<int> (std::lround (std::clamp (fraction, 0.0, 1.0) * top));
        }

        /*  FEEDBACK'S BYTES (ARC): what the control would send at that value,
            on its channel - the first when it names any. A 14-bit pair is two
            messages, the coarse half first. */
        std::vector<midi::Bytes> feedbackOf (const Binding& binding, int value)
        {
            const auto channel = static_cast<std::uint8_t> (std::clamp (binding.channel, 1, 16) - 1);
            const auto number = static_cast<std::uint8_t> (std::clamp (binding.number, 0, 127));
            const auto low = static_cast<std::uint8_t> (value & 0x7F);
            const auto high = static_cast<std::uint8_t> ((value >> 7) & 0x7F);

            switch (binding.type)
            {
                case MidiType::controlChange:
                    return { { static_cast<std::uint8_t> (0xB0 | channel), number, low } };

                case MidiType::controlChange14:
                    return { { static_cast<std::uint8_t> (0xB0 | channel), number, high },
                             { static_cast<std::uint8_t> (0xB0 | channel), static_cast<std::uint8_t> ((number + 32) & 0x7F), low } };

                case MidiType::noteVelocity:
                    return { { static_cast<std::uint8_t> (0x90 | channel), number, low } };

                case MidiType::pitchBend:
                    return { { static_cast<std::uint8_t> (0xE0 | channel), low, high } };

                case MidiType::channelPressure:
                    return { { static_cast<std::uint8_t> (0xD0 | channel), low } };
            }

            return {};
        }

        /*  WHAT A BINDING IS BOUND TO, as one word: a binding edited to move
            something else, or to move it another way, starts again. */
        std::string shapeOf (const Binding& binding)
        {
            if (binding.control == Control::command)
                return "command " + std::to_string (static_cast<int> (binding.command)) + " " + binding.fromCue
                         + " " + binding.cue;

            const char* control = binding.control == Control::absolute ? "absolute"
                                : binding.control == Control::relative ? "relative" : "rate";
            return binding.targetAddress() + " " + control + " " + binding.cue;
        }

        bool flagAt (const tree::TreeSnapshot* snapshot, const std::string& address)
        {
            if (snapshot == nullptr)
                return false;

            const auto* node = snapshot->find (address);

            if (node == nullptr)
                return false;

            const auto value = node->soleValue();
            return value.has_value() && value->isBool() && value->getBool();
        }

        Event commandOf (const Binding& binding, const char* command, std::vector<osc::Value> args = {})
        {
            Event event;
            event.origin = "binding:" + binding.id;
            event.command = command;
            event.args = std::move (args);
            return event;
        }
    }

    //==========================================================================
    struct BindingBridge::State
    {
        //  The input threads' and the tick's, under `inboxGuard`.
        std::mutex inboxGuard;
        std::shared_ptr<const BindingIndex> heardIndex;
        std::map<std::string, Heard> inbox;
        std::map<std::string, Pair> pairs;
        std::map<std::string, bool> gateDown;   ///< command: a controller's last side of its middle
        std::set<std::string> saidRelease;      ///< command: OSC bindings whose sender has sent a nought
        std::string listeningFor;
        std::optional<Learned> learned;

        //  The tick thread's alone.
        struct Held
        {
            Pickup pickup;
            std::string movedFrom;          ///< absolute: the MIDI port its last place came in on, empty for none
            double deflection = 0.0;        ///< rate: the push it is held at, minus one to one
            bool heldOver = false;          ///< rate: pushed through a double Esc, not yet back at rest
            std::string pushedFrom;         ///< rate: the MIDI port the push came in on, empty for none
            std::optional<double> written;  ///< the value it last wrote
            std::optional<double> ridden;   ///< rate: that value before it was made a whole number
            std::string pressedFrom;        ///< command: the MIDI port the button's press came in on
            bool live = false;
            std::string shape;
            std::optional<int> sent;        ///< feedback: what the control last sent or was sent

            //  command (§162): the button, as the tick last knew it.
            bool down = false;
            bool saysRelease = false;
            std::int64_t pressedAt = 0;
            bool escalated = false;         ///< esc: held into the immediate stop already
            std::optional<std::int64_t> lastEsc;
        };

        std::shared_ptr<const BindingIndex> index;
        std::shared_ptr<const tree::TreeSnapshot> snapshot;
        std::map<std::string, Held> held;
        midi::MidiSink* sink = nullptr;
        std::string listening;
        std::int64_t tick = 0;

        static void arm (Held& held) noexcept
        {
            held.pickup.reset();
            held.deflection = 0.0;
            held.ridden.reset();
            held.heldOver = false;
            held.written.reset();
            held.sent.reset();
            held.down = false;
            held.escalated = false;
            held.lastEsc.reset();
        }

        /*  A PRESS (§162), as the show's own key or button makes it, by the
            binding. Esc is the key's reading of it (PRD §4.4): a second press
            inside the double-stop window is the immediate stop. Pause / Play is
            two commands, as the deck's key is, never a toggle: what the show
            is not. */
        void press (const Binding& binding, Held& state, const Submit& submit)
        {
            switch (binding.command)
            {
                case Command::go:
                    submit (commandOf (binding, "go"));
                    break;

                case Command::goFrom:
                    if (! binding.fromCue.empty())
                        submit (commandOf (binding, "go.from", { osc::Value::string (binding.fromCue) }));
                    break;

                case Command::esc:
                {
                    const auto again = state.lastEsc.has_value() && tick >= *state.lastEsc
                                         && tick - *state.lastEsc <= surface::doubleStopTicks;
                    state.lastEsc = tick;
                    submit (commandOf (binding, again ? "run.killAll" : "run.stopAll"));
                    break;
                }

                case Command::escEsc:
                    submit (commandOf (binding, "run.killAll"));
                    break;

                case Command::doh:
                    submit (commandOf (binding, "go.doh"));
                    break;

                case Command::pausePlay:
                    submit (commandOf (binding, flagAt (snapshot.get(), "/godot/engine/paused") ? "run.playAll"
                                                                                                  : "run.pauseAll"));
                    break;

                case Command::standbyPrevious:
                    submit (commandOf (binding, "standby.previous"));
                    break;

                case Command::standbyNext:
                    submit (commandOf (binding, "standby.next"));
                    break;
            }
        }

        /*  A COMMAND BINDING'S TICK: each press heard, then where the button
            was left. An Esc held through the double-stop window on a control
            that says when it is let go is the immediate stop, once a hold - as
            the keyboard's held Esc is (the author, 2026-12-02). */
        void command (const Binding& binding, Held& state, const Heard* heard, const Submit& submit)
        {
            if (heard != nullptr)
            {
                for (int n = 0; n < heard->presses; ++n)
                {
                    press (binding, state, submit);
                    state.pressedAt = tick;
                    state.escalated = false;
                    state.down = true;
                    state.pressedFrom = heard->port;
                }

                if (heard->down.has_value())
                    state.down = *heard->down;

                state.saysRelease = heard->saysRelease;
            }

            if (binding.command == Command::esc && state.down && state.saysRelease && ! state.escalated
                  && tick - state.pressedAt >= surface::doubleStopTicks)
            {
                state.escalated = true;
                state.lastEsc.reset();
                submit (commandOf (binding, "run.killAll"));
            }
        }

        /*  ABSOLUTE: the value for where the control is, once it has picked
            the value up (AQZ). A value moved by something else since this
            binding last wrote it must be picked up again. Picked up on the
            control's travel, so a step means the same along a level's law as
            along a line. */
        std::optional<double> absolute (const Binding& binding, Held& state, const Heard& heard, const Target& target)
        {
            const auto travel = travelOf (binding.scale, *heard.input);
            const auto wanted = absoluteValue (binding.scale, travel, target.range);

            if (binding.pickup && target.current.has_value())
            {
                const auto at = travelFor (binding.scale, *target.current, target.range);

                const auto wasCaught = state.pickup.caught;

                if (state.pickup.caught && state.written.has_value()
                      && std::abs (travelFor (binding.scale, *state.written, target.range) - at) > pickupStep)
                    state.pickup.caught = false;

                //  Swept over the value inside this tick: caught, though only its last place is written.
                const auto one = travelOf (binding.scale, heard.low);
                const auto other = travelOf (binding.scale, heard.high);

                if (at >= std::min (one, other) - pickupStep && at <= std::max (one, other) + pickupStep)
                    state.pickup.caught = true;

                if (! pickUp (state.pickup, travel, at, pickupStep))
                    return std::nullopt;

                /*  WHERE IT WAS CAUGHT IS WHERE IT LAST WAS (audit 2026-12-26,
                    B47), written or not: caught on the very value - both at the
                    bottom - there is nothing to write, and nothing was kept to
                    see it moved by, so the next touch pulled the level from
                    wherever it had been put since. */
                if (! wasCaught || ! state.written.has_value())
                    state.written = *target.current;
            }

            return wanted;
        }

        /*  RATE: a new place moves the push; a control held over a double Esc
            moves nothing until it has come back to rest (ARB). Then the push,
            for one tick's time. */
        std::optional<double> rate (const Binding& binding, Held& state, const Heard* heard, const Target& target)
        {
            if (heard != nullptr && heard->input.has_value())
            {
                const auto push = deflectionOf (binding.scale, *heard->input);
                state.pushedFrom = heard->port;

                if (! state.heldOver)
                    state.deflection = push;
                else if (std::abs (push) < nothing)
                    state.heldOver = false;
            }

            if (std::abs (state.deflection) < nothing || ! target.current.has_value())
            {
                state.ridden.reset();
                return std::nullopt;
            }

            if (! target.range.integer)
                return rateValue (binding.scale, *target.current, state.deflection, tickSeconds, target.range);

            /*  A WHOLE NUMBER IS RIDDEN BY ITS FRACTIONS (audit 2026-12-26,
                B131), from the value it has: rounded at every tick, a step
                under a half was lost each time and the number never moved.
                Something else having written it starts from what that wrote. */
            auto range = target.range;
            range.integer = false;

            const auto from = state.ridden.has_value() && std::abs (std::round (*state.ridden) - *target.current) < 0.5
                                ? *state.ridden : *target.current;
            state.ridden = rateValue (binding.scale, from, state.deflection, tickSeconds, range);
            return std::round (*state.ridden);
        }

        /*  WHICH BINDINGS ARE LIVE NOW (AQY): every one switched on with no
            cue; one of a cue while a run of it is going. A binding that comes
            alive or lets go starts again. */
        void refreshLiveness()
        {
            if (index == nullptr)
                return;

            const auto ofCues = std::any_of (index->bindings.begin(), index->bindings.end(),
                                             [] (const Binding& binding) { return ! binding.cue.empty(); });

            std::set<std::string> going;

            if (ofCues && snapshot != nullptr)
                for (const auto* run : snapshot->childrenOf ("/godot/run"))
                    if (run->isContainer() && isGoing (textAt (*snapshot, run->address + "/state")))
                        going.insert (textAt (*snapshot, run->address + "/cue"));

            for (const auto& binding : index->bindings)
            {
                auto& state = held[binding.id];
                const auto live = binding.enabled && (binding.cue.empty() || going.count (binding.cue) > 0);

                if (live != state.live)
                {
                    arm (state);
                    state.live = live;
                }
            }
        }

        /*  FEEDBACK (ARC), after the tree is published: the target's value as
            the control would send it, when it is not what was last sent or
            heard. */
        void sendFeedback()
        {
            if (sink == nullptr || index == nullptr || snapshot == nullptr)
                return;

            for (const auto& binding : index->bindings)
            {
                if (! binding.feedback || binding.source != Source::midi || binding.port.empty()
                      || binding.control == Control::rate || binding.control == Control::command)
                    continue;

                auto& state = held[binding.id];

                if (! state.live)
                    continue;

                const auto target = targetOf (*snapshot, binding.targetAddress());

                if (! target.has_value() || ! target->current.has_value())
                    continue;

                const auto travel = travelFor (binding.scale, *target->current, target->range);
                const auto value = midiValueOf (binding.type, inputFor (binding.scale, travel));

                if (state.sent == value)
                    continue;

                state.sent = value;

                for (const auto& message : feedbackOf (binding, value))
                    sink->send (binding.port, message);
            }
        }
    };

    //==========================================================================
    BindingBridge::BindingBridge() : impl (std::make_unique<State>()) {}
    BindingBridge::~BindingBridge() = default;

    void BindingBridge::publish (std::shared_ptr<const BindingIndex> index)
    {
        const auto gone = [&index] (const std::string& id)
        {
            return index == nullptr || index->find (id) == nullptr;
        };

        {
            const std::lock_guard<std::mutex> lock { impl->inboxGuard };
            impl->heardIndex = index;

            std::erase_if (impl->inbox, [&gone] (const auto& entry) { return gone (entry.first); });
            std::erase_if (impl->pairs, [&gone] (const auto& entry) { return gone (entry.first); });
            std::erase_if (impl->gateDown, [&gone] (const auto& entry) { return gone (entry.first); });
            std::erase_if (impl->saidRelease, gone);
        }

        std::erase_if (impl->held, [&gone] (const auto& entry) { return gone (entry.first); });

        if (index != nullptr)
            for (const auto& binding : index->bindings)
            {
                auto& state = impl->held[binding.id];
                auto shape = shapeOf (binding);

                if (shape != state.shape)
                {
                    State::arm (state);
                    state.shape = std::move (shape);
                }
            }

        impl->index = std::move (index);
        impl->refreshLiveness();
    }

    bool BindingBridge::learnFrom (const std::string& portId, const midi::Bytes& message)
    {
        {
            const std::lock_guard<std::mutex> lock { impl->inboxGuard };

            if (impl->listeningFor.empty())
                return false;
        }

        return midiArrived (portId, message);
    }

    bool BindingBridge::midiArrived (const std::string& portId, const midi::Bytes& message)
    {
        const auto arrival = decodeMidi (message.data(), message.size());

        if (! arrival.has_value())
            return false;

        const std::lock_guard<std::mutex> lock { impl->inboxGuard };

        /*  LISTENING (ARD): this is the control, and it moves nothing else. A
            note let go is not a control moving: the key pressed is. */
        if (! impl->listeningFor.empty() && arrival->kind != MidiArrival::Kind::noteOff)
        {
            Learned learned;
            learned.binding = std::exchange (impl->listeningFor, {});
            learned.port = portId;
            learned.channel = arrival->channel;
            learned.number = arrival->number;

            switch (arrival->kind)
            {
                case MidiArrival::Kind::controlChange:   learned.type = MidiType::controlChange; break;
                case MidiArrival::Kind::noteOn:
                case MidiArrival::Kind::noteOff:         learned.type = MidiType::noteVelocity; break;
                case MidiArrival::Kind::pitchBend:       learned.type = MidiType::pitchBend; break;
                case MidiArrival::Kind::channelPressure: learned.type = MidiType::channelPressure; break;
            }

            impl->learned = std::move (learned);
            return true;
        }

        if (impl->heardIndex == nullptr)
            return false;

        const auto matched = matchMidi (*impl->heardIndex, portId, *arrival);

        for (const auto* binding : matched)
        {
            /*  A BUTTON (§162): a note is pressed when it starts and let go when
                it ends; anything else is pressed as it rises past its middle and
                let go as it falls below it, so a switch sending 127 and 0 is
                one press, however often it repeats the 127. */
            if (binding->control == Control::command)
            {
                auto& heard = impl->inbox[binding->id];
                heard.saysRelease = true;

                auto nowDown = false;

                if (arrival->kind == MidiArrival::Kind::noteOn || arrival->kind == MidiArrival::Kind::noteOff)
                {
                    nowDown = arrival->kind == MidiArrival::Kind::noteOn;

                    if (nowDown)
                        ++heard.presses;
                }
                else
                {
                    //  Each message alone: a 14-bit pair's halves are seven bits each.
                    nowDown = midiFraction (arrival->kind == MidiArrival::Kind::pitchBend ? MidiType::pitchBend
                                                                                          : MidiType::controlChange,
                                            arrival->value) >= 0.5;
                    auto& was = impl->gateDown[binding->id];

                    if (nowDown && ! was)
                        ++heard.presses;

                    was = nowDown;
                }

                heard.down = nowDown;
                heard.port = portId;
                continue;
            }

            auto value = arrival->value;
            auto coarseHalf = true;

            if (binding->type == MidiType::controlChange14)
            {
                auto& pair = impl->pairs[binding->id];
                coarseHalf = arrival->number == binding->number;

                if (coarseHalf)
                    pair = { value, 0 };
                else
                    pair.fine = value;

                value = pair.coarse * 128 + pair.fine;
            }

            auto& heard = impl->inbox[binding->id];

            /*  RELATIVE, AS STEPS: a seven-bit value by the usual offset - 1 to
                63 up, 65 to 127 down; a 14-bit pair by its coarse half alone,
                the same way; pitch bend by how far it is from its middle, in
                coarse steps. */
            if (binding->control == Control::relative)
            {
                if (binding->type == MidiType::pitchBend)
                    heard.steps += (value >> 7) - 64;
                else if (binding->type == MidiType::controlChange14)
                    heard.steps += coarseHalf ? midiSteps (value >> 7) : 0;
                else
                    heard.steps += midiSteps (value);
            }
            else
            {
                heard.take (midiFraction (binding->type, value));
                heard.port = portId;
            }
        }

        return ! matched.empty();
    }

    bool BindingBridge::oscArrived (const std::string& address, const std::vector<osc::Value>& args)
    {
        const std::lock_guard<std::mutex> lock { impl->inboxGuard };

        /*  LISTENING (ARD): any address that is not the tree's, and the first
            argument that carries a number - the first of all when none does. */
        if (! impl->listeningFor.empty() && address.rfind ("/godot", 0) != 0)
        {
            Learned learned;
            learned.binding = std::exchange (impl->listeningFor, {});
            learned.osc = true;
            learned.address = address;

            for (std::size_t at = 0; at < args.size(); ++at)
                if (args[at].isNumber() || args[at].isBool())
                {
                    learned.argument = static_cast<int> (at);
                    break;
                }

            impl->learned = std::move (learned);
            return true;
        }

        if (impl->heardIndex == nullptr)
            return false;

        const auto matched = matchOsc (*impl->heardIndex, address);

        for (const auto* binding : matched)
        {
            const auto at = static_cast<std::size_t> (std::max (binding->argument, 0));

            /*  A BUTTON (§162): a message with no argument there, or one that is
                not nought, is a press - every one, since a sender that only
                says "pressed" says it each time. A nought is let go, and from
                the first one this binding's sender is known to say so. */
            if (binding->control == Control::command)
            {
                auto& heard = impl->inbox[binding->id];
                auto pressed = true;

                if (at < args.size())
                {
                    if (args[at].isBool())
                        pressed = args[at].getBool();
                    else if (args[at].isNumber() && ! args[at].isNonFinite())
                        pressed = std::abs (args[at].asDouble()) > nothing;
                }

                if (! pressed)
                    impl->saidRelease.insert (binding->id);

                if (pressed)
                    ++heard.presses;

                heard.down = pressed;
                heard.saysRelease = impl->saidRelease.count (binding->id) > 0;
                continue;
            }

            if (at >= args.size())
                continue;

            //  The argument as it comes: a number, or true and false as one and nought.
            const auto& value = args[at];
            double number = 0.0;

            if (value.isBool())
                number = value.getBool() ? 1.0 : 0.0;
            else if (value.isNumber() && ! value.isNonFinite())
                number = value.asDouble();
            else
                continue;

            auto& heard = impl->inbox[binding->id];

            if (binding->control == Control::relative)
                heard.steps += static_cast<int> (std::lround (std::clamp (number, -1000.0, 1000.0)));
            else
                heard.take (number);
        }

        return ! matched.empty();
    }

    void BindingBridge::stripMoved (const std::string& bindingId, double travel)
    {
        const std::lock_guard<std::mutex> lock { impl->inboxGuard };

        if (impl->heardIndex == nullptr)
            return;

        const auto* binding = impl->heardIndex->find (bindingId);

        if (binding == nullptr || ! binding->enabled || binding->source != Source::strip
              || binding->control != Control::absolute)
            return;

        impl->inbox[bindingId].take (std::clamp (travel, 0.0, 1.0));
    }

    std::optional<double> BindingBridge::stripTravel (const std::string& bindingId) const
    {
        if (impl->index == nullptr || impl->snapshot == nullptr)
            return std::nullopt;

        const auto* binding = impl->index->find (bindingId);

        if (binding == nullptr || binding->source != Source::strip || binding->control != Control::absolute)
            return std::nullopt;

        const auto target = targetOf (*impl->snapshot, binding->targetAddress());

        if (! target.has_value() || ! target->current.has_value())
            return std::nullopt;

        return std::clamp (inputFor (binding->scale, travelFor (binding->scale, *target->current, target->range)),
                           0.0, 1.0);
    }

    void BindingBridge::beforeTick (const Submit& submit)
    {
        std::map<std::string, Heard> heard;
        std::optional<Learned> learned;

        ++impl->tick;

        {
            const std::lock_guard<std::mutex> lock { impl->inboxGuard };
            heard.swap (impl->inbox);
            learned.swap (impl->learned);
        }

        //  What Learn heard, written - unless its binding has gone meanwhile.
        if (learned.has_value())
        {
            impl->listening.clear();

            if (impl->index != nullptr && impl->index->find (learned->binding) != nullptr)
                submit (learnedRows (*learned));
        }

        if (impl->index == nullptr)
            return;

        /*  THE BUTTONS FIRST (§162), which read nothing off the tree they must
            have - a GO pressed before the first snapshot is still a GO. */
        for (const auto& binding : impl->index->bindings)
        {
            if (binding.control != Control::command)
                continue;

            auto& state = impl->held[binding.id];

            if (! state.live)
                continue;

            const auto found = heard.find (binding.id);
            impl->command (binding, state, found != heard.end() ? &found->second : nullptr, submit);
        }

        if (impl->snapshot == nullptr)
            return;

        for (const auto& binding : impl->index->bindings)
        {
            const auto found = heard.find (binding.id);
            const auto* now = found != heard.end() ? &found->second : nullptr;
            auto& state = impl->held[binding.id];

            if (! state.live || binding.control == Control::command)
                continue;

            /*  WHERE THE CONTROL IS, as feedback counts it: what it sent is
                what it shows, so it is not sent back (ARC). */
            if (now != nullptr && now->input.has_value() && binding.source == Source::midi
                  && binding.control == Control::absolute)
            {
                state.sent = midiValueOf (binding.type, *now->input);
                state.movedFrom = now->port;
            }

            //  Nothing heard moves nothing, but a rate control pushed and held.
            if (now == nullptr && (binding.control != Control::rate || std::abs (state.deflection) < nothing))
                continue;

            const auto address = binding.targetAddress();

            if (address.empty())
                continue;

            const auto target = targetOf (*impl->snapshot, address);

            if (! target.has_value())
                continue;

            std::optional<double> next;

            switch (binding.control)
            {
                case Control::absolute:
                    if (now->input.has_value())
                        next = impl->absolute (binding, state, *now, *target);
                    break;

                case Control::relative:
                    if (now->steps != 0 && target->current.has_value())
                        next = relativeValue (binding.scale, *target->current, now->steps, target->range);
                    break;

                case Control::rate:
                    next = impl->rate (binding, state, now, *target);
                    break;

                case Control::command:
                    break;
            }

            if (! next.has_value())
                continue;

            //  Where it already is, or held against an end: nothing to write.
            if (target->current.has_value() && std::abs (*next - *target->current) < 1.0e-9)
                continue;

            submit (writeOf (binding, address, *next, target->range.integer));
            state.written = *next;
        }
    }

    void BindingBridge::afterTick (std::shared_ptr<const tree::TreeSnapshot> snapshotToKeep)
    {
        impl->snapshot = std::move (snapshotToKeep);
        impl->refreshLiveness();
        impl->sendFeedback();
    }

    void BindingBridge::sendTo (midi::MidiSink* sink) noexcept
    {
        impl->sink = sink;
    }

    void BindingBridge::learnFor (const std::string& bindingId)
    {
        {
            const std::lock_guard<std::mutex> lock { impl->inboxGuard };
            impl->listeningFor = bindingId;
            impl->learned.reset();
        }

        impl->listening = bindingId;
    }

    const std::string& BindingBridge::learning() const noexcept
    {
        return impl->listening;
    }

    void BindingBridge::letGo()
    {
        //  What was heard and not yet written is an action the press drops.
        {
            const std::lock_guard<std::mutex> lock { impl->inboxGuard };
            impl->inbox.clear();
        }

        for (auto& entry : impl->held)
        {
            auto& state = entry.second;

            if (std::abs (state.deflection) >= nothing)
                state.heldOver = true;

            state.deflection = 0.0;
        }
    }

    void BindingBridge::inputClosed (const std::string& portId)
    {
        if (portId.empty())
            return;

        /*  AND WHERE A SWITCH STOOD, WITH WHAT IT SAID LAST (audit 2026-12-27,
            osc-2): kept as pressed, the next press after the cable was back rose
            from nowhere, was no press, and was held from before it went - Esc Esc
            at the first touch. */
        {
            const std::lock_guard<std::mutex> lock { impl->inboxGuard };

            for (const auto& entry : impl->held)
                if (entry.second.pressedFrom == portId)
                    impl->gateDown.erase (entry.first);

            for (auto at = impl->inbox.begin(); at != impl->inbox.end();)
            {
                if (at->second.port != portId)
                {
                    ++at;
                    continue;
                }

                impl->gateDown.erase (at->first);
                at = impl->inbox.erase (at);
            }
        }

        for (auto& entry : impl->held)
        {
            auto& state = entry.second;

            /*  A BUTTON'S CABLE GONE IS THE BUTTON LET GO (audit 2026-12-26,
                B133), with no command: no release could come, and an Esc held
                as the plug came out was counted on to Esc Esc. */
            if (state.down && state.pressedFrom == portId)
            {
                state.down = false;
                state.pressedFrom.clear();
            }

            /*  AND WHAT A FADER HAD PICKED UP IS PICKED UP AGAIN (proofread
                2026-12-28, 06-surfaces 4): moved while its cable was out, it
                pulled the value to wherever it stood at its first touch. */
            if (state.movedFrom == portId)
            {
                state.pickup.reset();
                state.movedFrom.clear();
            }

            if (state.pushedFrom != portId)
                continue;

            /*  Not held over, as a double Esc holds it: the hand did nothing,
                the cable went, and whatever the control says first when it is
                back is where it stands. */
            state.deflection = 0.0;
            state.pushedFrom.clear();
        }
    }

    void BindingBridge::portReopened (const std::string& portId, bool input, bool output)
    {
        if (portId.empty())
            return;

        if (input)
            inputClosed (portId);

        if (output && impl->index != nullptr)
            for (const auto& binding : impl->index->bindings)
                if (binding.port == portId)
                    if (const auto state = impl->held.find (binding.id); state != impl->held.end())
                        state->second.sent.reset();
    }

    //==========================================================================
    void hearCommands (CommandRegistry& registry, BindingBridge& bridge)
    {
        if (const auto* plain = registry.find ("run.killAll"))
        {
            auto wrapped = *plain;
            wrapped.handler = [&bridge, before = plain->handler] (CommandContext& context, const std::vector<osc::Value>& args)
            {
                auto outcome = before (context, args);

                if (outcome.applied)
                    bridge.letGo();

                return outcome;
            };

            registry.add (std::move (wrapped));
        }

        if (const auto* plain = registry.find ("binding.learn"))
        {
            auto wrapped = *plain;
            wrapped.handler = [&bridge, before = plain->handler] (CommandContext& context, const std::vector<osc::Value>& args)
            {
                auto outcome = before (context, args);

                if (outcome.applied)
                    bridge.learnFor (args.empty() ? std::string {} : args.front().getString());

                return outcome;
            };

            registry.add (std::move (wrapped));
        }
    }
}

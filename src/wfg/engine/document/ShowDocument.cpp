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

#include <wfg/engine/document/ShowDocument.h>

#include <wfg/engine/cue/AutoName.h>
#include <wfg/engine/cue/AuxLoops.h>
#include <wfg/engine/cue/CueList.h>
#include <wfg/engine/cue/FadeMoves.h>
#include <wfg/engine/cue/FadeShape.h>
#include <wfg/engine/cue/GroupMode.h>
#include <wfg/engine/cue/InsertChain.h>
#include <wfg/engine/cue/KeyChord.h>
#include <wfg/engine/cue/Mixdown.h>
#include <wfg/engine/cue/Override.h>
#include <wfg/engine/cue/ParamLanes.h>
#include <wfg/engine/cue/SamplerLayout.h>
#include <wfg/engine/cue/TriggerIndex.h>
#include <wfg/engine/command/Command.h>
#include <wfg/engine/command/Event.h>
#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/FadePoints.h>
#include <wfg/engine/document/LevelLane.h>
#include <wfg/engine/document/ObjectUndo.h>
#include <wfg/engine/document/OutputLayout.h>
#include <wfg/engine/document/Sequence.h>
#include <wfg/engine/osc/OscValue.h>
#include <wfg/engine/surface/SurfaceProfile.h>
#include <wfg/engine/timecode/Timecode.h>
#include <wfg/engine/tree/Mount.h>
#include <wfg/engine/video/Blanks.h>
#include <wfg/engine/video/TextLook.h>
#include <wfg/engine/video/VideoModes.h>

#include <map>
#include <functional>
#include <set>
#include <initializer_list>
#include <cctype>
#include <cstddef>
#include <algorithm>
#include <sstream>
#include <string>
#include <unordered_set>

namespace wfg::doc
{
    namespace
    {
        const juce::Identifier idProperty { "id" };
        const juce::Identifier standbyProperty { "standby" };
        const juce::Identifier lockedProperty { "locked" };
        const juce::Identifier rangeToEnd { "toEnd" };

        /*  A group's two words read straight off the node: absent is the
            empty word, which GroupMode.h reads as the table's default. */
        cue::GroupMode groupModeOf (const juce::ValueTree& group)
        {
            return { group["mode"].toString().toStdString(), group["advance"].toString().toStdString() };
        }

        /*  A SAMPLER GROUP'S MEMBERS ARE SOUNDS (namespace draft §39, the
            author's niggle of 2026-10-07: "Nothing prevents video cues from
            being dragged into sampler groups"). The hand plays a sampler's
            members from strips, and only a media cue has one (PRD §3.27,
            SamplerLayout's `placeMembers`); anything else among them sat there
            doing nothing, and a sound locked to a movie would have been put on
            a strip and played without its picture. Its header and footer are
            lists of their own, whose parent is not the group, and stay free. A
            mic or a picture as a member is PRD §6.9's, still proposed.

            SINCE 2026-10-09 A PICTURE TOO (namespace draft §49, AAZ): a video
            cue of every kind is played from a strip, its fader its opacity. And
            a SOUND LOCKED TO A MOVIE stands in a sampler only beside its movie
            (ABE): the movie plays it, never a strip - so it is let in when its
            movie is a member already, or arrives with it in the same edit. */
        bool isSampler (const juce::ValueTree& parent)
        {
            return parent.hasType ("Group") && cue::isSampler (groupModeOf (parent));
        }

        /*  A POOL (namespace draft §168, BQS): several clips on one strip of a
            sampler group, one per press - a group of mode `pool`. */
        bool isPool (const juce::ValueTree& group)
        {
            return group.hasType ("Group") && cue::isPool (groupModeOf (group));
        }

        /*  A MOVIE THAT CARRIES SOUNDS LOCKED TO IT (namespace draft 37.5): a
            media cue beside it whose `lockedTo` names it. A node not yet in the
            show - a paste's - has no parent and carries none here; its sounds
            arrive beside it and answer for themselves. */
        bool carriesLockedSounds (const juce::ValueTree& movie)
        {
            if (! movie.hasType ("Video"))
                return false;

            for (const auto& sibling : movie.getParent())
                if (sibling.hasType ("Media") && sibling["lockedTo"] == movie[idProperty])
                    return true;

            return false;
        }

        /*  WHAT A POOL HOLDS (namespace draft §168, BQS, BRC): sounds and
            pictures, each one clip a press can start - so not a sound locked to
            a movie, which its movie plays, and not a movie with locked sounds,
            which is not a pool member in this round. No group, so no pool in a
            pool, and no other kind of cue: a strip plays each member as a clip.
            No header and no footer either: a pool is never entered as a
            sequence is, and what they would run has no moment to run at. Its
            own triggers are the pool's, not members, and stay free. */
        bool poolTakes (std::string_view element, const juce::String& lockedTo, bool carriesSounds)
        {
            if (element == "Media")
                return lockedTo.isEmpty();

            if (element == "Video")
                return ! carriesSounds;

            return ShowDocument::ownerForElement (element) != "cue" && element != "Header" && element != "Footer";
        }

        /*  `member` is the arriving node's two words when it is a group - what
            it is born with, or off the node that moves - and is read only then:
            a pool may stand only directly inside a sampler group (§168, BQS). */
        bool samplerRefuses (const juce::ValueTree& parent, std::string_view element, const cue::GroupMode& member,
                             const juce::String& lockedTo, bool carriesSounds,
                             const std::vector<juce::String>& moviesArriving = {})
        {
            const auto aPool = element == "Group" && cue::isPool (member);

            if (aPool && ! isSampler (parent))
                return true;

            if (isPool (parent))
                return ! poolTakes (element, lockedTo, carriesSounds);

            if (! isSampler (parent))
                return false;

            /*  A POOL IS ONE MEMBER OF ITS BANK (§168, BQT), on a list's
                sampler as on a cart's. */
            if (element == "Video" || aPool)
                return false;

            /*  IN A CART'S BANK, ANY CUE A PRESS CAN START (namespace draft §74,
                AQN) - an OSC or MIDI message, a script, a group - and still not
                a memo, which starts nothing, nor a timecode cue, which a press
                would locate. A sound locked to a movie keeps its rule below. */
            if (cue::isCart (parent.getParent()) && element != "Media")
                return element == "Cue" || element == "Timecode" || element == "Radio";

            if (element == "Media")
                return lockedTo.isNotEmpty()
                         && ! parent.getChildWithProperty (idProperty, lockedTo).hasType ("Video")
                         && std::find (moviesArriving.begin(), moviesArriving.end(), lockedTo) == moviesArriving.end();

            /*  Its sections and its triggers are the group's own, not members.
                A TIMECODE CUE NEITHER (namespace draft §59, AHT): a strip plays
                a member by hand, any number of times, and a code that starts
                at every press is a locate nobody asked for. */
            return element == "Cue" || element == "Group" || element == "Mic"
                || element == "Fade" || element == "Transport" || element == "Osc" || element == "Midi"
                || element == "Start" || element == "Process" || element == "Timecode"
                || element == "Script" || element == "Radio";
        }

        bool samplerRefuses (const juce::ValueTree& parent, const juce::ValueTree& node,
                             const std::vector<juce::String>& moviesArriving = {})
        {
            return samplerRefuses (parent, node.getType().toString().toStdString(), groupModeOf (node),
                                   node["lockedTo"].toString(), carriesLockedSounds (node), moviesArriving);
        }

        /*  A TIME GROUP (namespace draft §60, AIE): its members start when a
            code - LTC, MTC or the wall clock - reaches the time each names. */
        bool isTimeGroup (const juce::ValueTree& group)
        {
            return group.hasType ("Group") && cue::isTimeGroup (groupModeOf (group));
        }

        /*  WHAT A TIME GROUP'S MEMBERS MAY BE (namespace draft §60, AIK): what
            a code can start on the very sample it reaches a time and steer
            once it plays - a sound, a picture, and a scene the machine paces
            by itself, a timeline or an automatic sequence. Not a manual
            sequence, which waits for a GO nobody gives inside a time group;
            not a sampler or another time group, which a code would only arm;
            not a timecode cue, whose code a code starting it would locate at
            every crossing; and no fade, stop, message or memo, which have
            nothing a chase could steer. Its header, its footer and its
            triggers are the group's own and not members, as a sampler's are,
            so they stay free: their parent is not the group, or they are no
            cue at all.

            `member` is the arriving group's two words - from the attributes it
            is born with, or off the node that moves - and is read only when
            it is a group. */
        bool timeGroupTakes (std::string_view element, const cue::GroupMode& member)
        {
            if (element == "Media" || element == "Video")
                return true;

            if (element == "Group")
                return cue::pacedByMachine (member);

            return ShowDocument::ownerForElement (element) != "cue";
        }

        bool timeGroupRefuses (const juce::ValueTree& parent, std::string_view element, const cue::GroupMode& member)
        {
            return isTimeGroup (parent) && ! timeGroupTakes (element, member);
        }

        bool timeGroupRefuses (const juce::ValueTree& parent, const juce::ValueTree& node)
        {
            return timeGroupRefuses (parent, node.getType().toString().toStdString(), groupModeOf (node));
        }

        /*  WHY `node` MAY NOT GO INTO `newParent`, or nothing: what the parent
            may hold, a sampler's and a time group's own rules (with their
            exception for a reorder among their own members), and never a group
            into itself. Asked by `move` and, for every cue first, by
            `moveMany`; it reads the tree and changes nothing. */
        const char* moveRefused (const juce::ValueTree& node, const juce::ValueTree& newParent)
        {
            const auto* parentElement =
                Schema::instance().element (newParent.getType().toString().toStdString());

            if (parentElement == nullptr
                || ! parentElement->mayContain (node.getType().toString().toStdString()))
                return reason::badAddress;

            //  Unless it is the sampler it is already in: a reorder among its own members (§39).
            if (samplerRefuses (newParent, node) && node.getParent() != newParent)
                return reason::badAddress;

            /*  NOR INTO A TIME GROUP what a time group may not hold (namespace draft
                §60, AIK), with the sampler's exception for a reorder among its own.
                Its `at` is not judged again: a member moved in from a group reading
                another source keeps what was written, and `warnings()` says when
                that no longer reads. */
            if (timeGroupRefuses (newParent, node) && node.getParent() != newParent)
                return reason::badAddress;

            /*  A group cannot be moved inside itself. Without this the tree stops
                being a tree: the subtree detaches with the node and is never seen
                again, and the identifiers in it stay reserved forever. */
            for (auto ancestor = newParent; ancestor.isValid(); ancestor = ancestor.getParent())
                if (ancestor == node)
                    return reason::badAddress;

            return nullptr;
        }

        /*  THE SOURCE A MEMBER'S TIME IS READ UNDER (AIL): its time group's
            `timeSource`, the table's default where nobody wrote one - or
            nothing, for a cue that is not a time group's member, whose `at`
            is read under either grammar. */
        std::string timeSourceOf (const juce::ValueTree& parent)
        {
            if (! isTimeGroup (parent))
                return {};

            const juce::Identifier property { "timeSource" };

            if (parent.hasProperty (property))
                return parent[property].toString().toStdString();

            const auto* attribute = Schema::instance().attribute ("Group", "timeSource");
            return attribute != nullptr ? std::string (attribute->defaultText()) : std::string {};
        }

        /*  Whether a value is a legal standby for this list: one of the places
            the pointer may stand, or nothing at all.

            Named for the question this door asks rather than for the shape of
            the answer, and it keeps its own line for the empty string rather
            than leaning on the one `cue::mayStandOn` has. An empty pointer is
            nowhere at all and IS a legal standby - a resting state (§3.5),
            never a failure - and that is a rule about what a SHOW may hold,
            stated here where the write is refused, not a detail borrowed from a
            predicate that could be narrowed one day without anyone thinking
            about this line. */
        bool isLegalStandbyFor (const juce::ValueTree& list, const std::string& cueId)
        {
            if (cueId.empty())
                return true;             // empty is the resting value, always legal

            /*  A CART HAS NO STANDBY (namespace draft §74, AQR): GO never
                meets it, so nowhere in it is a place to stand. */
            if (cue::isCart (list))
                return false;

            /*  ANYWHERE THE POINTER MAY STAND, which has widened twice: to the
                manual path in PR 3.4, and to any enabled cue this list holds on
                2026-09-16, when the author asked to be able to park inside a
                timeline or an automatic group and try one cue of a scene on its
                own. What is refused now is a cue in a group's header, in its
                footer, or in a persistent section - lists a group runs for
                itself (§3.6), never the operator's position in the show.

                It asks `cue::mayStandOn`, which is the same question
                `standby.set` asks, so a client cannot learn one answer from the
                command and another from the node. Two answers to that would
                eventually be two DIFFERENT answers, and the load path - a
                state.xml written against a show that has since been edited -
                only ever comes through here. */
            return cue::mayStandOn (list, cueId);
        }

        /*  A TRIGGER'S KEY (namespace draft §74, AQK, AQW): spelled as both
            clients spell a key, and never one the show keeps - GO's Space,
            Esc, Doh!'s F9 or a shortcut either client answers to. Empty is no
            key yet, and always legal. */
        bool isLegalKey (std::string_view text)
        {
            if (text.empty())
                return true;

            const auto canonical = cue::canonicalChord (text);

            return canonical.has_value() && *canonical == text && ! cue::isReservedChord (*canonical);
        }

        /*  A BINDING'S OSC ADDRESS (namespace draft §74): an address arriving
            on Go.dot's own port - never one under /godot, which is the tree
            itself and is written, not bound. Empty is none yet. */
        bool isLegalBindingAddress (std::string_view text)
        {
            if (text.empty())
                return true;

            return text.front() == '/' && text != "/godot" && text.rfind ("/godot/", 0) != 0;
        }

        /*  The list a cue belongs to, however deep it is - or an invalid tree
            when it is not in one. The standby repairs below need it because a
            cue can now be several levels down. */
        juce::ValueTree listContaining (juce::ValueTree node)
        {
            while (node.isValid() && node.getType().toString() != "List")
                node = node.getParent();

            return node;
        }

        /*  The identifier after `cueId` among a container's MEMBERS, or empty
            when it is the last one or is not there. */
        std::string siblingAfter (const juce::ValueTree& container, const std::string& cueId)
        {
            bool found = false;

            for (const auto& child : container)
            {
                /*  MEMBERS, and not every identified child — the same rule the
                    index in a command is read against (`document/Sequence.h`).

                    It asked only for an identifier until the index became a
                    member position, and on a group whose last member was being
                    deleted the answer it gave was the <Footer> element's own
                    identifier. A standby that names a footer is refused by the
                    write door, so the repair silently did nothing and left the
                    list parked on the cue that had just gone — the frozen GO
                    key `remove` describes at length below. A list with a
                    <Persistent> section had the same hole. Skipped, the answer
                    is empty instead, `cue::nextStandby` is consulted, and the
                    pointer lands where `next` would have carried it.

                    NOT THE WHOLE HOLE, and the rest is somebody's decision
                    rather than this line's: a <Trigger> is a member by the rule
                    above, and a DISABLED cue is a member too, and the write
                    door refuses both as a standby - so both still answer here
                    with an identifier that is quietly thrown away. What knows
                    where a pointer may stand is `cue::stops`, and the honest
                    repair is for this to ask the cursor instead of walking the
                    children itself. That is a question about the standby
                    repair, not about the index a command carries. */
                if (! isSequenceChild (child))
                    continue;

                const auto childId = child[idProperty].toString().toStdString();

                if (found)
                    return childId;

                if (childId == cueId)
                    found = true;
            }

            return {};
        }

        /*  THE ONE PLACE a typed value becomes a juce::var, and the reason this
            function exists rather than being inlined at three call sites.

            juce::var has no separate integer and string identity as far as
            ValueTree's change detection is concerned: var("1") == var(1) is
            true, so writing a typed 1 over a string "1" looks like "no change"
            and is dropped. Every value in this document is therefore written
            through here, from text that the schema has already parsed, so the
            var's type is decided by the schema and never by what the text
            happened to look like. */
        juce::var toVar (const Value& value)
        {
            switch (value.type())
            {
                case ValueType::string:    return juce::var (juce::String (value.getString()));
                case ValueType::integer:
                case ValueType::integer64: return juce::var (static_cast<juce::int64> (value.getInteger()));
                case ValueType::number:    return juce::var (value.getNumber());
                case ValueType::boolean:   return juce::var (value.getBoolean());
                case ValueType::blob:      break;
            }

            return {};
        }

        /*  A ROW NOBODY HAS WRITTEN HOLDS ITS DEFAULT, and the default written there is
            no write (audit 2027-01-02, C61): the text of a show leaves it out, so of
            two machines of a pair one had it and one had not, and typing it again was
            a step of undo on that one alone. */
        bool standsAbsent (const juce::ValueTree& node, const juce::Identifier& property,
                           const Attribute& attribute, const juce::var& value)
        {
            Value byDefault;

            return ! node.hasProperty (property) && Schema::parseValue (attribute, attribute.defaultText(), byDefault).ok
                     && toVar (byDefault).equalsWithSameType (value);
        }

        /*  A var back to canonical text. Not var::toString(): that would write a
            double through JUCE's formatter, which loses 46% of doubles to a
            round trip (measured; see osc/OscValue.cpp). Numbers go through the
            schema's formatter, the same one the event log uses. */
        std::string toText (const Attribute& attribute, const juce::var& value)
        {
            /*  A LIST IS HELD AS ITS CANONICAL TEXT (CanonicalXml says why), so
                its text is the var's string. Before PR 5.16a it fell through to
                the `number` case below, which read "1 0 0 1" as one double and
                handed back the first gain of a matrix as if it were the matrix. */
            if (attribute.isList())
                return value.toString().toStdString();

            switch (attribute.type())
            {
                case ValueType::string:
                    return value.toString().toStdString();

                case ValueType::integer:
                case ValueType::integer64:
                    return std::to_string (static_cast<long long> (value));

                case ValueType::boolean:
                    return static_cast<bool> (value) ? "true" : "false";

                case ValueType::number:
                    return osc::formatDouble (static_cast<double> (value));

                case ValueType::blob:
                    break;
            }

            return {};
        }

        /*  How many elements a list's text holds: XSD's list form, whitespace
            between, and nothing at all is none. */
        std::size_t countTokens (const std::string& text)
        {
            std::size_t count = 0, i = 0;

            while (i < text.size())
            {
                while (i < text.size() && std::isspace (static_cast<unsigned char> (text[i])) != 0)
                    ++i;

                if (i >= text.size())
                    break;

                ++count;

                while (i < text.size() && std::isspace (static_cast<unsigned char> (text[i])) == 0)
                    ++i;
            }

            return count;
        }

        /*  THE ONE THING ABOUT A ROUTING MATRIX THE DOCUMENT CAN CHECK: that it
            is a whole number of rows, one per channel of the cue, each as wide
            as the destination. How many channels the cue HAS is the file's, and
            the file arrives on a different machine from the one the show was
            written on.

            Empty is a cue routed nowhere YET, which is a show being written and
            not a broken one - `resolveRouting` says so in as many words at arm
            time. Asked by validate() and by the write door, so that the two
            cannot come to disagree about what a matrix is. */
        bool coefficientsFit (std::size_t count, int width) noexcept
        {
            return count == 0 || count % static_cast<std::size_t> (std::max (1, width)) == 0;
        }

        /*  The width a Route's bus or a Feed's slot declares, for the write
            door. A pointer at nothing, or at the wrong kind of thing, answers 1
            - which every count fits - because that is the `refers` column's
            warning and never a refusal, exactly as validate() treats it. */
        int destinationWidth (const ShowDocument& document, const juce::ValueTree& destination)
        {
            const auto element = destination.getType().toString();
            const auto isRoute = element == "Route";

            if (! isRoute && element != "Feed")
                return 1;

            const auto targetId = destination[juce::Identifier (isRoute ? "bus" : "slot")]
                                      .toString().toStdString();
            const auto target = document.findById (targetId);

            if (! target.isValid() || target.getType().toString() != (isRoute ? "Bus" : "Slot"))
                return 1;

            const juce::Identifier width { "width" };

            return target.hasProperty (width) ? static_cast<int> (target[width]) : 1;
        }

        /*  WHERE EACH LIST'S POINTER STANDS BEFORE A STEP IS TAKEN BACK OR PUT
            BACK, AND WHERE IT GOES IF ITS CUE DOES NOT SURVIVE (audit
            2026-12-24, A11; namespace draft §184). `remove` repairs the
            standby in the command that deletes the cue. An undo that unmakes a
            cue, and a redo that deletes one again, take the cue away by the
            history's own hand, where nothing repaired anything: the list went
            on naming a cue that was not there, and GO was accepted and fired
            nothing, press after press, until somebody moved the pointer by
            hand - the dead key `remove`'s own comment describes.

            The standby is a state row and no step holds it, so it is looked at
            from outside: the stops after the pointer and before it are noted
            while the cue is still there to measure from, and afterwards the
            first of them still standing is where it goes - after first, as a
            delete sends it. A handful each way; past that it rests nowhere,
            which is a legal standby and says so. */
        struct StandbyWatch
        {
            std::string list;
            std::string standby;
            std::vector<std::string> fallbacks;
        };

        std::vector<StandbyWatch> watchStandbys (const juce::ValueTree& show)
        {
            std::vector<StandbyWatch> watched;
            const auto lists = show.getChildWithName ("Lists");

            for (const auto& list : lists)
            {
                const auto standby = list[standbyProperty].toString().toStdString();

                if (standby.empty())
                    continue;

                StandbyWatch watch { list[idProperty].toString().toStdString(), standby, {} };

                constexpr int reach = 16;
                auto at = standby;

                for (int step = 0; step < reach; ++step)
                {
                    const auto next = cue::nextStandby (list, at);

                    if (next.empty() || next == at)
                        break;

                    watch.fallbacks.push_back (next);
                    at = next;
                }

                at = standby;

                for (int step = 0; step < reach; ++step)
                {
                    const auto previous = cue::previousStandby (list, at);

                    if (previous.empty() || previous == at)
                        break;

                    watch.fallbacks.push_back (previous);
                    at = previous;
                }

                watched.push_back (std::move (watch));
            }

            return watched;
        }

        /*  The lists whose pointer no longer stands on a place it may, each
            with where it goes: (list, standby). */
        std::vector<std::pair<std::string, std::string>> standbyRepairs (const juce::ValueTree& show,
                                                                         const std::vector<StandbyWatch>& watched)
        {
            std::vector<std::pair<std::string, std::string>> repairs;
            const auto lists = show.getChildWithName ("Lists");

            for (const auto& watch : watched)
            {
                const auto list = lists.getChildWithProperty (idProperty, juce::String (watch.list));

                if (! list.isValid() || list[standbyProperty].toString().toStdString() != watch.standby
                      || isLegalStandbyFor (list, watch.standby))
                    continue;

                std::string goesTo;

                for (const auto& candidate : watch.fallbacks)
                    if (isLegalStandbyFor (list, candidate))
                    {
                        goesTo = candidate;
                        break;
                    }

                repairs.emplace_back (watch.list, goesTo);
            }

            return repairs;
        }

        /*  WHAT A REOPEN REFUSES ABOUT TWO OBJECTS AT ONCE, ASKED AT THE DOOR
            (audit 2026-12-24, A9; namespace draft §183). `validate()` refuses
            the FILE for an OSC trigger listening under /godot or under a
            device's prefix. The door took one, a save wrote it, and the show did
            not open again. A CUE THAT WAITS TO BE VERIFIED BY A DEVICE NOBODY CAN
            ASK is refused at the door alone (§202, BYS): a show that holds one
            opens, and `warnings()` says so of the cue. These say their
            sentences in the same words - the same `under`, the same owner (the
            last device whose prefix the address sits below), the same three
            things a device must declare to be asked - and DocumentTests' `door:`
            cases hold them together: whatever these let through is saved and
            read back. */
        bool addressUnder (const std::string& address, const std::string& prefix)
        {
            return address == prefix || address.rfind (prefix + "/", 0) == 0;
        }

        /*  UNDER ANY ROOT OF A DEVICE'S ROW, which may name several with spaces
            between them (audit 2026-12-26, B14): a Yamaha console's answers at
            four, and compared as one string no address was ever under it. */
        bool addressUnderRow (const std::string& address, const std::string& prefixRow)
        {
            const auto prefixes = tree::prefixesOf (prefixRow);

            return std::any_of (prefixes.begin(), prefixes.end(),
                                [&address] (const std::string& prefix) { return addressUnder (address, prefix); });
        }

        template <typename Visit>
        void eachMount (const juce::ValueTree& show, Visit&& visit)
        {
            for (const auto& mounts : show)
                if (mounts.getType().toString() == "Mounts")
                    for (const auto& mount : mounts)
                        if (mount.hasProperty (juce::Identifier ("prefix")))
                            visit (mount);
        }

        bool triggerCollides (const juce::ValueTree& show, const std::string& address)
        {
            if (address.empty())
                return false;

            auto collides = addressUnder (address, "/godot");

            eachMount (show, [&] (const juce::ValueTree& mount)
            {
                const auto prefix = mount[juce::Identifier ("prefix")].toString().toStdString();

                if (! prefix.empty() && addressUnderRow (address, prefix))
                    collides = true;
            });

            return collides;
        }

        bool isOscTrigger (const juce::ValueTree& node)
        {
            if (node.getType().toString() != "Trigger")
                return false;

            const auto kind = node[juce::Identifier ("kind")].toString();
            return kind.isEmpty() || kind == "osc";
        }

        bool anyOscTriggerUnder (const juce::ValueTree& node, const std::string& prefix)
        {
            if (prefix.empty())
                return false;

            if (isOscTrigger (node))
                if (const auto address = node[juce::Identifier ("address")].toString().toStdString();
                    ! address.empty() && addressUnderRow (address, prefix))
                    return true;

            for (const auto& child : node)
                if (anyOscTriggerUnder (child, prefix))
                    return true;

            return false;
        }

        /*  WHETHER A DEVICE CAN BE ASKED, in the document's terms and in the
            words `tree::MountDeclaration::canBeAsked` uses at run time: one
            that describes itself, and answers OSCQuery at a query port, or a
            `get` on the wire, or a console's `notify` (namespace draft §57,
            AFL; DP.10).

            `validate()` SAID ONLY THE FIRST OF THE THREE until 2026-12-24. It
            was written when OSCQuery was the one way to ask and was not moved
            with §57, so a cue verified by a `get` device or a Yamaha console -
            which the engine asks and the door took - was a show the reader
            refused: the fault of audit A9 once more, found by the door's own
            new refusal failing blackbox.wires. One function now, asked by
            both. */
        bool mountCanBeAsked (const juce::ValueTree& mount)
        {
            if (mount[juce::Identifier ("namespace")].toString().isEmpty())
                return false;

            const auto readback = mount[juce::Identifier ("readback")].toString();

            if (readback == "oscquery")
                return static_cast<int> (mount[juce::Identifier ("queryPort")]) > 0;

            return readback == "get" || readback == "notify";
        }

        juce::ValueTree deviceAt (const juce::ValueTree& show, const std::string& address)
        {
            /*  THE DEVICE WITH THE LONGEST ROOT the address sits below, as the
                engine sends to and asks (`tree::prefixMatchLength`). */
            juce::ValueTree owner;
            std::size_t longest = 0;

            eachMount (show, [&] (const juce::ValueTree& mount)
            {
                const auto length = tree::prefixMatchLength (address, mount[juce::Identifier ("prefix")]
                                                                          .toString().toStdString());

                if (length > longest)
                {
                    longest = length;
                    owner = mount;
                }
            });

            return owner;
        }

        bool canBeVerified (const juce::ValueTree& show, const std::string& address)
        {
            const auto owner = deviceAt (show, address);
            return owner.isValid() && mountCanBeAsked (owner);
        }

        /*  A whole object asked at once: one about to be born, or one as a
            write would leave it. True when a reopen would refuse it - or, for a
            cue told to wait for an answer nobody can give, when the door does:
            such a show opens now, with the cue marked (namespace draft §202),
            and what is being written still has somebody there to say it to. */
        bool reopenRefuses (const juce::ValueTree& show, const juce::ValueTree& node)
        {
            const auto text = [&node] (const char* row)
            {
                return node[juce::Identifier (row)].toString().toStdString();
            };

            if (isOscTrigger (node))
                return triggerCollides (show, text ("address"));

            if (node.getType().toString() == "Osc")
                return text ("wait") == "verified" && ! canBeVerified (show, text ("address"));

            if (node.getType().toString() == "Mount")
                return anyOscTriggerUnder (show, text ("prefix"));

            return false;
        }

        //  The most channels a processor's input is given: many more than any has.
        constexpr int widestSlot = 1024;

        /*  A PROCESSOR'S INPUT as `validate()` judges one (audit 2026-12-26,
            B104): under its device's own root, and inside its bus. */
        bool slotRefused (const juce::ValueTree& show, const juce::ValueTree& mount, const juce::ValueTree& slot)
        {
            const auto prefix = mount[juce::Identifier ("prefix")].toString().toStdString();
            const auto address = slot[juce::Identifier ("address")].toString().toStdString();

            if (! prefix.empty() && tree::prefixMatchLength (address, prefix) == 0)
                return true;

            const auto busId = slot[juce::Identifier ("bus")].toString();

            if (busId.isNotEmpty())
                for (const auto& bus : show.getChildWithName ("Audio"))
                    if (bus.hasType ("Bus") && bus[idProperty].toString() == busId)
                        return static_cast<int> (slot.getProperty ("firstChannel", 0)) + static_cast<int> (slot.getProperty ("width", 1))
                                 > static_cast<int> (bus.getProperty ("width", 1));

            return false;
        }

        /*  A LIST AN OBJECT IS BORN WITH that its reader would refuse, by the
            judges `setAttribute` asks of one written after (B104). */
        bool bornListRefused (const juce::ValueTree& node, const juce::ValueTree& parent)
        {
            const auto text = [&node] (const char* row)
            {
                return node[juce::Identifier (row)].toString().toStdString();
            };

            if (node.hasType ("Fade"))
                return ! readFadePoints (text ("points")).problem.empty()
                        || (! text ("curveShape").empty() && ! cue::readShapePoints (text ("curveShape")).has_value())
                        || (! text ("fallShape").empty() && ! cue::readShapePoints (text ("fallShape")).has_value());

            if (node.hasType ("Curve"))
            {
                std::string problem;
                const auto range = readLaneRange (text ("range"), problem);
                return ! problem.empty() || ! readLane (text ("points"), range).problem.empty();
            }

            if (node.hasType ("Send"))
                return ! readLevelLane (text ("levelLane")).problem.empty() || ! readPanLane (text ("panLane")).problem.empty()
                        || (! parent.hasType ("Media") && ! (text ("levelLane") + text ("panLane")).empty());

            if (node.hasType ("Media"))
                for (int at = 0; at < node.getNumProperties(); ++at)
                {
                    const auto name = node.getPropertyName (at).toString().toStdString();

                    if (name == "levelLane" && ! readLevelLane (text ("levelLane")).problem.empty())
                        return true;

                    if (name.size() > 4 && name.compare (name.size() - 4, 4, "Lane") == 0
                          && cue::isParamLane (std::string_view (name).substr (0, name.size() - 4))
                          && ! readParamLane (std::string_view (name).substr (0, name.size() - 4), text (name.c_str())).problem.empty())
                        return true;
                }

            return false;
        }

        /*  THE SAME OF A WHOLE BRANCH ARRIVING, a paste's (audit 2026-12-26,
            B13), and with it the widths a route's or a feed's gains are
            shaped for: what is wrong in it, in words, or nothing.

            BUT NOT A CUE THAT WAITS FOR AN ANSWER NOBODY HERE CAN GIVE (the
            author, 2026-12-28: "make paste mark the cue instead of refusing").
            A show that holds one opens with the cue marked (`warnings`), and a
            scene copied from it, or into a show without that desk, comes in the
            same way: one cue of twenty kept the other nineteen out. */
        std::string branchReopenRefuses (const ShowDocument& document, const juce::ValueTree& show,
                                         const juce::ValueTree& node)
        {
            const auto type = node.getType().toString().toStdString();

            if (type != "Osc" && reopenRefuses (show, node))
                return "an OSC trigger listens at " + node[juce::Identifier ("address")].toString().toStdString()
                         + ", where Go.dot or a device of this show answers";

            if ((type == "Route" || type == "Feed")
                  && ! coefficientsFit (countTokens (node[juce::Identifier ("gains")].toString().toStdString()),
                                        destinationWidth (document, node)))
                return "a cue is routed to an output that has another width here";

            for (const auto& child : node)
                if (auto said = branchReopenRefuses (document, show, child); ! said.empty())
                    return said;

            return {};
        }

        std::vector<std::string> splitAddress (const std::string& address)
        {
            std::vector<std::string> parts;
            std::size_t i = 0;

            while (i < address.size())
            {
                while (i < address.size() && address[i] == '/')
                    ++i;

                const auto start = i;

                while (i < address.size() && address[i] != '/')
                    ++i;

                if (i > start)
                    parts.push_back (address.substr (start, i - start));
            }

            return parts;
        }
    }

    //==============================================================================
    namespace
    {
        /*  A CUE THAT SOUNDS: a media cue, or a mic cue (Phase 9b). The two
            carry the `sound` rows - level, routing, EQ, inserts, sends - and so
            take the children that are made of them: a route, a feed, a send,
            an insert of a plugin. What names a file - a range, a split, a
            media cue's Insert - stays the media cue's. */
        bool isSoundingCue (const juce::ValueTree& cue)
        {
            /*  AND AN AUX (namespace draft §93): a shared rack channel holds a
                sound of its own - its sends, routes, inserts and direct out. */
            return cue.hasType ("Media") || cue.hasType ("Mic")
                     || (cue.hasType ("Channel") && cue["access"].toString() == "shared");
        }

        bool isAuxChannel (const juce::ValueTree& node)
        {
            return node.hasType ("Channel") && node["access"].toString() == "shared";
        }

        /*  WHETHER `owner` SENDING INTO `busId` MAKES AN AUX HEAR ITSELF
            (namespace draft §176, BUE): `owner` an aux, and `busId` the aux
            itself or one that comes back to it by the sends between the auxes
            of its rack. A cue is never in a loop - nothing sends into a cue. */
        bool sendClosesLoop (const juce::ValueTree& owner, const std::string& busId)
        {
            if (! isAuxChannel (owner))
                return false;

            std::vector<cue::AuxEdge> edges;

            for (const auto& channel : owner.getParent())
                if (isAuxChannel (channel))
                    for (const auto& send : channel)
                        if (send.hasType ("Send"))
                            edges.push_back ({ channel[idProperty].toString().toStdString(),
                                               send["bus"].toString().toStdString() });

            return cue::closesAuxLoop (edges, owner[idProperty].toString().toStdString(), busId);
        }

        double levelOf (const juce::ValueTree& send)
        {
            return osc::parseDouble (send.getProperty ("level", "0").toString().toStdString()).value_or (0.0);
        }

        /*  THE ADDRESSES OF A `node.setMany`, as the key its writes coalesce
            on: every first of a pair, sorted, one to a line - a newline being
            the one character no address the tree publishes holds. Whatever is
            not a string is left out; such a set is refused anyway, and the
            key it leaves behind only has to differ from a drag's.

            A MACHINE ROW IS NO PART OF THE KEY (namespace draft §58, RD.3): a
            set that mixes the show's rows with the machine's reaches a backup
            without its machine pairs, so the key there is the show's addresses
            alone, and it has to be the same key here, or a write that joins on
            one machine would open a step on the other. */
        std::string addressSetOf (const std::vector<osc::Value>& args)
        {
            std::vector<std::string> addresses;

            for (std::size_t at = 0; at < args.size(); at += 2)
                if (args[at].isString() && ! Schema::isMachineAddress (args[at].getString()))
                    addresses.push_back (args[at].getString());

            std::sort (addresses.begin(), addresses.end());

            std::string key;

            for (const auto& address : addresses)
                key += (key.empty() ? "" : "\n") + address;

            return key;
        }
    }

    //==============================================================================
    std::string_view ShowDocument::elementForKind (std::string_view kind)
    {
        if (kind == "memo")  return "Cue";
        if (kind == "group") return "Group";
        if (kind == "media") return "Media";
        if (kind == "mic")   return "Mic";
        if (kind == "video") return "Video";
        if (kind == "fade")  return "Fade";
        if (kind == "transport") return "Transport";
        if (kind == "osc")   return "Osc";
        if (kind == "midi")  return "Midi";
        if (kind == "start") return "Start";
        if (kind == "process") return "Process";
        if (kind == "timecode") return "Timecode";
        if (kind == "script") return "Script";
        if (kind == "radio") return "Radio";
        return {};
    }

    std::string_view ShowDocument::containerSegmentFor (std::string_view element)
    {
        /*  THE ELEMENTS THAT ARE ADDRESSED WITHOUT AN IDENTIFIER, because there
            is only one of each: `/godot/document/name`, `/godot/audio/tracks`,
            `/godot/list/focus`. A container carries facts about the collection
            rather than about any member of it, and a collection has no id to
            look it up by.

            THE SEGMENT STAYS SINGULAR for `Lists`, and that is deliberate
            rather than an inconsistency: `/godot/list/<id>/standby` and
            `/godot/list/focus` are one container read two ways, and a client
            walking the tree should not have to learn that one of them is
            spelled differently. The parameter table's owner token is `lists`
            because a table row belongs to an element; the address is what a
            person types. */
        if (element == "Show")    return "document";
        if (element == "Audio")   return "audio";
        if (element == "Lists")   return "list";
        if (element == "Network") return "network";

        /*  SINGULAR, as `Lists` is: `/godot/port/inputs` and
            `/godot/port/<id>/name` are one container read two ways, and a
            client walking the tree should not have to learn that one of them
            is spelled differently. An identifier is eight characters of
            Crockford base32, so it can never be the word `inputs`. */
        if (element == "MidiPorts") return "port";

        /*  And the same for Phase 6's two: `/godot/surface/order` beside
            `/godot/surface/<id>/name`, `/godot/dca/order` beside
            `/godot/dca/<id>/trim`. */
        if (element == "Surfaces") return "surface";
        if (element == "Dcas")     return "dca";

        /*  And Phase 9a's: `/godot/plugin/order` beside `/godot/plugin/<id>/name`. */
        if (element == "Plugins")  return "plugin";

        /*  And Phase 9b's: `/godot/input/order` beside `/godot/input/<id>/name`. */
        if (element == "Inputs")   return "input";

        /*  And Phase 8a's: `/godot/canvas/order` beside `/godot/canvas/<id>/name`,
            `/godot/videoOutput/displays` beside `/godot/videoOutput/<id>/canvas`. */
        if (element == "Canvases")     return "canvas";
        if (element == "VideoOutputs") return "videoOutput";

        /*  And namespace draft §44's: `/godot/videoInput/available` beside
            `/godot/videoInput/<id>/sender`. */
        if (element == "VideoInputs")  return "videoInput";
        if (element == "VideoInserts") return "videoInsert";

        /*  And namespace draft §51's: `/godot/serial/<id>/path`. */
        if (element == "SerialPorts")  return "serial";

        /*  And namespace draft §38's: `/godot/cueTemplate/order` beside
            `/godot/cueTemplate/<id>/name`. */
        if (element == "CueTemplates") return "cueTemplate";

        /*  And namespace draft §74's: `/godot/binding/order` beside
            `/godot/binding/<id>/target`. */
        if (element == "Bindings")     return "binding";

        /*  And namespace draft §59's, a container with no members at all:
            `/godot/sync/frameRate`, as `/godot/network/strictSenders`. */
        if (element == "Sync")         return "sync";
        return {};
    }

    std::string_view ShowDocument::ownerForElement (std::string_view element)
    {
        /*  A Group is a Cue (PRD §3.6), so both are addressed as `cue` — a
            client that has an identifier does not have to know which it got,
            and a cue that becomes a group keeps its address. */
        if (element == "Cue" || element == "Group" || element == "Media"
              || element == "Mic" || element == "Video" || element == "Fade"
              || element == "Transport" || element == "Osc" || element == "Midi"
              || element == "Start" || element == "Process" || element == "Timecode"
              || element == "Script" || element == "Radio") return "cue";
        if (element == "Lists")                     return "lists";
        /*  A header and a footer are addressed by nothing: they carry no
            attribute but their identifier, and the cues inside them are
            addressed as cues like any other. Naming an owner for them would be
            promising a `/godot/header/<id>/…` that has nothing in it. */
        if (element == "Header" || element == "Footer" || element == "Persistent")
            return {};
        if (element == "Route")                     return "route";
        if (element == "Range")                     return "range";
        if (element == "Section")                   return "section";
        if (element == "Marker")                    return "marker";
        if (element == "Port")                      return "port";
        if (element == "Trigger")                   return "trigger";

        /*  AN OSC CUE'S FURTHER MESSAGE (namespace draft 45), at
            /godot/message/<id>. */
        if (element == "Message")                   return "message";
        if (element == "Curve")                     return "curve";
        if (element == "List")                      return "list";
        if (element == "Mount")                     return "mount";
        if (element == "Bus")                       return "bus";
        if (element == "Show")                      return "document";
        if (element == "Audio")                     return "audio";

        /*  WHETHER THIS SHOW LISTENS TO STRANGERS, and later which interfaces
            it listens on. A container beside Audio carrying a value of its
            own, for the reason Audio does: whether a message from a sender
            nobody declared is obeyed is a fact about the whole show, not
            about any one device in it. */
        if (element == "Network")                   return "network";
        if (element == "MidiPorts")                 return "ports";

        /*  A SLOT AND A RACK CHANNEL ANSWER DIFFERENTLY, and they have to: this
            is the by-kind half of the `refers` check, so `feed/@slot` naming a
            rack channel and `insert/@channel` naming a processor input are both
            caught here rather than at run time. They share the owner `slot` for
            the rows they have in common; what they do not share is the word
            this returns. */
        if (element == "Slot")                      return "slot";
        if (element == "Channel")                   return "rackChannel";
        if (element == "Feed")                      return "feed";
        if (element == "Insert")                    return "insert";
        if (element == "Send")                      return "send";
        if (element == "Fx")                        return "fx";

        /*  `Rack` is addressed by nothing, like `Mounts` and like a header: a
            container that holds channels and carries nothing of its own. */
        if (element == "Rack")                      return {};

        /*  PHASE 6. A STRIP ANSWERS `strip` and not `slot`, for the reason a
            rack channel answers `rackChannel`: this is the by-kind half of the
            `refers` check, and a Feed whose `slot` named a fader would
            otherwise pass it. It is still ADDRESSED as a slot - see
            `addressOwnerFor` below. */
        if (element == "Surfaces")                  return "surfaces";
        if (element == "Surface")                   return "surface";
        if (element == "Strip")                     return "strip";
        if (element == "Dcas")                      return "dcas";
        if (element == "Dca")                       return "dca";

        /*  PHASE 9a. The plugin set and its entries, under Audio. */
        if (element == "Plugins")                   return "plugins";
        if (element == "Plugin")                    return "plugin";

        /*  PHASE 9b. The named inputs and their container, under Audio. */
        if (element == "Inputs")                    return "inputs";
        if (element == "Input")                     return "input";

        /*  PHASE 8a. The canvases, the video outputs and their containers. */
        if (element == "Canvases")                  return "canvases";
        if (element == "Canvas")                    return "canvas";
        if (element == "VideoOutputs")              return "videoOutputs";
        if (element == "VideoOutput")               return "videoOutput";
        if (element == "Zone")                      return "zone";

        /*  NAMESPACE DRAFT §44. The video inputs and their container. */
        if (element == "VideoInputs")               return "videoInputs";
        if (element == "VideoInput")                return "videoInput";
        if (element == "VideoInserts")              return "videoInserts";
        if (element == "VideoInsert")               return "videoInsert";

        /*  NAMESPACE DRAFT §38. The cue templates and their container. */
        if (element == "CueTemplates")              return "cueTemplates";
        if (element == "CueTemplate")               return "cueTemplate";

        /*  NAMESPACE DRAFT §74. The bindings and their collection. */
        if (element == "Bindings")                  return "bindings";
        if (element == "Binding")                   return "binding";

        /*  NAMESPACE DRAFT §51. A serial port; its container carries nothing. */
        if (element == "Serial")                    return "serial";

        /*  NAMESPACE DRAFT §59. The show's timecode settings, a container
            carrying values of its own, as Network does. */
        if (element == "Sync")                      return "sync";

        return {};
    }

    std::string_view ShowDocument::addressOwnerFor (std::string_view element)
    {
        /*  The places the two answers differ, and the reason is in the header:
            a rack channel, a processor input and a strip share an address
            space and not a kind. Everything else is addressed under its own
            owner. */
        if (element == "Channel")                   return "slot";
        if (element == "Strip")                     return "slot";

        return ownerForElement (element);
    }

    //==============================================================================
    void ShowDocument::ensureContainers (juce::ValueTree& root)
    {
        /*  THE CONTAINERS EVERY SHOW HAS, made here so that a document which
            arrived from a file has them too.

            A fresh document gets them from the constructor, and for a long
            while that was the whole story - but `adopt` REPLACES the root, so
            a show read off a disk has exactly the containers its file happened
            to carry. A hand-written show.xml with no <Mounts/> could not be
            given a device at all: `createMount` asks for the container by name
            and inserts into whatever it gets, which for an absent one is an
            invalid tree and a refusal nobody could act on. That was latent
            long before this file grew a <Network/>; it is fixed here rather
            than in each create, because the next container would forget it too.

            EMPTY AND SILENT. The caller is either the constructor, before the
            listener is attached, or `adopt`, which is a swap and not an edit -
            so no history, no change count, and a show that is opened and saved
            untouched gains an empty element or two in its file and nothing
            else. */
        /*  IN THE ORDER THE SCHEMA DECLARES THEM, because the canonical
            writer keeps the order it is given and a golden file compares byte
            for byte: adding them in any other order would write a show whose
            containers read differently from one somebody opened. */
        /*  BEFORE <Sync> WHEN THERE IS ONE, since it is the last of the show's
            children (namespace draft §59, AHE): a file that carried it and
            lacked an older container gains that one in its place, not after
            the timecode settings. */
        for (const auto* name : { "Lists", "Mounts", "MidiPorts", "Network", "Surfaces", "Dcas" })
            if (! root.getChildWithName (name).isValid())
                root.addChild (juce::ValueTree (name), root.indexOf (root.getChildWithName ("Sync")), nullptr);

        /*  AND <Sync> ITSELF, ALWAYS AND LAST: the frame rate has a default
            and the destinations are empty until somebody names them, so a
            show that never thought about timecode carries an empty element,
            and `node.set` reaches `/godot/sync/frameRate` in every show. */
        if (! root.getChildWithName ("Sync").isValid())
            root.addChild (juce::ValueTree ("Sync"), -1, nullptr);
    }

    namespace
    {
        /*  HOW MUCH UNDO KEEPS. JUCE's own are 30000 bytes of actions and thirty
            steps, and a step made by a drag is the drag's every write: a few
            seconds on an EQ band left the last thirty steps and nothing before
            them (audit 2026-12-26, B20, B108). Eight megabytes, and never fewer
            than five hundred steps. */
        constexpr int undoUnitsKept = 8'000'000;
        constexpr int undoStepsKept = 500;
    }

    ShowDocument::ShowDocument()
        : showNode (juce::Identifier (juce::String (std::string (Schema::rootElement)))),
          registry (IdRegistry::withSystemEntropy())
    {
        /*  The containers exist from the start, empty. A show with no lists
            still has a Lists element, so the file has an obvious place to put
            the first one and a diff that adds a list touches one line rather
            than three. */
        ensureContainers (showNode);

        /*  Audio is a container like the other two, but unlike them it carries
            a value of its own, and that value has no default: `tracks` is the
            polyphony ceiling and every show has to state it. A fresh document
            says zero, which is a real answer - a show with no audio - and not
            a placeholder standing in for one. */
        juce::ValueTree audio { "Audio" };
        audio.setProperty ("tracks", 0, nullptr);

        /*  WHERE THE SCHEMA DECLARES IT, after <Mounts> - ensureContainers'
            rule, for its reason. Appended, as it was until 2026-10-05, it came
            after <Dcas>, and every show built from a fresh document - File >
            New, and the first importer to be checked against the published
            grammar - wrote a show.xml that `wfg validate` passed and
            `scripts/validate-show.py` refused. */
        showNode.addChild (audio, showNode.indexOf (showNode.getChildWithName ("Mounts")) + 1, nullptr);

        makeHistories();

        /*  LAST, so that building the empty containers above does not count as
            three changes to a document nobody has opened yet. A fresh document
            is at revision 1 and stays there until somebody writes something. */
        showNode.addListener (this);
        rebuildIdIndex();
    }

    EditResult ShowDocument::configureAudio (const audio::AudioSettings& settings)
    {
        if (isLocked()) return EditResult::failed (reason::locked);
        if (! audio::validAudioSettings (settings)) return EditResult::failed (reason::badValue);
        const std::pair<const char*, std::string> fields[] {
            { "enabled", settings.enabled ? "true" : "false" },
            { "deviceType", settings.deviceType }, { "outputDevice", settings.outputDevice },
            { "inputDevice", settings.inputDevice }, { "bufferSize", std::to_string (settings.bufferSize) },
            { "inputPatch", settings.inputPatch }, { "outputPatch", settings.outputPatch }
        };
        for (const auto& [name, value] : fields)
            if (const auto result = setAttribute (std::string ("/godot/audio/") + name, value); ! result.ok)
                return result;
        return EditResult::succeeded();
    }

    ShowDocument::ShowDocument (ShowDocument&& other)
        : showNode (juce::ValueTree()), registry (IdRegistry::withSystemEntropy())
    {
        *this = std::move (other);
    }

    ShowDocument& ShowDocument::operator= (ShowDocument&& other)
    {
        if (this == &other)
            return *this;

        showNode.removeListener (this);
        other.showNode.removeListener (&other);

        showNode = std::move (other.showNode);
        registry = std::move (other.registry);
        changeCount = other.changeCount;
        showChangeCount = other.showChangeCount;

        /*  REBUILT EMPTY, NOT CARRIED. The header argues it; what it costs here
            is one line, and what a carried history would have cost is a stack of
            actions holding ref-counted handles into a tree that has just changed
            owner. The coalescing key goes with them: a window measured against a
            write made by the document this one was moved from would be a window
            about somebody else's gesture. */
        makeHistories();
        forgetCoalescing();
        undoSuppressions = 0;
        machineEditing = false;
        engineStepPending = false;
        keeping = nullptr;
        poolHold = 0;
        poolsLeft.clear();

        //  The index is about the tree, which has just changed hands (§88, AVB).
        other.byId.clear();
        other.heldTwice.clear();
        idWalks.store (other.idWalks.load (std::memory_order_relaxed), std::memory_order_relaxed);

        showNode.addListener (this);
        rebuildIdIndex();
        return *this;
    }

    void ShowDocument::makeHistories()
    {
        for (auto& domain : histories)
            domain = std::make_unique<juce::UndoManager> (undoUnitsKept, undoStepsKept);

        //  The agent's steps with them (§159): rebuilt empty, never carried.
        agentHistory.clear();
        agentStepOpen = false;
        lastShowWrite.clear();
    }

    void ShowDocument::forgetCoalescing() noexcept
    {
        lastWriteAddress.clear();
        lastWriteOrigin.clear();
        lastWriteTick = 0;
        lastWriteHeld = false;
    }

    ShowDocument::~ShowDocument()
    {
        showNode.removeListener (this);
    }

    void ShowDocument::adopt (juce::ValueTree newRoot, IdRegistry newRegistry)
    {
        /*  A HATCH, NOT A DOOR, and the edit lock is deliberately not asked
            here.

            This is the fifth writer of the document and it goes through none
            of the four doors: it is how `Bundle::open` loads a show, and since
            PR 5.5 it is how `document.revert` and `document.recover` replace one
            (Bundle.cpp).
            It does not edit the show, it swaps it - and because `locked` is an
            attribute of the root it swaps THE LOCK too, for whatever the
            loaded state.xml says. A revert of a bundle saved unlocked would
            silently unlock a locked session.

            Guarding it here would be wrong twice. The load that opens a
            locked bundle comes through here with nothing locked yet (the lock
            arrives a moment later, restored from state.xml through
            `setAttribute`), so a guard would never fire when it mattered and
            would refuse the loads that are not edits at all. And a guard that
            did fire would leave the caller holding a half-opened bundle. So
            the refusal belongs to the COMMANDS that open this hatch on a live
            show - revert and recover check `isLocked()` in their handlers,
            before they read a byte - and the hatch itself stays what it is: a
            replacement of the show, lock included (namespace draft §14.11). */

        /*  The listener follows the document. A listener left on the tree that
            was just replaced would report nothing (nobody writes to it any
            more) and would outlive nothing, but it would also mean the NEW tree
            is unwatched - so every edit after a load would be invisible to
            `revision()`, and a cache built before the load would look current
            for ever. */
        /*  AND THE ONE PLACE A SUPPRESSION EARNS ITS KEEP, today. Nothing under
            here writes through a door, so what the scope buys is the rule rather
            than a behaviour: a hatch is not an edit, and anything a later phase
            adds inside it is not one either. */
        const ScopedUndoSuppression suppressed { *this };

        /*  THE HISTORY GOES WITH THE SHOW IT IS ABOUT. Every action on the stack
            holds a ref-counted handle into the graph that is about to be
            replaced, so an uncleared stack would keep the previous show alive in
            memory and undo into a tree nobody can see. Cleared BEFORE the swap,
            so the old show's last handles are dropped while it is still the
            show. */
        for (auto& domain : histories)
            domain->clearUndoHistory();

        agentHistory.clear();
        agentStepOpen = false;
        lastShowWrite.clear();
        forgetCoalescing();

        showNode.removeListener (this);

        showNode = std::move (newRoot);
        registry = std::move (newRegistry);

        /*  BEFORE THE LISTENER, so that giving a loaded show the containers it
            was missing does not count as an edit to it. See ensureContainers. */
        ensureContainers (showNode);

        showNode.addListener (this);

        //  Every identifier of the show just taken over (namespace draft §88, AVB).
        rebuildIdIndex();

        /*  A load is the largest change there is - to the show half as much as
            to the whole, which is why a verb that has just opened a bundle
            stamps its session AFTER the load rather than before it. */
        bumpStructure();
    }

    void ShowDocument::valueTreePropertyChanged (juce::ValueTree& node,
                                                 const juce::Identifier& property)
    {
        ++changeCount;

        /*  WHICH FILE THIS VALUE LIVES IN, asked of the same column the two
            writers ask (CanonicalXml.cpp and EphemeralState.cpp both filter on
            `persist`), so the dot and the files cannot disagree about what a
            save would write. Looked up by the element the property landed on,
            which is what makes a Group's inherited Cue rows answer as Cue rows
            do - Schema applies that rule once, and this reads its result.

            A row the schema does not know counts as show: see `showRevision()`
            for why guessing dirty is the safe way to be wrong.

            A ROW THAT PERSISTS NOWHERE is not one it does not know. Since
            2026-10-05 one of them is held on the node itself - a cue's
            `override` mark (`setOverride`) - and it is in neither file, so it
            moves `revision()`, which the caches want, and never the dot. */
        const auto elementName = node.getType().toString().toStdString();
        const auto propertyName = property.toString().toStdString();
        const auto* attribute = Schema::instance().attribute (elementName, propertyName);

        if (attribute == nullptr)
            if (const auto* element = Schema::instance().element (elementName);
                element != nullptr && element->derivedAttribute (propertyName) != nullptr)
                return;

        if (attribute == nullptr || attribute->persist() == Persist::show)
        {
            ++showChangeCount;
            stampShowWrite (node);

            if (historyMoving)
                movedRows.push_back ({ node, property });
            else if (recordingAgent())
                agentHistory.back().values.push_back ({ node, property, {} });
            else if (undoSuppressions == 0 && ! machineEditing)
                countOperatorsWrite (node, property);
        }
    }

    //==============================================================================
    // The agent's own history (namespace draft §159, BNR, BNY)
    //==============================================================================

    void ShowDocument::countOperatorsWrite (const juce::ValueTree& node, const juce::Identifier& property)
    {
        for (auto& step : agentHistory)
            for (auto& value : step.values)
                if (value.node == node && value.property == property
                      && (value.since.empty() || value.since.back() != sharedStep))
                    value.since.push_back (sharedStep);
    }

    void ShowDocument::noteSharedStep()
    {
        //  Nothing of the agent's to tell the steps apart for: they are not kept.
        if (agentHistory.empty())
        {
            sharedDone.clear();
            sharedUndone.clear();
            return;
        }

        //  The history's own word on whether there is a step: one that wrote nothing is none to undo.
        if (histories[static_cast<std::size_t> (UndoDomain::document)]->getNumActionsInCurrentTransaction() == 0)
            return;

        sharedDone.push_back (sharedStep);
        sharedUndone.clear();
    }

    std::vector<ShowDocument::AgentStep::Value> ShowDocument::standingThrough (Move move, const std::vector<AgentStep::Value>& standing)
    {
        /*  WHICH STEP IT WAS, and not which rows moved (proofread 2026-12-28,
            07-document 5): a gesture that ended where it began moves none, and
            counted by its rows it was never seen to go. Nought is one from
            before the agent's first, which wrote over nothing of the agent's. */
        auto& from = move == Move::undo ? sharedDone : sharedUndone;
        auto& to = move == Move::undo ? sharedUndone : sharedDone;
        std::uint64_t moved = 0;

        if (! from.empty())
        {
            moved = from.back();
            from.pop_back();
        }

        to.push_back (moved);
        ++sharedStep;           // what is written next is a step of its own, as the history has it

        std::vector<AgentStep::Value> out;
        std::vector<std::pair<juce::ValueTree, juce::Identifier>> seen;

        for (const auto& row : movedRows)
        {
            if (std::find (seen.begin(), seen.end(), row) != seen.end())
                continue;

            seen.push_back (row);

            //  The last thing the agent left there is what stands, or does not.
            for (auto step = agentHistory.rbegin(); step != agentHistory.rend(); ++step)
            {
                const auto value = std::find_if (step->values.begin(), step->values.end(), [&row] (const AgentStep::Value& v)
                                                 { return v.node == row.first && v.property == row.second; });

                if (step->undone || value == step->values.end())
                    continue;

                if (std::find (value->since.begin(), value->since.end(), moved) == value->since.end())
                    for (const auto& was : standing)
                        if (was.node == value->node && was.property == value->property)
                            out.push_back (was);

                break;
            }
        }

        movedRows.clear();
        return out;
    }

    void ShowDocument::stampShowWrite (const juce::ValueTree& node)
    {
        static const juce::Identifier idKey { "id" };

        for (auto at = node; at.isValid(); at = at.getParent())
            if (at.hasProperty (idKey))
            {
                const auto id = at[idKey].toString().toStdString();
                auto& stamp = lastShowWrite[id];

                //  What an agent's step wrote over, for when it is taken back.
                if (recordingAgent())
                    agentHistory.back().stampsBefore.try_emplace (id, stamp);

                stamp = showChangeCount;
                return;
            }
    }

    std::uint64_t ShowDocument::lastWriteInside (const juce::ValueTree& node) const
    {
        static const juce::Identifier idKey { "id" };

        std::uint64_t latest = 0;

        if (node.hasProperty (idKey))
            if (const auto found = lastShowWrite.find (node[idKey].toString().toStdString());
                found != lastShowWrite.end())
                latest = found->second;

        for (const auto& child : node)
            latest = std::max (latest, lastWriteInside (child));

        return latest;
    }

    void ShowDocument::noteChild (const juce::ValueTree& parent, const juce::ValueTree& child,
                                  ChildChange change)
    {
        stampShowWrite (parent);

        if (historyMoving && change == ChildChange::added && child.isValid())
            broughtBack.push_back (child);

        if (historyMoving && change == ChildChange::removed && child.isValid())
            takenOut.push_back (child);

        if (! recordingAgent() || ! child.isValid())
            return;

        auto& step = agentHistory.back();
        auto& list = change == ChildChange::added   ? step.added
                   : change == ChildChange::removed ? step.removed
                                                    : step.moved;
        /*  AND WHERE ONE CAME FROM that the step takes from its place to put it in
            another: not where the step itself had put it. */
        const auto its = [&child] (const AgentStep::Child& c) { return c.child == child; };
        const auto origin = change == ChildChange::removed
                              && std::none_of (step.added.begin(), step.added.end(), its)
                              && std::none_of (step.removed.begin(), step.removed.end(), its);

        list.push_back ({ parent, child, origin ? parent : juce::ValueTree() });
    }

    void ShowDocument::openAgentStep (const std::string& commandName, std::int64_t tick)
    {
        AgentStep step;
        step.command = commandName;
        step.tick = tick;
        step.beside = sharedStep;
        step.history = std::make_unique<juce::UndoManager>();
        step.history->beginNewTransaction (juce::String (commandName));

        agentHistory.push_back (std::move (step));
        agentStepOpen = true;
    }

    void ShowDocument::closeAgentStep()
    {
        if (! agentStepOpen)
            return;

        agentStepOpen = false;
        auto& step = agentHistory.back();

        /*  A COMMAND THAT WROTE NOTHING TO THE SHOW IS NO STEP: a read, a
            refusal, an `agent.undo` (whose writes go on no history). Dropped
            before it is numbered, so the numbers have no gaps. */
        if (! step.history->canUndo())
        {
            agentHistory.pop_back();
            return;
        }

        step.number = nextAgentStep++;
        step.closedAt = showChangeCount;

        /*  SETTLED: what the step left, read now. A value is kept once, with
            what it holds; a child only where the step left it - one added and
            taken away again inside the same command (a set tried and put back)
            is no part of what it did. */
        std::vector<AgentStep::Value> values;

        for (const auto& written : step.values)
            if (std::none_of (values.begin(), values.end(), [&] (const AgentStep::Value& v)
                              { return v.node == written.node && v.property == written.property; }))
                values.push_back ({ written.node, written.property,
                                    written.node.getProperty (written.property) });

        step.values = std::move (values);

        const auto settle = [] (std::vector<AgentStep::Child>& list, auto&& stillSo)
        {
            std::vector<AgentStep::Child> kept;

            for (const auto& c : list)
                if (stillSo (c)
                      && std::none_of (kept.begin(), kept.end(),
                                       [&] (const AgentStep::Child& k) { return k.child == c.child; }))
                    kept.push_back (c);

            list = std::move (kept);
        };

        //  One brought from elsewhere in the show, and from where.
        for (auto& made : step.added)
            for (const auto& left : step.removed)
                if (left.child == made.child && left.from.isValid())
                    made.from = left.from;

        settle (step.added,   [] (const AgentStep::Child& c) { return c.child.getParent() == c.parent; });
        settle (step.removed, [] (const AgentStep::Child& c) { return ! c.child.getParent().isValid(); });
        settle (step.moved,   [&step] (const AgentStep::Child& c)
                {
                    return c.child.getParent() == c.parent
                        && std::none_of (step.added.begin(), step.added.end(),
                                         [&] (const AgentStep::Child& a) { return a.child == c.child; });
                });

        while (agentHistory.size() > agentStepLimit)
            agentHistory.pop_front();
    }

    std::vector<ShowDocument::AgentStepView> ShowDocument::agentSteps() const
    {
        std::vector<AgentStepView> out;

        for (const auto& step : agentHistory)
            if (step.number != 0)
                out.push_back ({ step.number, step.command, step.tick, step.undone });

        return out;
    }

    void ShowDocument::seatAgentSteps (std::uint64_t numbered)
    {
        closeAgentStep();
        nextAgentStep = numbered + 1;

        //  The last of them the last numbered; one the leader never counted has no number, and is in no list.
        for (auto step = agentHistory.rbegin(); step != agentHistory.rend(); ++step)
            step->number = numbered > 0 ? numbered-- : 0;
    }

    namespace
    {
        /*  An object as a person reads it: its kind and its identifier, or its
            kind alone for a part that has none. */
        std::string described (const juce::ValueTree& node)
        {
            static const juce::Identifier idKey { "id" };

            auto kind = node.getType().toString().toLowerCase().toStdString();

            if (node.hasProperty (idKey))
                kind += " " + node[idKey].toString().toStdString();

            return kind;
        }

        bool inside (const juce::ValueTree& node, const juce::ValueTree& within)
        {
            for (auto at = node; at.isValid(); at = at.getParent())
                if (at == within)
                    return true;

            return false;
        }
    }

    std::string ShowDocument::whatDiffers (const AgentStep& step, Since writtenSince) const
    {
        for (const auto& value : step.values)
        {
            //  Where an output or an input starts is worked out from all of them, and nobody's word (C27).
            if (value.property.toString() == "firstChannel" && (value.node.hasType ("Bus") || value.node.hasType ("Input")))
                continue;

            //  A value on something the step itself took away is part of that.
            if (std::any_of (step.removed.begin(), step.removed.end(),
                             [&] (const AgentStep::Child& r) { return inside (value.node, r.child); }))
                continue;

            if (! isInShow (value.node))
            {
                //  Gone with the operator's own step, it says nothing for or against what else the step wrote.
                if (writtenSince == Since::ignored)
                    continue;

                return described (value.node) + " was deleted since";
            }

            const auto now = value.node.getProperty (value.property);
            const auto same = value.after.isVoid() ? ! value.node.hasProperty (value.property)
                                                   : value.node.hasProperty (value.property)
                                                       && now.equalsWithSameType (value.after);

            if (! same)
                return described (value.node) + " " + value.property.toString().toStdString()
                       + " was changed since";
        }

        for (const auto& made : step.added)
        {
            if (made.child.getParent() != made.parent || ! isInShow (made.child))
                return described (made.child) + " was moved or deleted since";

            if (writtenSince == Since::counts && lastWriteInside (made.child) > step.closedAt)
                return described (made.child) + " was changed since";

            //  Brought from somewhere that is no longer there, it would go back into nothing.
            if (made.from.isValid() && ! isInShow (made.from)
                  && std::none_of (step.removed.begin(), step.removed.end(),
                                   [&] (const AgentStep::Child& r) { return inside (made.from, r.child); }))
                return "the place " + described (made.child) + " came from was deleted since";
        }

        for (const auto& gone : step.removed)
        {
            if (gone.child.getParent().isValid())
                return described (gone.child) + " is back in the show";

            if (! isInShow (gone.parent))
                return "the place " + described (gone.child) + " came from was deleted since";
        }

        for (const auto& moved : step.moved)
            if (moved.child.getParent() != moved.parent)
                return described (moved.child) + " was moved since";

        return {};
    }

    /*  ONE OF THE AGENT'S STEPS TAKEN BACK, OR MADE AGAIN: its writes on no
        history, and none of them somebody's since. An object it had written on
        has the stamp from before it again, or the step that made that object was
        "changed since" for ever by one that has been taken back; and a step made
        again as it was left is closed again now (second reading, 2026-12-28). */
    bool ShowDocument::moveAgentStep (AgentStep& step, Move move)
    {
        std::vector<std::pair<std::string, std::uint64_t>> stamps;

        if (move == Move::undo)
        {
            step.untouched = std::all_of (step.added.begin(), step.added.end(), [&] (const AgentStep::Child& made)
                                          { return lastWriteInside (made.child) <= step.closedAt; })
                          && std::all_of (step.stampsBefore.begin(), step.stampsBefore.end(), [&] (const auto& before)
                                          {
                                              const auto now = lastShowWrite.find (before.first);
                                              return now == lastShowWrite.end() || now->second <= step.closedAt;
                                          });

            for (const auto& before : step.stampsBefore)
                if (const auto now = lastShowWrite.find (before.first); now != lastShowWrite.end() && now->second <= step.closedAt)
                    stamps.push_back (before);
        }

        //  Not a write of the operator's on an older step's row.
        historyMoving = true;
        const auto moved = move == Move::undo ? step.history->undo() : step.history->redo();
        historyMoving = false;
        movedRows.clear();

        if (! moved)
            return false;

        //  Over what the operator has undone or made again beneath it since (audit 2027-01-02, C59).
        if (move == Move::undo)
        {
            historyMoving = true;

            for (auto& value : step.values)
                if (value.beneath.has_value() && value.beneath->isVoid())
                    value.node.removeProperty (value.property, nullptr);
                else if (value.beneath.has_value())
                    value.node.setProperty (value.property, *value.beneath, nullptr);

            historyMoving = false;
            movedRows.clear();
        }

        step.undone = move == Move::undo;

        for (const auto& [id, stamp] : stamps)
            lastShowWrite[id] = stamp;

        if (move == Move::undo)
            for (auto& value : step.values)
                value.under = value.node.getProperty (value.property);
        else if (step.untouched)
            step.closedAt = showChangeCount;

        return true;
    }

    ShowDocument::AgentUndo ShowDocument::undoAgentStep (std::uint64_t number)
    {
        const auto found = std::find_if (agentHistory.begin(), agentHistory.end(),
                                         [number] (const AgentStep& s)
                                         { return number != 0 && s.number == number; });

        if (found == agentHistory.end())
            return { false, reason::nothingToUndo,
                     "agent step " + std::to_string (number) + " is not in the list", {} };

        if (found->undone)
            return { false, reason::nothingToUndo,
                     "agent step " + std::to_string (number) + " was already taken back", {} };

        if (const auto differs = whatDiffers (*found); ! differs.empty())
            return { false, reason::changedSince, differs, {} };

        const auto standbys = watchStandbys (showNode);
        const auto problems = validate().size();
        const std::array<HardwareOf, 2> wired { hardwareNow (LayoutSide::outputs), hardwareNow (LayoutSide::inputs) };

        if (! moveAgentStep (*found, Move::undo))
            return { false, reason::nothingToUndo,
                     "agent step " + std::to_string (number) + " could not be taken back", {} };

        //  As `undo` does: a delete taken back gives its identifiers back to the show.
        rebuildRegistry();
        settleTwins();

        /*  NOR A SHOW THAT WOULD NOT OPEN, this way round either (audit
            2026-12-27, document-2): the operator's gains of three on an output
            the agent made three wide. */
        if (const auto wrong = validate(); wrong.size() > problems)
        {
            moveAgentStep (*found, Move::redo);
            rebuildRegistry();
            settleTwins();
            return { false, reason::changedSince, "what was written since needs it: " + wrong.back(), {} };
        }

        for (const auto side : { LayoutSide::outputs, LayoutSide::inputs })
            settleLayout (side, wired[static_cast<std::size_t> (side)], hardwareNow (side));

        //  And as `undo` does for a pointer left on a cue the step unmade (A11).
        for (const auto& [list, goesTo] : standbyRepairs (showNode, standbys))
            setAttribute ("/godot/list/" + list + "/standby", goesTo);

        return { true, {}, {}, found->command };
    }

    //==============================================================================
    juce::ValueTree ShowDocument::findById (std::string_view id) const
    {
        if (id.empty())
            return {};

        /*  FROM THE INDEX (namespace draft §88, AVB). The walk below was linear
            "and deliberately so: a show holds thousands of objects, not
            millions", with the fix named for when it showed up in a profile -
            "a cache invalidated in one place, not a second map maintained in
            five". It showed up: a show holds thousands of objects, and an OSC
            cue's messages are read one by one by address, so a cue of 5,300
            messages walked the show 21,000 times at its GO. The one place is
            the document's own listener. */
        const std::string key { id };

        if (heldTwice.contains (key))
        {
            idWalks.fetch_add (1, std::memory_order_relaxed);
            return findByIdWalk (id);
        }

        const auto found = byId.find (key);

        if (found == byId.end())
            return {};

        if (found->second[idProperty].toString().toStdString() == key && isInShow (found->second))
            return found->second;

        /*  An entry an in-place change of `id` left behind: the walk says what
            holds it now. Nothing in the show changes an identifier where it
            stands, so this is the safety and not the path. */
        idWalks.fetch_add (1, std::memory_order_relaxed);
        return findByIdWalk (id);
    }

    bool ShowDocument::isInShow (const juce::ValueTree& node) const
    {
        auto top = node;

        while (top.getParent().isValid())
            top = top.getParent();

        return top == showNode;
    }

    void ShowDocument::indexNode (const juce::ValueTree& node)
    {
        if (! node.hasProperty (idProperty))
            return;

        const auto key = node[idProperty].toString().toStdString();

        if (key.empty())
            return;

        const auto [entry, made] = byId.try_emplace (key, node);

        if (made || entry->second == node)
            return;

        /*  TWO NODES, ONE IDENTIFIER: the one already held is still the show's
            and still carries it, so the walk decides between them from now
            on. Otherwise the held one is a leftover and this node takes its
            place. */
        if (entry->second[idProperty].toString().toStdString() == key && isInShow (entry->second))
            heldTwice.insert (key);
        else
            entry->second = node;
    }

    void ShowDocument::indexSubtree (const juce::ValueTree& node)
    {
        indexNode (node);

        for (const auto& child : node)
            indexSubtree (child);
    }

    void ShowDocument::unindexSubtree (const juce::ValueTree& node)
    {
        if (node.hasProperty (idProperty))
        {
            const auto key = node[idProperty].toString().toStdString();

            if (const auto found = byId.find (key); found != byId.end() && found->second == node)
            {
                byId.erase (found);

                /*  The other node that carried it, if the show had two, is the
                    one the index holds from now on. */
                if (heldTwice.contains (key))
                    if (const auto other = findByIdWalk (key); other.isValid())
                        byId.emplace (key, other);
            }
        }

        for (const auto& child : node)
            unindexSubtree (child);
    }

    void ShowDocument::rebuildIdIndex()
    {
        byId.clear();
        heldTwice.clear();
        indexSubtree (showNode);
    }

    juce::ValueTree ShowDocument::findByIdWalk (std::string_view id) const
    {
        if (id.empty())
            return {};

        const juce::String wanted { juce::String (std::string (id)) };

        /*  Depth-first over the whole tree, the first in document order. */
        struct Search
        {
            static juce::ValueTree find (const juce::ValueTree& node, const juce::String& target)
            {
                if (node.hasProperty (idProperty) && node[idProperty].toString() == target)
                    return node;

                for (const auto& child : node)
                    if (auto found = find (child, target); found.isValid())
                        return found;

                return {};
            }
        };

        return Search::find (showNode, wanted);
    }

    //==============================================================================
    juce::ValueTree ShowDocument::containerElementFor (std::string_view segment) const
    {
        if (segment == "document") return showNode;
        if (segment == "audio")    return showNode.getChildWithName ("Audio");
        if (segment == "list")     return showNode.getChildWithName ("Lists");
        if (segment == "network")  return showNode.getChildWithName ("Network");
        if (segment == "port")     return showNode.getChildWithName ("MidiPorts");
        if (segment == "surface")  return showNode.getChildWithName ("Surfaces");
        if (segment == "dca")      return showNode.getChildWithName ("Dcas");
        if (segment == "canvas")   return showNode.getChildWithName ("Canvases");
        if (segment == "videoOutput") return showNode.getChildWithName ("VideoOutputs");
        if (segment == "videoInput")  return showNode.getChildWithName ("VideoInputs");
        if (segment == "videoInsert") return showNode.getChildWithName ("VideoInserts");
        if (segment == "cueTemplate") return showNode.getChildWithName ("CueTemplates");
        if (segment == "serial")      return showNode.getChildWithName ("SerialPorts");
        if (segment == "sync")        return showNode.getChildWithName ("Sync");
        if (segment == "binding")     return showNode.getChildWithName ("Bindings");
        return {};
    }

    Resolved ShowDocument::resolve (const std::string& address) const
    {
        Resolved out;

        const auto parts = splitAddress (address);

        // /godot/<owner>/<id>/<attribute>, or /godot/document/<attribute>.
        if (parts.size() < 3 || parts[0] != "godot")
            return out;

        const auto& owner = parts[1];

        juce::ValueTree node;
        std::string attributeName;

        /*  A CONTAINER ADDRESS HAS THREE PARTS, an object address has four, and
            the count is what tells them apart rather than the word. `list` is
            now BOTH - `/godot/list/focus` names the collection and
            `/godot/list/<id>/standby` names one of its members - so a branch on
            the owner word alone would have had to choose, and choosing would
            have meant spelling the container differently for no reason a client
            could see. */
        const auto container = parts.size() == 3 ? containerElementFor (owner)
                                                 : juce::ValueTree {};

        if (container.isValid())
        {
            /*  The elements that carry facts about a COLLECTION rather than
                about any member: the show itself, the audio rig's track count,
                and which list has the focus. None has an identifier, because
                there is only one of each. */
            node = container;
            attributeName = parts[2];
        }
        else
        {
            if (parts.size() == 3)
                return out;

            if (parts.size() != 4)
                return out;

            node = findById (parts[2]);
            attributeName = parts[3];

            if (! node.isValid())
                return out;

            /*  The owner word has to match what was actually found, so that
                /godot/list/<a cue's id>/name does not quietly address the cue.
                An identifier alone is unambiguous; the word is there for the
                reader, and a reader that can be wrong is worse than no reader. */
            if (addressOwnerFor (node.getType().toString().toStdString()) != owner)
                return out;
        }

        const auto element = node.getType().toString().toStdString();
        out.attribute = Schema::instance().attribute (element, attributeName);

        if (out.attribute == nullptr)
        {
            /*  Not an attribute of the document - but it may still be a node
                the parameter tree publishes, computed from the structure. Say
                which, so a refusal can name the real reason. */
            if (const auto* schemaElement = Schema::instance().element (element))
            {
                out.attribute = schemaElement->derivedAttribute (attributeName);
                out.isDerived = out.attribute != nullptr;
            }
        }

        if (out.attribute != nullptr)
            out.node = node;

        return out;
    }

    //==============================================================================
    bool ShowDocument::isLocked() const
    {
        /*  An absent attribute IS its default, and the row's default is
            false: a show nobody has locked is not locked.

            Read as the stored var rather than through `getAttribute`, because
            there is exactly one way a lock reaches the tree - `setAttribute`,
            from a client's write or from state.xml; the reader refuses a
            show.xml carrying one as engine state - and that door typed it as
            a boolean on the way in, never as the text "true". And because
            this is asked by every door, and need not parse an address to
            answer. */
        return static_cast<bool> (showNode[lockedProperty]);
    }

    std::optional<EditResult> ShowDocument::refuseIfLocked() const
    {
        if (! isLocked())
            return std::nullopt;

        return EditResult::failed (reason::locked);
    }

    //==============================================================================
    std::string_view undoDomainWord (UndoDomain domain) noexcept
    {
        /*  Spelled out rather than defaulted, so that adding Phase 6's domain
            to the enum and forgetting its word is a build failure here rather
            than an empty string a client cannot address. */
        switch (domain)
        {
            case UndoDomain::document: return "document";
        }

        return {};
    }

    std::optional<UndoDomain> undoDomainForWord (std::string_view word) noexcept
    {
        if (word == undoDomainWord (UndoDomain::document))
            return UndoDomain::document;

        return std::nullopt;
    }

    std::optional<std::string> readTimecodeLabel (std::string_view text)
    {
        /*  READ BY THE PURE READER and written back at 25: the rate only
            decides the separator before the frames, which the stored text
            never takes from it (AHF). */
        const auto label = timecode::parseLabel (text);

        if (! label.has_value())
            return std::nullopt;

        return timecode::formatLabel (*label, timecode::Rate::fps25);
    }

    std::optional<std::string> readMemberTime (std::string_view text, std::string_view source)
    {
        if (text.empty())
            return std::string {};

        /*  THE WALL CLOCK'S GRAMMAR IS A CLOCK TRIGGER'S (namespace draft §60,
            AIL): the one reader, `secondOfDayFor`, so a member's time and a
            trigger's are the same words. Kept as typed - the reader takes one
            spelling only, so there is nothing to put right. */
        const auto ofTheClock = [text]() -> std::optional<std::string>
        {
            const std::string typed (text);

            if (cue::secondOfDayFor (typed) < 0)
                return std::nullopt;

            return typed;
        };

        if (source == "clock")
            return ofTheClock();

        if (source == "ltc" || source == "mtc")
            return readTimecodeLabel (text);

        /*  No source to read it under: either grammar. They cannot be confused,
            eleven characters against eight. */
        if (auto label = readTimecodeLabel (text))
            return label;

        return ofTheClock();
    }

    void ShowDocument::beginTransaction (const std::string& commandName,
                                         std::int64_t tick,
                                         const std::string& writeOrigin,
                                         const std::vector<osc::Value>& args,
                                         bool held)
    {
        //  Every command that is the show's ends a machine edit (RD.3), and an engine step never opened (RD.6).
        machineEditing = false;
        engineStepPending = false;
        closeAgentStep();

        /*  AN AGENT'S COMMAND OPENS A STEP ON ITS OWN HISTORY (§159, BNR) and
            nothing on the shared one: no transaction begun there and the
            coalescing key left alone, so an operator's drag on either side of
            it goes on joining as though the agent had not written. */
        if (origin::isAgent (writeOrigin))
        {
            openAgentStep (commandName, tick);
            return;
        }

        /*  ONLY A `node.set` HAS AN ADDRESS TO COALESCE ON, and everything else
            leaves this empty - which is how a create, a delete, a move and an
            `undo` each break a run without needing a rule of their own.

            AND A `node.setMany` ITS SET OF THEM (namespace draft §30.11): one
            gesture over several cues writes the same addresses on every frame
            of a drag, so the same set from the same origin within the window
            joins, exactly as one address does. As a set - sorted, one to a
            line - so the order a client lists them in is no part of the key;
            and a set of one is its address, so it joins a `node.set` to the
            same place, which is the same gesture. */
        const auto address = (commandName == "node.set" && ! args.empty() && args[0].isString())
                               ? args[0].getString()
                               : commandName == "node.setMany" ? addressSetOf (args)
                                                               : std::string {};

        const auto captured = (commandName == "fx.capture" && ! args.empty() && args[0].isString())
                                ? args[0].getString()
                                : std::string {};

        openStep (commandName, tick, writeOrigin, address, captured, held && ! address.empty());
    }

    void ShowDocument::noteHold (const std::string& holdOrigin, bool lastLetGo) noexcept
    {
        machineEditing = false;
        engineStepPending = false;
        closeAgentStep();

        /*  A PLAIN RUN IS BROKEN, as the hold's own transaction always broke
            it: a touch was never the middle of an inspector's drag. A HELD RUN
            IS LEFT ALONE but by its own origin's last let-go, which is where
            the two hands' gesture ends. */
        if (! lastWriteHeld || (lastLetGo && holdOrigin == lastWriteOrigin))
            forgetCoalescing();
    }

    void ShowDocument::openStep (const std::string& commandName, std::int64_t tick, const std::string& writeOrigin,
                                 const std::string& address, const std::string& captured, bool held)
    {
        /*  The address is tested FIRST and the arithmetic is behind it, so the
            tick difference is only ever computed against a tick a real write
            stamped. `tick >= lastWriteTick` is there for the caller that hands
            them out of order: a window measured backwards is not a window. */
        const auto joinsOpenTransaction = ! address.empty()
                                            && ! held
                                            && ! lastWriteHeld
                                            && address == lastWriteAddress
                                            && writeOrigin == lastWriteOrigin
                                            && tick >= lastWriteTick
                                            && tick - lastWriteTick <= coalescingWindowTicks;

        /*  TWO HANDS, ONE STEP (§125, BFC): a held write joins a held run from
            its origin within the window, whatever the address. */
        const auto joinsHeldRun = held
                                    && lastWriteHeld
                                    && writeOrigin == lastWriteOrigin
                                    && tick >= lastWriteTick
                                    && tick - lastWriteTick <= coalescingWindowTicks;

        /*  A PLUGIN'S STATE JOINS THE TURN THAT LEFT IT (the author's decision
            of 2026-09-25: "one Undo"). The editing helper keeps a plugin's
            whole state with the cue a moment after the hand stops, as
            `fx.capture` - and when the last write was a turn of THAT insert's
            parameters, from the same origin, within the window, the capture
            is part of the same thing somebody did and joins its step. Keyed on
            logged ticks and origins, so a replay splits exactly as the session
            did. A capture after anything else - an impulse response loaded,
            which moves no parameter - is a step of its own. */
        const auto turnPrefix = "/godot/fx/" + captured + "/p";

        const auto joinsTurn = ! captured.empty()
                                 && lastWriteAddress.size() > turnPrefix.size()
                                 && lastWriteAddress.compare (0, turnPrefix.size(), turnPrefix) == 0
                                 && lastWriteAddress[turnPrefix.size()] >= '0'
                                 && lastWriteAddress[turnPrefix.size()] <= '9'
                                 && writeOrigin == lastWriteOrigin
                                 && tick >= lastWriteTick
                                 && tick - lastWriteTick <= captureJoinWindowTicks;

        if (! joinsOpenTransaction && ! joinsHeldRun && ! joinsTurn)
        {
            /*  EVERY DOMAIN, because which one a command writes to is the
                command's business and not this hook's, and naming a transaction
                on a history the command turns out not to touch costs nothing:
                `beginNewTransaction` sets a flag and a name and allocates
                nothing at all. An empty transaction never becomes a step. */
            noteSharedStep();

            for (auto& domain : histories)
                domain->beginNewTransaction (juce::String (commandName));

            ++sharedStep;
        }

        lastWriteAddress = address;
        lastWriteOrigin = writeOrigin;
        lastWriteTick = tick;
        lastWriteHeld = held;
    }

    void ShowDocument::beginEngineEdit (const std::string& commandName, std::int64_t tick,
                                        const std::vector<osc::Value>& args)
    {
        /*  NOTHING IS BEGUN HERE: the key the step would open with is kept, and
            the first write that asks for the show's history opens it
            (`openPendingEngineStep`). A record that writes none leaves the open
            step, the coalescing key and every flag JUCE holds as they were - an
            UndoManager has no way to take back a `beginNewTransaction` it was
            told, so the only way not to end a drag is never to say it. */
        machineEditing = false;
        engineStepPending = true;
        closeAgentStep();
        pendingStepName = commandName;
        pendingStepTick = tick;
        pendingStepAddress = (commandName == "node.set" && ! args.empty() && args[0].isString())
                               ? args[0].getString()
                               : commandName == "node.setMany" ? addressSetOf (args)
                                                               : std::string {};
    }

    void ShowDocument::openPendingEngineStep()
    {
        if (! engineStepPending)
            return;

        engineStepPending = false;
        //  An engine record is never a plugin's captured state: that is the window's (`fx.capture`).
        openStep (pendingStepName, pendingStepTick, std::string (origin::engine), pendingStepAddress, std::string {});
    }

    /*  WHAT THE AGENT WROTE AND NOBODY HAS WRITTEN OVER (audit 2026-12-26, B109;
        BNR: "the operator's undo never takes them back"). JUCE's own undo of a
        value puts back what its step found, whatever has been written since -
        so the agent's, written after the operator's on the same row, went with
        the operator's. Read before an undo or a redo, and put back after it. */
    std::vector<ShowDocument::AgentStep::Value> ShowDocument::agentValuesStanding() const
    {
        std::vector<AgentStep::Value> standing, seen;

        for (auto step = agentHistory.rbegin(); step != agentHistory.rend(); ++step)
        {
            if (step->undone)
                continue;

            for (const auto& value : step->values)
            {
                if (std::any_of (seen.begin(), seen.end(), [&value] (const AgentStep::Value& v)
                                 { return v.node == value.node && v.property == value.property; }))
                    continue;

                seen.push_back (value);

                if (value.node.getProperty (value.property).equalsWithSameType (value.after))
                    standing.push_back (value);
            }
        }

        return standing;
    }

    void ShowDocument::putAgentValuesBack (const std::vector<AgentStep::Value>& standing)
    {
        const auto put = [] (juce::ValueTree node, const juce::Identifier& property, const juce::var& value)
        {
            if (value.isVoid())
                node.removeProperty (property, nullptr);
            else
                node.setProperty (property, value, nullptr);
        };

        std::vector<std::pair<AgentStep::Value, juce::var>> owed;

        for (const auto& value : standing)
            if (isInShow (value.node) && ! value.node.getProperty (value.property).equalsWithSameType (value.after))
                owed.push_back ({ value, value.node.getProperty (value.property) });

        if (owed.empty())
            return;

        /*  AND NOT ONE THE SHOW WOULD NOT OPEN WITH (audit 2026-12-27,
            document-2). It was judged as it was written, against what the undone
            step had made: gains of three beside an output that is two wide again,
            an input under a root its device no longer has. The reader's own
            judge, asked only when there is something to put back. */
        historyMoving = true;
        const auto before = validate().size();

        for (const auto& [value, was] : owed)
            put (value.node, value.property, value.after);

        if (validate().size() > before)
        {
            for (const auto& [value, was] : owed)
                put (value.node, value.property, was);

            auto tried = 0;

            for (const auto& [value, was] : owed)
            {
                if (++tried > mostTried)
                    break;

                put (value.node, value.property, value.after);

                if (validate().size() > before)
                    put (value.node, value.property, was);
            }
        }

        historyMoving = false;
        movedRows.clear();
    }

    std::vector<std::string> ShowDocument::problemsBesideAgent() const
    {
        return agentHistory.empty() ? std::vector<std::string> {} : validate();
    }

    /*  Whether a step of the agent's that was taken back can be made again: what
        it wrote on holds what it held once the step was gone, and what it moved
        about is where it was then. One that wrote over another
        that stays taken back has nothing under it, and taking it back once more
        would bring that one's value. */
    bool ShowDocument::canComeAgain (const AgentStep& step) const
    {
        const auto within = [] (const std::vector<AgentStep::Child>& children, const juce::ValueTree& node)
        {
            return std::any_of (children.begin(), children.end(),
                                [&node] (const AgentStep::Child& c) { return inside (node, c.child); });
        };

        const auto stands = [&] (const juce::ValueTree& node) { return isInShow (node) || within (step.added, node); };

        //  Written on an object that went with another of the agent's steps, it goes with it too.
        const auto wentWithAnother = [&] (const juce::ValueTree& node)
        {
            return ! stands (node) && std::any_of (agentHistory.begin(), agentHistory.end(), [&] (const AgentStep& other)
                                                   { return &other != &step && other.undone && within (other.added, node); });
        };

        return std::all_of (step.values.begin(), step.values.end(), [&] (const AgentStep::Value& value)
                            { return ! wentWithAnother (value.node)
                                  && value.node.getProperty (value.property).equalsWithSameType (value.under); })
            && std::all_of (step.added.begin(), step.added.end(), [&] (const AgentStep::Child& made)
                            { return made.child.getParent() == made.from && stands (made.parent); })
            && std::all_of (step.removed.begin(), step.removed.end(), [&] (const AgentStep::Child& gone)
                            { return gone.child.getParent() == gone.parent && isInShow (gone.parent); })
            && std::all_of (step.moved.begin(), step.moved.end(), [&] (const AgentStep::Child& moved)
                            { return isInShow (moved.child) && stands (moved.parent); });
    }

    namespace
    {
        //  The objects a list of problems names, each in square brackets as `validate` has it.
        std::set<std::string> namedIn (const std::vector<std::string>& problems, const std::vector<std::string>& but)
        {
            std::set<std::string> out;

            for (const auto& problem : problems)
                if (std::find (but.begin(), but.end(), problem) == but.end())
                    for (auto open = problem.find ('['); open != std::string::npos; open = problem.find ('[', open + 1))
                        if (const auto close = problem.find (']', open); close != std::string::npos)
                            out.insert (problem.substr (open + 1, close - open - 1));

            return out;
        }

        bool isNamed (const juce::ValueTree& node, const std::set<std::string>& names)
        {
            static const juce::Identifier idKey { "id" };
            return node.hasProperty (idKey) && names.count (node[idKey].toString().toStdString()) > 0;
        }

        bool isOnNamed (const juce::ValueTree& node, const std::set<std::string>& names)
        {
            for (auto at = node; at.isValid(); at = at.getParent())
                if (isNamed (at, names))
                    return true;

            return false;
        }

        void nameAll (const juce::ValueTree& node, std::set<std::string>& names)
        {
            static const juce::Identifier idKey { "id" };

            if (node.hasProperty (idKey))
                names.insert (node[idKey].toString().toStdString());

            for (const auto& child : node)
                nameAll (child, names);
        }

        bool holdsNamed (const juce::ValueTree& node, const std::set<std::string>& names)
        {
            return isNamed (node, names)
                || std::any_of (node.begin(), node.end(), [&names] (const juce::ValueTree& child) { return holdsNamed (child, names); });
        }
    }

    /*  THE AGENT'S STEPS TAKEN BACK TOGETHER, newest first, until the show says
        no more against itself than it did, and then those given back that were
        not what it was about (proofread 2026-12-28, B9). One at a time was not
        enough: an input the agent made and then aimed is two steps, and the
        show opens only once both are gone.

        ONLY THOSE MADE SINCE THE STEP THAT MOVED, `sharedMoved`: the show opened
        before it with every older one in place, so none of them is what does not
        fit now, and what the operator has put on an older one is not to go with
        it. Of the newer ones, the operator's own writes on them are undone
        already, theirs being a history taken back from its end.

        FALSE WHERE NOTHING HELPS, and then not one of them has moved. */
    bool ShowDocument::takeBackWhatNoLongerFits (const std::vector<std::string>& problemsBefore, std::uint64_t sharedMoved)
    {
        const auto found = problemsBesideAgent();
        const auto allowed = problemsBefore.size();

        if (found.size() <= allowed)
            return true;

        auto wrong = found.size();

        const auto problems = [this]
        {
            rebuildRegistry();
            settleTwins();
            return validate().size();
        };

        //  One, then two, then four: a hundred steps are seven readings.
        std::vector<AgentStep*> taken;
        auto next = agentHistory.rbegin();

        for (std::size_t many = 1; wrong > allowed && next != agentHistory.rend() && next->beside >= sharedMoved; many *= 2)
        {
            for (std::size_t n = 0; n < many && next != agentHistory.rend() && next->beside >= sharedMoved; ++next)
                if (! next->undone && whatDiffers (*next, Since::ignored).empty() && moveAgentStep (*next, Move::undo))
                {
                    taken.push_back (&*next);
                    ++n;
                }

            wrong = problems();
        }

        std::reverse (taken.begin(), taken.end());

        if (wrong > allowed)
        {
            for (auto* step : taken)
                moveAgentStep (*step, Move::redo);

            rebuildRegistry();
            settleTwins();

            //  The first of what is new against it, for whoever pressed the key.
            for (const auto& problem : found)
                if (std::find (problemsBefore.begin(), problemsBefore.end(), problem) == problemsBefore.end())
                {
                    historyRefused = "the show would not open again - " + problem;
                    break;
                }

            return false;
        }

        /*  GIVEN BACK, oldest first: at once those that never touched what the show
            complained of, and then the others, a half at a time, and of a half that
            does not fit, its own halves. A step that finds nothing to stand on costs
            no reading, and out of readings the rest stay taken back: they are among
            those that did. */
        auto readings = mostTried;
        std::set<const AgentStep*> triedAlone;

        const std::function<void (const std::vector<AgentStep*>&)> giveBack = [&] (const std::vector<AgentStep*>& steps)
        {
            if (steps.empty() || readings <= 0)
                return;

            std::vector<AgentStep*> again;

            for (auto* step : steps)
                if (canComeAgain (*step) && moveAgentStep (*step, Move::redo))
                    again.push_back (step);

            if (again.empty())
                return;

            --readings;

            if (problems() <= allowed)
                return;

            for (auto step = again.rbegin(); step != again.rend(); ++step)
                moveAgentStep (**step, Move::undo);

            rebuildRegistry();
            settleTwins();

            if (again.size() == 1)
            {
                triedAlone.insert (again.front());
                return;
            }

            const auto middle = steps.begin() + static_cast<std::ptrdiff_t> (steps.size() / 2);
            giveBack ({ steps.begin(), middle });
            giveBack ({ middle, steps.end() });
        };

        auto names = namedIn (found, problemsBefore);

        const auto touchesThem = [&names] (const AgentStep* step)
        {
            const auto child = [&names] (const AgentStep::Child& c) { return holdsNamed (c.child, names) || isOnNamed (c.parent, names); };

            return std::any_of (step->values.begin(), step->values.end(),
                                [&names] (const AgentStep::Value& value) { return isOnNamed (value.node, names); })
                || std::any_of (step->added.begin(), step->added.end(), child)
                || std::any_of (step->removed.begin(), step->removed.end(), child);
        };

        std::vector<AgentStep*> besides, involved, rest;

        for (auto* step : taken)
        {
            if (! touchesThem (step))
            {
                besides.push_back (step);
                continue;
            }

            involved.push_back (step);

            /*  AND WHAT A LATER STEP DID TO WHAT THIS ONE MADE comes after it: the
                name of a group, a cue put into it. Asked before the group was back
                they had nothing to stand on, and were not asked again (second
                reading, 2026-12-28). */
            for (const auto& made : step->added)
                nameAll (made.child, names);
        }

        giveBack (besides);
        giveBack (involved);

        for (auto* step : taken)
            if (step->undone && triedAlone.count (step) == 0)
                rest.push_back (step);

        giveBack (rest);
        return true;
    }

    /*  WHAT THE MOVE PUT SOMEWHERE THAT IS NOT IN THE SHOW (second reading,
        2026-12-28): a cue the operator had dragged out of a group, back into it
        by their Undo, when the agent had deleted the group since. It was in no
        list and nothing said so. The agent's step that took the place away goes
        back with it. False where that cannot be. The same of a cue they had
        deleted from it, put back into a group that is nowhere. */
    bool ShowDocument::bringBackItsPlace (const std::vector<juce::ValueTree>& gone, const std::vector<juce::ValueTree>& tookOut)
    {
        for (const auto& child : gone)
        {
            if (! child.getParent().isValid() || isInShow (child))
                continue;

            const auto step = std::find_if (agentHistory.rbegin(), agentHistory.rend(), [&child] (const AgentStep& s)
            {
                return ! s.undone && std::any_of (s.removed.begin(), s.removed.end(),
                                                  [&child] (const AgentStep::Child& r) { return inside (child, r.child); });
            });

            /*  NOT A STEP OF THE AGENT'S THAT IS STILL IN THE LIST: gone with a group this
                very move took out, it goes with it; or that step is past the hundred,
                and there is no bringing its place back (audit 2027-01-02, C60). */
            if (step == agentHistory.rend())
            {
                auto top = child;

                while (top.getParent().isValid())
                    top = top.getParent();

                if (std::find (tookOut.begin(), tookOut.end(), top) == tookOut.end())
                    return false;

                continue;
            }

            if (! whatDiffers (*step, Since::ignored).empty() || ! moveAgentStep (*step, Move::undo) || ! isInShow (child))
                return false;

            rebuildRegistry();
            settleTwins();
        }

        return true;
    }

    std::optional<std::string> ShowDocument::undo (UndoDomain domain) { return moveHistory (domain, Move::undo); }
    std::optional<std::string> ShowDocument::redo (UndoDomain domain) { return moveHistory (domain, Move::redo); }

    std::optional<std::string> ShowDocument::moveHistory (UndoDomain domain, Move way)
    {
        closeAgentStep();
        historyRefused.clear();
        auto& manager = *histories[static_cast<std::size_t> (domain)];

        if (way == Move::undo ? ! manager.canUndo() : ! manager.canRedo())
            return std::nullopt;

        if (way == Move::undo)
            noteSharedStep();

        /*  READ BEFORE IT IS POPPED, because afterwards it names the transaction
            BEFORE the one that was taken back - and what the record has to carry
            is the name of the one this command actually unmade. */
        const auto name = (way == Move::undo ? manager.getUndoDescription() : manager.getRedoDescription()).toStdString();
        const auto standbys = watchStandbys (showNode);
        const auto agents = agentValuesStanding();
        const auto problems = problemsBesideAgent();

        /*  AND WHAT THE AGENT'S ROWS HOLD, whoever wrote it, with which of its steps
            stand: a move that is refused has to leave them so, and the history's own
            way back brings what a step found when it was made. */
        std::vector<AgentStep::Value> rows;
        std::vector<AgentStep*> stood;

        for (auto& step : agentHistory)
        {
            for (const auto& value : step.values)
                rows.push_back ({ value.node, value.property, value.node.getProperty (value.property) });

            if (! step.undone)
                stood.push_back (&step);
        }

        const auto move = [this, &manager] (Move to)
        {
            historyMoving = true;
            const auto moved = to == Move::undo ? manager.undo() : manager.redo();
            historyMoving = false;
            return moved;
        };

        const std::array<HardwareOf, 2> wired { hardwareNow (LayoutSide::outputs), hardwareNow (LayoutSide::inputs) };

        takenOut.clear();
        std::vector<juce::ValueTree> gone, tookOut;
        auto leftOut = false;

        {
            undoable::PutBackWatch watch;

            if (! move (way))
                return std::nullopt;

            tookOut = std::exchange (takenOut, {});
            gone = tookOut;
            gone.insert (gone.end(), watch.placed.begin(), watch.placed.end());
            leftOut = watch.leftOut;
        }

        const std::array<HardwareOf, 2> rewired { hardwareNow (LayoutSide::outputs), hardwareNow (LayoutSide::inputs) };

        /*  A REDO REBUILDS THE REGISTRY TOO, and for the mirrored reason: redoing
            a delete takes a subtree out again, and the identifiers under it have
            to go back to being free or the show slowly runs out of names it is
            allowed to draw. */
        rebuildRegistry();
        settleTwins();
        const auto stays = standingThrough (way, agents);
        auto& came = way == Move::undo ? sharedUndone : sharedDone;

        /*  AND WHAT THE OPERATOR'S HAS LEFT UNDER EACH (audit 2027-01-02, C59), which
            the first of the agent's steps on it since brings back when it is taken
            back. That step had found the value now undone. */
        std::vector<std::pair<AgentStep::Value*, std::optional<juce::var>>> wasBeneath;

        for (const auto& over : stays)
            for (auto& step : agentHistory)
            {
                if (step.undone || step.beside < came.back())
                    continue;

                const auto its = std::find_if (step.values.begin(), step.values.end(), [&over] (const AgentStep::Value& value)
                                               { return value.node == over.node && value.property == over.property; });

                if (its == step.values.end())
                    continue;

                wasBeneath.emplace_back (&*its, its->beneath);
                its->beneath = over.node.getProperty (over.property);
                break;
            }

        putAgentValuesBack (stays);

        /*  REFUSED WHERE THE SHOW WOULD NOT OPEN and nothing of the agent's can be
            taken back that would mend it (second reading, 2026-12-28): what the
            operator built on a step of the agent's that is gone since has nothing to
            come back to. Everything is as it was before the key. */
        const auto placeless = leftOut || ! bringBackItsPlace (gone, tookOut);

        if (placeless || ! takeBackWhatNoLongerFits (problems, came.back()))
        {
            if (placeless)
                historyRefused = "the agent has moved or deleted the place it goes back to since";

            for (auto& [value, was] : wasBeneath)
                value->beneath = was;

            for (auto* step : stood)
                if (step->undone)
                    moveAgentStep (*step, Move::redo);

            {
                //  Watched too: what was not there to be taken is not there to be put back.
                undoable::PutBackWatch watch;
                move (way == Move::undo ? Move::redo : Move::undo);
            }

            historyMoving = true;

            for (auto& was : rows)
            {
                if (was.after.isVoid())
                    was.node.removeProperty (was.property, nullptr);
                else if (! was.node.getProperty (was.property).equalsWithSameType (was.after))
                    was.node.setProperty (was.property, was.after, nullptr);
            }

            historyMoving = false;
            movedRows.clear();
            (way == Move::undo ? sharedDone : sharedUndone).push_back (came.back());
            came.pop_back();
            rebuildRegistry();
            settleTwins();
            forgetCoalescing();
            return std::nullopt;
        }

        forgetCoalescing();

        //  Two outputs half on one layout and half on the other are laid out again (audit 2027-01-02, C27).
        if (! agentHistory.empty())
            for (const auto side : { LayoutSide::outputs, LayoutSide::inputs })
                settleLayout (side, wired[static_cast<std::size_t> (side)], rewired[static_cast<std::size_t> (side)]);

        /*  A pointer whose cue the step unmade goes to the next that stands (A11);
            and a delete done again takes its cue from under the pointer again. */
        for (const auto& [list, goesTo] : standbyRepairs (showNode, standbys))
            setAttribute ("/godot/list/" + list + "/standby", goesTo);

        return name;
    }

    void ShowDocument::clearHistory()
    {
        /*  `adopt`'s clearing, without its swap: each domain's stack emptied and
            the coalescing key forgotten, so the next edit opens a step of its
            own rather than joining one that is gone. The registry is left as it
            is - an identifier a step held stays retired, which costs a name and
            never reuses one a client may still hold - and so are the counters:
            no row of either file moved. An engine step still waiting for its
            first write is dropped with the rest. */
        for (auto& domain : histories)
            domain->clearUndoHistory();

        //  And the agent's (§159): its steps were this machine's alone too.
        agentHistory.clear();
        agentStepOpen = false;

        engineStepPending = false;
        forgetCoalescing();
    }

    const juce::UndoManager& ShowDocument::history (UndoDomain domain) const noexcept
    {
        return *histories[static_cast<std::size_t> (domain)];
    }

    juce::UndoManager* ShowDocument::structuralHistory() noexcept
    {
        if (undoSuppressions > 0)
            return nullptr;

        //  An agent's command writes on its own step (§159, BNR).
        if (agentStepOpen)
            return agentHistory.back().history.get();

        /*  THE ENGINE'S STEP, OPENED NOW (RD.6): this is the first write of an
            engine record to the show's history, values and structure alike
            (`historyFor` comes here), so it is where that record's step begins. */
        openPendingEngineStep();

        return histories[static_cast<std::size_t> (UndoDomain::document)].get();
    }

    juce::UndoManager* ShowDocument::historyFor (const Attribute& attribute) noexcept
    {
        if (attribute.persist() != Persist::show || machineEditing)
            return nullptr;

        return structuralHistory();
    }

    void ShowDocument::beginMachineEdit() noexcept
    {
        /*  NOTHING ELSE: no transaction begun, so nothing is named and nothing
            is split, and the last write's address, origin and tick left as
            they were, so a drag on either side of this goes on joining exactly
            as it does on a machine that never saw it. */
        machineEditing = true;
        engineStepPending = false;
        closeAgentStep();
    }

    void ShowDocument::settleTwins()
    {
        const auto back = std::exchange (broughtBack, {});

        if (heldTwice.empty())
            return;

        /*  ONE NAME FOR TWO OBJECTS (audits 2026-12-26, B103, and 2026-12-27,
            document-3, document-7): a slice's or a pool's name is worked out from
            the show, so one deleted by the operator and made again by the agent
            has the name of the one waiting in the operator's history. Brought
            back beside it, the one that came back takes another, worked out the
            same way on every machine: two of a name is a show that does not
            open. On no history: a redo takes out the object, whatever it is
            called. */
        std::vector<juce::ValueTree> twins;

        const std::function<void (const juce::ValueTree&)> look = [&] (const juce::ValueTree& node)
        {
            if (node.hasProperty (idProperty) && heldTwice.contains (node[idProperty].toString().toStdString()))
                twins.push_back (node);

            for (const auto& child : node)
                look (child);
        };

        for (const auto& node : back)
            if (isInShow (node))
                look (node);

        for (auto node : twins)
        {
            const auto was = node[idProperty].toString().toStdString();
            const auto parent = node.getParent()[idProperty].toString().toStdString();

            if (const auto fresh = derivedIdFor ("again " + parent + "/" + was); ! fresh.empty())
            {
                node.setProperty (idProperty, juce::String (fresh), nullptr);
                registry.reserve (fresh);
            }
        }

        rebuildIdIndex();
        rebuildRegistry();
    }

    void ShowDocument::rebuildRegistry()
    {
        std::vector<std::string> present;
        collectIds (showNode, present);

        registry.clear();

        for (const auto& id : present)
            registry.reserve (id);
    }

    ShowDocument::ScopedUndoSuppression::ScopedUndoSuppression (ShowDocument& documentToSuppress) noexcept
        : target (documentToSuppress)
    {
        ++target.undoSuppressions;
    }

    ShowDocument::ScopedUndoSuppression::~ScopedUndoSuppression()
    {
        --target.undoSuppressions;
    }

    //==============================================================================
    ShowDocument::ScopedKeep::ScopedKeep (ShowDocument& documentToKeep)
        : target (documentToKeep), outer (documentToKeep.keeping),
          changesAt (documentToKeep.changeCount), showChangesAt (documentToKeep.showChangeCount)
    {
        target.keeping = this;
        target.showNode.addListener (this);
    }

    ShowDocument::ScopedKeep::~ScopedKeep()
    {
        target.showNode.removeListener (this);
        target.keeping = outer;
    }

    void ShowDocument::ScopedKeep::keepChild (Kept::What what, const juce::ValueTree& parent,
                                              const juce::ValueTree& child, int index)
    {
        if (target.keeping != this)
            return;

        Kept entry;
        entry.node = parent;
        entry.what = what;
        entry.child = child;
        entry.index = index;
        entry.onto = target.structuralHistory();
        kept.push_back (std::move (entry));
    }

    void ShowDocument::ScopedKeep::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child)
    {
        keepChild (Kept::What::added, parent, child, parent.indexOf (child));
    }

    void ShowDocument::ScopedKeep::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int index)
    {
        keepChild (Kept::What::removed, parent, child, index);
    }

    void ShowDocument::ScopedKeep::valueTreeChildOrderChanged (juce::ValueTree& parent, int from, int to)
    {
        keepChild (Kept::What::moved, parent, parent.getChild (to), from);
    }

    void ShowDocument::ScopedKeep::putBack()
    {
        /*  THE LAST FIRST, through the history each went on: a value written
            twice comes back to what it was before the first. Taken out of the
            scope first, since the putting back is heard by the same ears. */
        const auto undoing = std::exchange (kept, {});

        for (auto entry = undoing.rbegin(); entry != undoing.rend(); ++entry)
        {
            auto node = entry->node;

            if (entry->what != Kept::What::value)
            {
                std::vector<std::string> ids;
                target.collectIds (entry->child, ids);

                if (entry->what == Kept::What::added)
                {
                    undoable::removeChild (node, entry->child, entry->onto);

                    for (const auto& id : ids)
                        target.registry.release (id);
                }
                else if (entry->what == Kept::What::removed)
                {
                    undoable::addChild (node, entry->child, entry->index, entry->onto);

                    for (const auto& id : ids)
                        target.registry.reserve (id);
                }
                else
                {
                    undoable::moveChild (node, node.indexOf (entry->child), entry->index, entry->onto);
                }

                continue;
            }

            if (entry->had)
                node.setProperty (entry->property, entry->before, entry->onto);
            else
                node.removeProperty (entry->property, entry->onto);
        }

        /*  AND THE COUNTERS WITH THEM: the show is again what it was when the
            scope opened, so nothing a revision keys - a cache, the unsaved
            dot, the autosave - has anything new to see. */
        target.changeCount = changesAt;
        target.showChangeCount = showChangesAt;

        kept.clear();
    }

    void ShowDocument::keepBefore (const juce::ValueTree& node, const juce::Identifier& property,
                                   juce::UndoManager* onto)
    {
        if (keeping == nullptr)
            return;

        ScopedKeep::Kept entry;
        entry.node = node;
        entry.property = property;
        entry.had = node.hasProperty (property);
        entry.before = node[property];
        entry.onto = onto;
        keeping->kept.push_back (std::move (entry));
    }

    //==============================================================================
    EditResult ShowDocument::setOverride (const std::string& cueId, std::string_view word)
    {
        if (word != "on" && word != "off" && word != "file")
            return EditResult::failed (reason::badValue);

        auto cue = findById (cueId);

        if (! cue.isValid() || ownerForElement (cue.getType().toString().toStdString()) != "cue")
            return EditResult::failed (reason::badAddress);

        /*  A MARK IS ALWAYS A DIFFERENCE: switched to what the file says, the
            mark goes, so `on for this run` is never drawn on a cue that would have
            run anyway. No undo manager: a switch for this run is not an edit, and Doh!
            puts a GO's switch back itself (namespace draft §27, PS). */
        const auto wanted = word == "file" || (word == "on") == cue::enabledInFile (cue)
                              ? juce::String() : juce::String (std::string (word));

        if (cue[cue::overrideProperty].toString() == wanted)
            return EditResult::succeeded (cueId);

        if (wanted.isEmpty())
            cue.removeProperty (cue::overrideProperty, nullptr);
        else
            cue.setProperty (cue::overrideProperty, wanted, nullptr);

        return EditResult::succeeded (cueId);
    }

    bool ShowDocument::closesALoop (const std::string& cueId, const std::string& busId) const
    {
        return sendClosesLoop (findById (cueId), busId);
    }

    bool ShowDocument::raisesALoop (const juce::ValueTree& node, std::string_view row, const std::string& canonical) const
    {
        if (node.hasType ("Send"))
        {
            const auto owner = node.getParent();

            //  Sent somewhere else: whether that place is a loop is the question.
            if (row == "bus")
                return canonical != node["bus"].toString().toStdString() && sendClosesLoop (owner, canonical);

            if (! sendClosesLoop (owner, node["bus"].toString().toStdString()))
                return false;

            if (row == "level")
                return osc::parseDouble (canonical).value_or (0.0) > levelOf (node) + 1.0e-9;

            if (row == "on")
                return canonical == "true" && ! static_cast<bool> (node.getProperty ("on", true));

            return false;
        }

        /*  A FADE ON AN AUX (namespace draft §93, AVU) moves its sends for the
            night: none that closes a loop above where the show has it. One the
            aux has not got moves nothing and is let be. */
        if (node.hasType ("Fade") && row == "sends")
        {
            const auto aux = findById (node["aux"].toString().toStdString());

            if (! isAuxChannel (aux))
                return false;

            for (const auto& [busId, decibels] : cue::parseMoveList (canonical))
            {
                if (! sendClosesLoop (aux, busId))
                    continue;

                for (const auto& send : aux)
                    if (send.hasType ("Send") && send["bus"].toString().toStdString() == busId
                          && decibels > levelOf (send) + 1.0e-9)
                        return true;
            }
        }

        return false;
    }

    EditResult ShowDocument::setAttribute (const std::string& address, std::string_view text)
    {
        auto target = resolve (address);

        if (! target.isValid())
            return EditResult::failed (reason::badAddress);

        /*  A derived value is read-only by construction, whatever its row
            says: it is computed from the structure, so there is nowhere to put
            a written one and the structure is what would have to change. */
        if (target.isDerived || target.attribute->access() == Access::read)
            return EditResult::failed (reason::readOnly);

        /*  THE EDIT LOCK, for the show half and only the show half.

            `persist == show` AND NOTHING ELSE - not `!= state`. A value that
            reaches this line is `show` or `state` (a `none` row is derived and
            was refused above), so today the two spellings agree; they stop
            agreeing the day a writable `none` row is resolved here, and the
            question this line asks is "would show.xml record it?", which is
            the one that stays right. The state half is where the operator is
            standing: the standby GO moves, the focus, and the lock itself,
            whose release has to get through or the lock could never be lifted.
            It is also what EphemeralState restores a bundle through, so a lock
            that refused it would make a locked bundle refuse its own lock.

            HERE, BESIDE THE READ-ONLY CHECK AND BEFORE THE PARSE, and the
            position is the point. Asked after the parse, a locked show would
            answer `type-mismatch` for a badly typed value and `locked` only
            for a well-typed one, sending an operator to look at their encoder
            when the answer was that the show is fixed. The address has to be
            resolved first, because which half a value lives in is a property
            of its row; everything after that is a question a locked show
            would refuse anyway. */
        if (target.attribute->persist() == Persist::show)
        {
            if (auto refusal = refuseIfLocked())
                return *refusal;
        }

        /*  A SOUND LOCKED TO ITS MOVIE takes what it shares from the movie
            (namespace draft 37.5, WL). */
        if (refusedOnAFollower (target.node, target.attribute->name()))
            return EditResult::failed (reason::lockedToMovie);

        /*  A START OFFSET BESIDE RANGES (namespace draft §81, ATZ): the ranges
            are what plays, and the reader refuses a show with both - refused
            here too, so no edit can make one. Nought is the resting value and
            always taken. */
        if ((target.node.hasType ("Media") || target.node.hasType ("Video"))
              && target.attribute->name() == "startOffset"
              && target.node.getChildWithName ("Range").isValid()
              && osc::parseDouble (std::string (text)).value_or (0.0) > 0.0)
            return EditResult::failed (reason::badValue);

        /*  A LIST, which this door could not take until PR 5.16a (§14.6):
            `parseValue` read "0 -60 1 0" as one number and refused it, so the
            two `gains` rows had never been written by a client. Parsed element
            by element through the reader's own function and stored as its
            canonical text, which is exactly how the reader stores one - so a
            list written here and a list loaded from a file are the same value.
            A bad element is the wrong kind of thing and answers `type-mismatch`,
            as a bad scalar does.

            AND THE LIST MUST BE WHAT ITS ROW SAYS IT IS, or it answers
            `bad-value`: every element was a number, and together they are not
            a curve or not a matrix. A fade's points must pair up, climb from 0
            to 1 and stay in a fade's range; a destination's gains must be whole
            rows as wide as its bus or slot. Asked here as well as in
            validate(), by the same functions, because this is the one door a
            client writes through - and validate() REFUSES THE FILE. A write
            applied here that the next load refused would have turned one
            datagram into a show that does not open, which is a great deal
            worse than a refusal the client can read. */
        if (target.attribute->isList())
        {
            std::string canonical;

            if (! Schema::parseList (*target.attribute, text, canonical).ok)
                return EditResult::failed (reason::typeMismatch);

            const auto name = target.attribute->name();

            if (target.attribute->element == "Fade" && name == "points"
                && ! readFadePoints (canonical).problem.empty())
                return EditResult::failed (reason::badValue);

            //  A custom shape as a shape (namespace draft §158): pairs within 0..1, times not going back.
            if (target.attribute->element == "Fade" && (name == "curveShape" || name == "fallShape")
                && ! cue::readShapePoints (canonical).has_value())
                return EditResult::failed (reason::badValue);

            /*  And a media cue's level lane as a lane (namespace §20.3): pairs,
                seconds climbing from the file's start, levels a cue may take. */
            if (target.attribute->element == "Media" && name == "levelLane"
                && ! readLevelLane (canonical).problem.empty())
                return EditResult::failed (reason::badValue);

            /*  And an EQ's or dynamics' lane by its parameter's own range
                (namespace draft 153): the value itself, `eqB1Freq` in hertz. */
            if (target.attribute->element == "Media" && name.size() > 4 && name.compare (name.size() - 4, 4, "Lane") == 0
                && cue::isParamLane (std::string_view (name).substr (0, name.size() - 4))
                && ! readParamLane (std::string_view (name).substr (0, name.size() - 4), canonical).problem.empty())
                return EditResult::failed (reason::badValue);

            /*  And a send's, by the same judge (namespace §28, PX) - on a media
                cue's send only: a mic cue has no file for a lane to follow (QA),
                so an empty list, which is no lane, is the only one it takes. */
            if (target.attribute->element == "Send" && (name == "levelLane" || name == "panLane"))
            {
                /*  A pan lane by its own judge (namespace draft 152, BKW): offsets
                    on the send's lean, within the pan's own range. */
                if (! (name == "panLane" ? readPanLane (canonical) : readLevelLane (canonical)).problem.empty())
                    return EditResult::failed (reason::badValue);

                if (! canonical.empty() && ! target.node.getParent().hasType ("Media"))
                    return EditResult::failed (reason::badValue);
            }

            /*  And an OSC cue's curve as a curve (namespace draft 45): pairs,
                seconds climbing from nought, values inside the curve's range
                when it has one - and a range that is two numbers, lowest first,
                which the points already drawn still fit. */
            if (target.attribute->element == "Curve" && name == "points")
            {
                std::string problem;
                const auto range = readLaneRange (target.node[juce::Identifier ("range")].toString().toStdString(), problem);

                if (! readLane (canonical, range).problem.empty())
                    return EditResult::failed (reason::badValue);
            }

            if (target.attribute->element == "Curve" && name == "range")
            {
                std::string problem;
                const auto range = readLaneRange (canonical, problem);

                if (! problem.empty()
                      || ! readLane (target.node[juce::Identifier ("points")].toString().toStdString(), range).problem.empty())
                    return EditResult::failed (reason::badValue);
            }

            if (name == "gains"
                && ! coefficientsFit (countTokens (canonical), destinationWidth (*this, target.node)))
                return EditResult::failed (reason::badValue);

            /*  A MIXDOWN IS WHOLE ROWS (namespace draft 156): a level for
                each side, for as many channels of the file as it has rows. */
            if (target.attribute->element == "Media" && name == "mixdown")
            {
                const auto width = juce::String (getAttribute ("/godot/cue/" + target.node[idProperty].toString().toStdString()
                                                                 + "/mixdownWidth").value_or ("2")).getIntValue();

                if (! coefficientsFit (countTokens (canonical), width))
                    return EditResult::failed (reason::badValue);
            }

            /*  A TRIM PER OUTPUT OF THE MATRIX (namespace draft 156, BMH), and
                of nothing else: a direct out and a mix have one trim, their
                own row. No more of them than the matrix has outputs; fewer
                leaves the rest at nought. */
            if (target.attribute->element == "Bus" && name == "trims" && ! canonical.empty())
            {
                const auto width = juce::String (getAttribute ("/godot/bus/" + target.node[idProperty].toString().toStdString()
                                                                 + "/width").value_or ("1")).getIntValue();

                if (target.node[juce::Identifier ("kind")].toString() != "matrix"
                      || countTokens (canonical) > static_cast<std::size_t> (std::max (0, width)))
                    return EditResult::failed (reason::badValue);
            }

            const juce::Identifier property { juce::String (std::string (name)) };
            auto* const onto = historyFor (*target.attribute);

            keepBefore (target.node, property, onto);
            target.node.setProperty (property, juce::var (juce::String (canonical)), onto);

            return EditResult::succeeded (target.node[idProperty].toString().toStdString());
        }

        /*  A SECTION'S ROWS (namespace draft §55, ADO): an in or an out point
            written here is an edge moved, which shifts everything after it on
            the edited timeline, so it is the trim method's - one implementation
            for a client's `node.set` and for `section.trim`, and the carry with
            it, and so is the silence before it (55.9). A fade is held to the
            material once written; a trim and a curve are plain writes. All refused on a frozen edit and on a sound locked to
            a movie, as every section edit is. `carryingSections` is the method
            writing through this door itself. */
        if (target.attribute->element == "Section" && ! carryingSections)
        {
            const auto name = target.attribute->name();
            const auto sectionId = target.node[idProperty].toString().toStdString();

            if (auto refusal = refuseSectionEdit (target.node.getParent()))
                return *refusal;

            const auto number = osc::parseDouble (text);

            if (! number.has_value() || ! std::isfinite (*number))
                return EditResult::failed (reason::typeMismatch);

            if (name == "in" || name == "out")
            {
                const auto in = name == "in" ? *number : static_cast<double> (target.node.getProperty ("in", 0.0));
                const auto out = name == "out" ? *number : static_cast<double> (target.node.getProperty ("out", 0.0));

                return trimSection (sectionId, in, out);
            }

            /*  A FADE'S LENGTH, alone - `section.fade` is the verb that moves its
                partner (55.9, AED) - held to the material once written. */
            if (name == "fadeIn" || name == "fadeOut")
            {
                if (*number < 0.0)
                    return EditResult::failed (reason::badValue);

                const juce::ScopedValueSetter<bool> plain (carryingSections, true);
                const auto written = setAttribute (address, text);

                if (! written.ok)
                    return written;

                if (const auto held = holdFades (target.node.getParent()); ! held.ok)
                    return held;

                return written;
            }

            //  THE SILENCE BEFORE IT moves everything after, carried (55.9).
            if (name == "gap")
                return setSectionGap (sectionId, *number);
        }

        Value value;
        const auto parsed = Schema::parseValue (*target.attribute, text, value);

        if (! parsed.ok)
            return EditResult::failed (reason::typeMismatch);

        /*  NO WRITE THAT MAKES OR RAISES A FEEDBACK LOOP (namespace draft §176,
            BUE, BUF): a send between auxes that closes one may come down, go
            off or go away, and nothing else - nor may a fade on an aux take one
            above where it stands. */
        if (raisesALoop (target.node, target.attribute->name(), Schema::formatValue (*target.attribute, value)))
            return EditResult::failed (reason::feedbackLoop);

        /*  A TIMECODE CUE'S START IS A LABEL (namespace draft §59, AHF): a
            string as far as the table can say, so a word got past the parse,
            and the judge `validate()` asks says whether it is one. Stored as
            the judge writes it - with colons - so `01;00;00;00` typed from a
            drop-frame display is the same start as `01:00:00:00`. */
        if (target.attribute->element == "Timecode" && target.attribute->name() == "from")
        {
            const auto label = readTimecodeLabel (text);

            if (! label.has_value())
                return EditResult::failed (reason::badValue);

            value = Value::string (*label);
        }

        /*  A TIME GROUP MEMBER'S START (namespace draft §60, AIL), judged
            against the source its group reads: a timecode label stored with
            colons, or a time of day - and empty, a member that never fires,
            kept and warned. A cue in no time group is held to either grammar,
            so a time written before the cue is moved in is still a time. */
        if (target.attribute->row->owner == "timed" && target.attribute->name() == "at")
        {
            const auto time = readMemberTime (text, timeSourceOf (target.node.getParent()));

            if (! time.has_value())
                return EditResult::failed (reason::badValue);

            value = Value::string (*time);
        }

        /*  WHAT A TIME GROUP HOLDS, KEPT FROM BOTH SIDES (AIK). A member group
            of one stays a scene the machine paces - a timeline or an automatic
            sequence - so neither its `mode` nor its `advance` may make it a
            manual sequence, a sampler or another time group under the group.
            And a group made a time group must hold only what one may: a group
            of fades and memos made `time` would be a time group with members
            no code can start. `bad-value`, the value being what is wrong. */
        if (target.node.hasType ("Group")
              && (target.attribute->name() == "mode" || target.attribute->name() == "advance"))
        {
            auto after = groupModeOf (target.node);
            (target.attribute->name() == "mode" ? after.mode : after.advance) = value.getString();

            if (timeGroupRefuses (target.node.getParent(), "Group", after))
                return EditResult::failed (reason::badValue);

            if (cue::isTimeGroup (after))
                for (const auto& member : target.node)
                    if (! timeGroupTakes (member.getType().toString().toStdString(), groupModeOf (member)))
                        return EditResult::failed (reason::badValue);

            /*  AND WHAT A POOL IS, FROM BOTH SIDES (namespace draft §168, BQS).
                A group made a pool must stand directly in a sampler group and
                hold only what a pool may; a pool made anything else in a list's
                sampler would be a group that sampler refuses; and a sampler
                made anything else while it holds a pool would leave the pool
                outside a bank. */
            if (samplerRefuses (target.node.getParent(), "Group", after, {}, false))
                return EditResult::failed (reason::badValue);

            if (cue::isPool (after))
                for (const auto& member : target.node)
                    if (! poolTakes (member.getType().toString().toStdString(), member["lockedTo"].toString(),
                                     carriesLockedSounds (member)))
                        return EditResult::failed (reason::badValue);

            if (! cue::isSampler (after))
                for (const auto& member : target.node)
                    if (isPool (member))
                        return EditResult::failed (reason::badValue);
        }

        if (target.attribute->element == "Trigger" && target.attribute->name() == "key" && ! isLegalKey (text))
            return EditResult::failed (reason::badValue);

        if (target.attribute->element == "Binding" && target.attribute->name() == "address"
              && ! isLegalBindingAddress (text))
            return EditResult::failed (reason::badValue);

        /*  A CARD'S FORMAT IS A WORD MADE FROM IT (namespace draft §71.3): a
            string as far as the table can say, so the word is judged here - a
            format's own word, or `auto` on an input, the card finding it. */
        if ((target.attribute->element == "VideoOutput" || target.attribute->element == "VideoInput")
            && target.attribute->name() == "videoMode")
        {
            const bool automatic = target.attribute->element == "VideoInput" && text == video::modes::automatic;

            if (! automatic && ! video::modes::parse (std::string (text)).has_value())
                return EditResult::failed (reason::badValue);
        }

        if (target.attribute->element == "Audio"
            && (target.attribute->name() == "inputPatch" || target.attribute->name() == "outputPatch"))
        {
            std::vector<int> patch;
            if (! audio::readPatch (std::string (text), patch)) return EditResult::failed (reason::badValue);
        }

        /*  AND ITS WIDTH IS NOT CHANGED UNDER A GRID IT NO LONGER DIVIDES
            (namespace draft 156): `media.mixdown` changes the two together. */
        if (target.attribute->element == "Media" && target.attribute->name() == "mixdownWidth")
        {
            const auto rows = countTokens (target.node[juce::Identifier ("mixdown")].toString().toStdString());

            if (! coefficientsFit (rows, juce::String (std::string (text)).getIntValue()))
                return EditResult::failed (reason::badValue);
        }

        /*  THE MATRIX IS MADE AND NEVER BECOME (namespace draft 156, BMJ): a
            show has one, after every other output, and `bus.create` is where
            both are kept - so an output's word is not written to `matrix`
            here, nor the matrix's to anything else. And it takes no DCA
            (BMH): it is a patch and not a mix. */
        if (target.attribute->element == "Bus")
        {
            const auto isMatrix = target.node[juce::Identifier ("kind")].toString() == "matrix";

            if (target.attribute->name() == "kind" && (text == "matrix") != isMatrix)
                return EditResult::failed (reason::badValue);

            if (isMatrix && target.attribute->name() == "dca" && ! text.empty())
                return EditResult::failed (reason::badValue);
        }

        /*  ONE REFERENTIAL INVARIANT, and it is named rather than generalised.

            A list's standby must name a cue that list may be parked on - one of
            its stops, in `cue/CueList.h`'s word - or be empty. (It read "one of
            that list's own top-level children" until PR 3.4 and was true when it
            was written; the pointer has descended into groups since.) The schema
            can say a value is a string in range; it has no way to say a value
            must be the identifier of a child of the element carrying it, and
            adding a referential column to the parameter table for a single
            attribute would be building the generalisation before there are two
            cases to generalise. Phase 3's run pointer is the second case; that
            is when the column earns itself.

            IT LIVES HERE because here is the only door. The standby commands,
            a client's node.set and EphemeralState restoring a saved show all
            arrive through setAttribute, and a check anywhere else would guard
            one of those three and miss the other two - the load path in
            particular, which is where a state file written against a different
            show shows up. */
        if (target.attribute->name() == "standby"
            && target.node.getType().toString() == "List"
            && ! isLegalStandbyFor (target.node, value.getString()))
        {
            /*  TWO REFUSALS, because they send somebody somewhere different -
                and this door has to give the same answer `standby.set` gives,
                or a client would learn one thing from the command and another
                from the node.

                `not-in-list`: that cue belongs somewhere else, or is not a cue.
                `not-a-stop`: it is in THIS list and is not one of the places the
                pointer may stand - a cue in a group's header, in its footer, or
                in a persistent section - and the remedy is to park on the group
                that owns it. */
            const auto elsewhere = ! cue::isInList (target.node, value.getString());

            return EditResult::failed (elsewhere ? reason::notInList
                                                 : reason::notAStop);
        }

        /*  AND A SECOND ONE, for the same reason and in the same place: a DCA
            may sit inside a DCA (PRD §3.28), and one that ended up inside
            itself would make its members' level a sum with no end. The walk
            starts at the DCA being named and climbs; reaching the one being
            written is the refusal. Bounded by the number of DCAs, so a file
            that already carries a cycle - which `validate()` refuses to open,
            but a reader should not have to trust that - cannot hang the door. */
        if (target.attribute->name() == "dca"
            && target.node.getType().toString() == "Dca"
            && dcaChainReaches (value.getString(),
                                target.node[idProperty].toString().toStdString()))
            return EditResult::failed (reason::badValue);

        /*  AND WHAT A REOPEN WOULD REFUSE ABOUT TWO OBJECTS AT ONCE (audit
            2026-12-24, A9; namespace draft §183): an OSC trigger given an
            address the engine or a device answers at, a device given a prefix
            an OSC trigger already listens under, a cue told to wait for
            verification from a device nobody can ask. Each was applied, saved,
            and was a show that did not open. Asked of the object as the write
            would leave it - its own words and no child, so a cue of five
            thousand messages costs what a memo does. */
        {
            const auto& element = target.attribute->element;
            const auto name = target.attribute->name();

            if ((element == "Trigger" && (name == "address" || name == "kind"))
                  || (element == "Osc" && (name == "address" || name == "wait"))
                  || (element == "Mount" && name == "prefix"))
            {
                juce::ValueTree after { target.node.getType() };
                after.copyPropertiesFrom (target.node, nullptr);
                after.setProperty (juce::Identifier (juce::String (std::string (name))),
                                   juce::String (std::string (text)), nullptr);

                if (reopenRefuses (showNode, after))
                    return EditResult::failed (reason::badValue);
            }

            /*  A PROCESSOR'S INPUT MOVED OUT FROM UNDER ITS DEVICE, or past its bus (B104). */
            if (element == "Slot" && (name == "address" || name == "bus" || name == "width" || name == "firstChannel"))
            {
                juce::ValueTree after { target.node.getType() };
                after.copyPropertiesFrom (target.node, nullptr);
                after.setProperty (juce::Identifier (juce::String (std::string (name))),
                                   juce::String (std::string (text)), nullptr);

                if (slotRefused (showNode, target.node.getParent(), after))
                    return EditResult::failed (reason::badValue);

                //  Nor wider than any input is: the gains that feed it are written out again as wide (`reshapeGains`).
                if (name == "width" && value.getInteger() > widestSlot)
                    return EditResult::failed (reason::badValue);
            }

            /*  A ROUTE OR A FEED POINTED AT A DESTINATION OF ANOTHER WIDTH with
                gains that no longer divide into it: the hazard §14.6 left for
                the author, by the remedy it names. */
            if ((element == "Route" && name == "bus") || (element == "Feed" && name == "slot"))
            {
                juce::ValueTree after { target.node.getType() };
                after.copyPropertiesFrom (target.node, nullptr);
                after.setProperty (juce::Identifier (juce::String (std::string (name))),
                                   juce::String (std::string (text)), nullptr);

                if (! coefficientsFit (countTokens (after[juce::Identifier ("gains")].toString().toStdString()),
                                       destinationWidth (*this, after)))
                    return EditResult::failed (reason::badValue);
            }
        }

        /*  THE HISTORY THE ROW BELONGS ON, which is the document's for a
            `persist == show` value and nothing at all for a state one: undo
            restores what someone decided, and where the operator is standing is
            not among those things (PRD §4.10). The manager is the THIRD
            argument here and the SECOND to the `removeChild` overload `remove`
            and `move` use, which is the detail a reader who learns "third" gets
            wrong in exactly one place. */
        /*  AND KEPT AS IT WAS FIRST, when a `node.setMany` may have to put it
            back (`ScopedKeep`). */
        const juce::Identifier property { juce::String (std::string (target.attribute->name())) };
        auto* const onto = historyFor (*target.attribute);

        const auto defaultName = defaultNameBefore (target.node, target.attribute->name());

        /*  A DEVICE'S ROOT RETYPED TAKES ITS INPUTS WITH IT (audit 2026-12-26,
            B104), in the same step: left at the old one they were nobody's,
            and the show did not open again. */
        if (target.node.hasType ("Mount") && target.attribute->name() == "prefix")
        {
            const auto was = target.node[property].toString().toStdString();
            const auto roots = tree::prefixesOf (std::string (text));

            if (! roots.empty())
                for (auto slot : target.node)
                {
                    const juce::Identifier addressRow { "address" };
                    const auto at = slot[addressRow].toString().toStdString();
                    const auto under = tree::prefixMatchLength (at, was);

                    if (slot.hasType ("Slot") && under > 0 && tree::prefixMatchLength (at, std::string (text)) == 0)
                    {
                        keepBefore (slot, addressRow, onto);
                        slot.setProperty (addressRow, juce::String (roots.front() + at.substr (under)), onto);
                    }
                }
        }

        /*  AND AN INPUT MADE WIDER OR NARROWER, THE GAINS THAT FEED IT (proofread
            2026-12-28, 07-document 9), in the same step, as an output's routes
            go with it (BVD): one gain into an input two wide was saved, and did
            not open again. */
        if (target.node.hasType ("Slot") && target.attribute->name() == "width")
            reshapeGains ("Feed", "slot", target.node[idProperty].toString().toStdString(),
                          static_cast<int> (target.node.getProperty (property, 1)), static_cast<int> (toVar (value)));

        keepBefore (target.node, property, onto);

        if (! standsAbsent (target.node, property, *target.attribute, toVar (value)))
            target.node.setProperty (property, toVar (value), onto);

        /*  A NUMBER WRITTEN FOR A RANGE'S END IS THAT NUMBER (namespace draft
            §99, AXR): the range no longer runs to the end of whatever the cue
            plays. In the same step and on the same history, so an Undo puts
            both back; and before the movie's sounds follow, so they follow
            both. A writer that carries an end on - an edit's time map, a
            conversion's cut - says `toEnd` again after. */
        if (target.attribute->name() == "out" && target.node.hasType ("Range")
              && static_cast<bool> (target.node.getProperty (rangeToEnd, false)))
        {
            keepBefore (target.node, rangeToEnd, onto);
            target.node.removeProperty (rangeToEnd, onto);
        }

        keepSoundsAfter (target.node, target.attribute->name());
        letNameFollow (target.node, defaultName);

        /*  A LIST MADE A CART GIVES UP ITS POINTER (namespace draft §74, AQR),
            and the GO focus with it, which goes to the first show list. Both
            are state rows, kept off the history: an Undo of the kind puts the
            list back and leaves its pointer at rest, which is always legal. */
        if (target.attribute->name() == "kind" && target.node.getType().toString() == "List"
              && cue::isCart (target.node))
        {
            const auto listId = target.node[idProperty].toString().toStdString();

            setAttribute (cue::standbyAddressOf (listId), "");
            setAttribute (cue::finishedAddressOf (listId), "false");

            const auto focused = getAttribute (cue::focusAddress()).value_or (std::string {});

            if (focused.empty() || focused == listId)
            {
                std::string firstShowList;

                for (const auto& list : showNode.getChildWithName ("Lists"))
                    if (list.getType().toString() == "List" && ! cue::isCart (list))
                    {
                        firstShowList = list[idProperty].toString().toStdString();
                        break;
                    }

                setAttribute (cue::focusAddress(), firstShowList);
            }
        }

        return EditResult::succeeded (target.node[idProperty].toString().toStdString());
    }

    //==============================================================================
    namespace
    {
        /*  THE ROWS A CUE'S AUTOMATIC NAME IS READ FROM, by element - what
            `cue::AutoNames` reads, and nothing else, so a fader riding a
            sound's level never costs a walk of the show. */
        bool feedsTheName (std::string_view element, std::string_view row)
        {
            const auto any = [row] (std::initializer_list<std::string_view> rows)
            {
                return std::find (rows.begin(), rows.end(), row) != rows.end();
            };

            if (element == "Media") return row == "file";
            if (element == "Mic")   return row == "input";
            if (element == "Video") return any ({ "file", "source", "videoInput", "words" });
            if (element == "Start") return row == "target";
            if (element == "Osc")   return any ({ "address", "value" });
            if (element == "Midi")  return any ({ "port", "type", "channel", "data1", "data2", "sysex" });

            if (element == "Transport")
                return any ({ "target", "verb", "andGo", "range" });

            if (element == "Fade")
                return any ({ "target", "dca", "level", "levelOn", "rateOn", "sends", "places", "eq", "dyn", "fx", "video",
                              "stopWhenDone" });     // `places` since the name reads it (audit 2026-12-02; proofread)

            //  MTC or LTC, from where, for how long (namespace draft §59).
            if (element == "Timecode")
                return any ({ "format", "from", "length" });

            //  A time group and what starts it (namespace draft §60).
            if (element == "Group")
                return any ({ "mode", "timeSource" });

            return false;
        }
    }

    std::optional<std::string> ShowDocument::defaultNameBefore (const juce::ValueTree& node, std::string_view row) const
    {
        if (! feedsTheName (node.getType().toString().toStdString(), row)
              || node["name"].toString().isEmpty())
            return std::nullopt;

        return cue::AutoNames { showNode }.of (node);
    }

    void ShowDocument::letNameFollow (const juce::ValueTree& node, const std::optional<std::string>& before)
    {
        if (! before.has_value())
            return;

        const auto name = node["name"].toString().toStdString();

        if (name != *before && name != cue::AutoNames { showNode }.of (node))
            return;

        /*  Through the door, so the lock, the history and a `node.setMany`'s
            keeping see it as they see every write; `name` feeds no name, so
            this goes no further. */
        setAttribute ("/godot/cue/" + node[idProperty].toString().toStdString() + "/name", "");
    }

    //==============================================================================
    bool ShowDocument::followsAMovie (const juce::ValueTree& node) const
    {
        if (! node.hasType ("Media"))
            return false;

        const auto movie = node["lockedTo"].toString().toStdString();
        return ! movie.empty() && findById (movie).hasType ("Video");
    }

    bool ShowDocument::refusedOnAFollower (const juce::ValueTree& node, std::string_view row) const
    {
        if (keepingSounds)
            return false;

        /*  A locked sound's delay is its movie's too (namespace draft 70, AOR):
            the movie says which stream is held back, so the sound has no say. */
        if (node.hasType ("Media"))
            return (row == "startOffset" || row == "rate" || row == "delay" || row == "delayBy")
                     && followsAMovie (node);

        if (node.hasType ("Range"))
            return followsAMovie (node.getParent());

        return false;
    }

    void ShowDocument::keepSoundsAfter (const juce::ValueTree& node, std::string_view row)
    {
        if (keepingSounds || ! node.isValid())
            return;

        if (node.hasType ("Video") && (row == "startOffset" || row == "rate"))
            keepSoundsWith (node);
        else if ((node.hasType ("Range") || node.hasType ("Section")) && node.getParent().hasType ("Video"))
            keepSoundsWith (node.getParent());
        else if (node.hasType ("Media") && row == "lockedTo" && followsAMovie (node))
            keepSoundsWith (findById (node["lockedTo"].toString().toStdString()));
    }

    std::vector<juce::ValueTree> ShowDocument::soundsLockedTo (const juce::ValueTree& movie) const
    {
        std::vector<juce::ValueTree> sounds;

        if (! movie.isValid())
            return sounds;

        const auto movieId = movie[idProperty].toString();

        std::function<void (const juce::ValueTree&)> visit = [&] (const juce::ValueTree& node)
        {
            if (node.hasType ("Media") && node["lockedTo"].toString() == movieId)
                sounds.push_back (node);

            for (const auto& child : node)
                visit (child);
        };

        visit (showNode);
        return sounds;
    }

    void ShowDocument::keepSoundsWith (const juce::ValueTree& movie)
    {
        if (! movie.hasType ("Video"))
            return;

        const juce::ScopedValueSetter<bool> copyingNow (keepingSounds, true);
        auto* const onto = structuralHistory();

        const auto childrenOf = [] (const juce::ValueTree& cue, const char* type)
        {
            std::vector<juce::ValueTree> out;

            for (const auto& child : cue)
                if (child.hasType (juce::Identifier (type)))
                    out.push_back (child);

            return out;
        };

        /*  KEPT AS IT WAS FIRST too, as every write through the door is, so a
            `node.setMany` that has to put the movie back puts its sound back. */
        const auto copy = [this, onto] (const juce::ValueTree& from, juce::ValueTree to, const juce::Identifier& property)
        {
            if (from.hasProperty (property))
            {
                if (to[property] != from[property])
                {
                    keepBefore (to, property, onto);
                    to.setProperty (property, from[property], onto);
                }
            }
            else if (to.hasProperty (property))
            {
                keepBefore (to, property, onto);
                to.removeProperty (property, onto);
            }
        };

        /*  THE MOVIE'S CHILDREN OF ONE KIND, FOLLOWED onto the sound - its Ranges
            (37.5, WL) and, since 55.5, its Sections: matched by position; one the
            sound has not got made after its last, under an identifier drawn from
            the sound's and the movie child's - FNV-1a, the same on every machine -
            and salted until free; one the movie has not got taken away. The rows
            copied are the movie's values, bit for bit. */
        const auto follow = [&] (juce::ValueTree sound, const char* type, std::initializer_list<const char*> rows)
        {
            const auto theirs = childrenOf (movie, type);
            auto mine = childrenOf (sound, type);

            for (std::size_t n = 0; n < theirs.size(); ++n)
            {
                if (n < mine.size())
                {
                    for (const auto* row : rows)
                        copy (theirs[n], mine[n], juce::Identifier (row));

                    continue;
                }

                const auto objectId = derivedIdFor (sound[idProperty].toString().toStdString() + "/"
                                                      + theirs[n][idProperty].toString().toStdString());

                if (objectId.empty() || ! registry.reserve (objectId))
                    continue;

                juce::ValueTree made { juce::Identifier (type) };
                made.setProperty (idProperty, juce::String (objectId), nullptr);

                for (const auto* row : rows)
                    if (theirs[n].hasProperty (row))
                        made.setProperty (row, theirs[n][row], nullptr);

                const auto after = mine.empty() ? sound.getNumChildren()
                                                : sound.indexOf (mine.back()) + 1;
                undoable::addChild (sound, made, after, onto);
                mine.push_back (made);
            }

            for (auto n = mine.size(); n > theirs.size(); --n)
            {
                const auto gone = mine[n - 1];
                const auto goneId = gone[idProperty].toString().toStdString();
                undoable::removeChild (sound, gone, onto);
                registry.release (goneId);
            }
        };

        for (auto sound : soundsLockedTo (movie))
        {
            for (const auto* row : { "startOffset", "rate" })
                copy (movie, sound, juce::Identifier (row));

            /*  `toEnd` after `out`, as it is written (§99, AXS): a movie's range
                to its end is its sound's to the sound's own, which is often a
                few frames shorter - the author's Limp Bizkit cue, 0.42 s. */
            follow (sound, "Range", { "in", "out", "loops", "name", "toEnd" });
            follow (sound, "Section", { "in", "out", "trim", "fadeIn", "fadeOut", "fadeInCurve", "fadeOutCurve", "gap" });
        }
    }

    std::optional<std::string> ShowDocument::getAttribute (const std::string& address) const
    {
        const auto target = resolve (address);

        if (! target.isValid())
            return std::nullopt;

        /*  The document does not hold a derived value - that is what derived
            means - so it says so rather than handing back a default that would
            look like an answer. The parameter tree computes these. */
        if (target.isDerived)
            return std::nullopt;

        const juce::Identifier property { juce::String (std::string (target.attribute->name())) };

        /*  An absent attribute IS its default. That equivalence is what lets the
            writer omit defaults and still round-trip, so it has to hold here
            too, not only in the writer. */
        if (! target.node.hasProperty (property))
            return std::string (target.attribute->defaultText());

        return toText (*target.attribute, target.node[property]);
    }

    //==============================================================================
    EditResult ShowDocument::insertObject (juce::ValueTree parent, int index,
                                           std::string_view elementName,
                                           const std::string& id,
                                           const std::vector<std::pair<std::string_view, std::string>>& attributes)
    {
        /*  THE DOOR EVERY CREATE COMES THROUGH - the ten creates, and the
            header, footer and persistent section that are made on first ask.
            Asked before an identifier is drawn or reserved, so a refused
            create leaves the registry exactly as it found it.

            Two things follow from its being here and not in each create. The
            creates that answer with an existing child (`createRole`,
            `createPersistent`) return before they reach this line and are
            applied under the lock, which is right: they change nothing. And
            one create that changes the document on its way here has to ask
            for itself - see `createRackChannel`. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto* element = Schema::instance().element (elementName);

        if (element == nullptr || ! parent.isValid())
            return EditResult::failed (reason::badAddress);

        const auto* parentElement = Schema::instance().element (parent.getType().toString().toStdString());

        if (parentElement == nullptr || ! parentElement->mayContain (elementName))
            return EditResult::failed (reason::badAddress);

        {
            juce::String lockedTo;

            /*  AND A GROUP BORN INTO A TIME GROUP is judged by the words it is
                born with (namespace draft §60, AIK): one with none is a manual
                sequence, which a time group refuses. */
            cue::GroupMode born;

            for (const auto& [name, value] : attributes)
            {
                if (name == "lockedTo")
                    lockedTo = juce::String (value);
                else if (name == "mode")
                    born.mode = value;
                else if (name == "advance")
                    born.advance = value;
            }

            if (samplerRefuses (parent, elementName, born, lockedTo, false) || timeGroupRefuses (parent, elementName, born))
                return EditResult::failed (reason::badAddress);
        }

        if (index < 0)
            return EditResult::failed (reason::badAddress);

        std::string objectId = id;

        if (objectId.empty())
        {
            objectId = registry.generate();

            if (objectId.empty())
                return EditResult::failed (reason::unknownId);
        }
        else if (! Id::isValid (objectId) || ! registry.reserve (objectId))
        {
            /*  A supplied identifier that is malformed or already taken. Both
                happen during replay if a log has been edited, and both must be
                refusals rather than a second object wearing the same name. */
            return EditResult::failed (reason::unknownId);
        }

        /*  Built complete, THEN added. A listener that saw the child appear and
            the identifier arrive afterwards would publish an object with no
            address — which is exactly what the parameter tree does on
            valueTreeChildAdded in Phase 1.5.

            AND THAT IS WHY THE WRITES BELOW STAY ON nullptr while the add
            further down takes the history. The node is not in the tree when they
            run, so an action recording them would hold a handle on an object
            nobody could reach; the one action at the add carries the whole
            finished object, identifier and all, and undoing it takes the object
            away entire. */
        juce::ValueTree node { juce::Identifier (juce::String (std::string (elementName))) };
        node.setProperty (idProperty, juce::String (objectId), nullptr);

        for (const auto& [name, text] : attributes)
        {
            const auto* attribute = element->attribute (name);

            if (attribute == nullptr)
            {
                registry.release (objectId);
                return EditResult::failed (reason::badAddress);
            }

            if (attribute->isList())
            {
                std::string canonical;
                if (! Schema::parseList (*attribute, text, canonical).ok)
                {
                    registry.release (objectId);
                    return EditResult::failed (reason::typeMismatch);
                }
                node.setProperty (juce::Identifier (juce::String (std::string (name))), juce::String (canonical), nullptr);
                continue;
            }

            Value value;

            if (! Schema::parseValue (*attribute, text, value).ok)
            {
                registry.release (objectId);
                return EditResult::failed (reason::typeMismatch);
            }

            /*  A TIMECODE CUE BORN WITH ITS START judged as `setAttribute`
                judges one written after (namespace draft §59, AHF): the same
                refusal, the same stored text. */
            if (elementName == "Timecode" && name == "from")
            {
                const auto label = readTimecodeLabel (text);

                if (! label.has_value())
                {
                    registry.release (objectId);
                    return EditResult::failed (reason::badValue);
                }

                value = Value::string (*label);
            }

            /*  AND A TIME GROUP MEMBER BORN WITH ITS START, judged against the
                group it is born into as `setAttribute` judges one written
                after (namespace draft §60, AIL). */
            if (attribute->row->owner == "timed" && name == "at")
            {
                const auto time = readMemberTime (text, timeSourceOf (parent));

                if (! time.has_value())
                {
                    registry.release (objectId);
                    return EditResult::failed (reason::badValue);
                }

                value = Value::string (*time);
            }

            node.setProperty (juce::Identifier (juce::String (std::string (name))),
                              toVar (value), nullptr);
        }

        /*  AND BORN AS A REOPEN WOULD TAKE IT (audit 2026-12-24, A9; namespace
            draft §183): a trigger born with its address, a cue born waiting to
            be verified, a device born at a prefix, each judged as
            `setAttribute` judges one written after. */
        if (reopenRefuses (showNode, node) || bornListRefused (node, parent)
              || (node.hasType ("Slot") && slotRefused (showNode, parent, node)))
        {
            registry.release (objectId);
            return EditResult::failed (reason::badValue);
        }

        /*  THE INDEX IS A MEMBER POSITION, translated here into the raw child
            index juce::ValueTree wants - `document/Sequence.h` says why, and
            what reading the two as one number cost. No clamp is needed: the
            translation never answers past the last child, because "past the
            last member" already answers `getNumChildren()`, which is where an
            append belongs. */
        undoable::addChild (parent, node, rawIndexForPosition (parent, index), structuralHistory());

        return EditResult::succeeded (objectId);
    }

    EditResult ShowDocument::createList (const std::string& name, const std::string& id,
                                         const Attributes& attributes)
    {
        /*  BORN WITH ITS SETTINGS (namespace draft §74), refused as a cue's
            are and before an identifier is drawn: the name and the identifier
            have arguments of their own, and a row nobody could write later is
            no setting to be born with. */
        const auto* element = Schema::instance().element ("List");
        std::vector<std::pair<std::string_view, std::string>> born { { "name", name } };

        for (const auto& [attributeName, text] : attributes)
        {
            if (attributeName == "name" || attributeName == "id")
                return EditResult::failed (reason::badValue);

            if (element != nullptr)
                if (const auto* attribute = element->attribute (attributeName);
                    attribute != nullptr
                      && (attribute->access() == Access::read || attribute->persist() == Persist::none))
                    return EditResult::failed (reason::readOnly);

            born.emplace_back (attributeName, text);
        }

        /*  `endOfSequence` here and in every create below that appends rather
            than places: the index those creates pass is a member position like
            any other now, and a raw child count passed as one would be the very
            confusion `document/Sequence.h` exists to end - it happens to mean
            the same thing only because a container never has fewer children
            than members. */
        return insertObject (showNode.getChildWithName ("Lists"),
                             endOfSequence, "List", id, born);
    }

    EditResult ShowDocument::createCue (const std::string& parentId, int index,
                                        const std::string& kind, const std::string& name,
                                        const std::string& id, const Attributes& attributes)
    {
        const auto elementName = elementForKind (kind);

        if (elementName.empty())
            return EditResult::failed (reason::typeMismatch);

        auto parent = findById (parentId);

        if (! parent.isValid())
            return EditResult::failed (reason::unknownId);

        /*  `kind` is a read-only attribute derived from the element, so it is
            not written: /godot/cue/<id>/kind reports "group" because the element
            is a Group, and a client cannot turn one into the other by writing
            to it.

            AND NEITHER IS ANY OTHER ROW NOBODY COULD WRITE AFTERWARDS: a cue
            born with a setting is the create and the write it saves, never a
            second door past `setAttribute`'s read-only check. Asked here,
            before `insertObject` draws an identifier, so a refusal leaves the
            registry as it found it. An unknown row and a bad value are
            `insertObject`'s to refuse, as they are for every create. */
        const auto* element = Schema::instance().element (elementName);
        std::vector<std::pair<std::string_view, std::string>> born { { "name", name } };

        for (const auto& [attributeName, text] : attributes)
        {
            if (attributeName == "name" || attributeName == "id")
                return EditResult::failed (reason::badValue);

            if (element != nullptr)
                if (const auto* attribute = element->attribute (attributeName);
                    attribute != nullptr
                      && (attribute->access() == Access::read || attribute->persist() == Persist::none))
                    return EditResult::failed (reason::readOnly);

            born.emplace_back (attributeName, text);
        }

        auto made = insertObject (parent, index, elementName, id, born);

        //  Born locked to a movie: with the movie's cuts, as one locked to it after (audit 2026-12-27, document-4).
        if (made.ok && elementName == "Media")
            keepSoundsAfter (findById (made.id), "lockedTo");

        return made;
    }

    EditResult ShowDocument::groupSelection (const std::vector<std::string>& ids, const std::string& id,
                                             const Attributes& attributes)
    {
        if (auto refusal = refuseIfLocked()) return *refusal;
        if (ids.empty()) return EditResult::failed (reason::badValue);
        std::vector<juce::ValueTree> selected;
        const auto* groupSchema = Schema::instance().element ("Group");
        for (const auto& selectedId : ids)
        {
            const auto node = findById (selectedId);
            if (! node.isValid()) return EditResult::failed (reason::unknownId);
            if (! groupSchema->mayContain (node.getType().toString().toStdString())
                || ! isSequenceChild (node)) return EditResult::failed (reason::typeMismatch);
            if (std::find (selected.begin(), selected.end(), node) == selected.end()) selected.push_back (node);
        }
        // A selected group already carries its selected descendants.
        const auto all = selected;
        selected.erase (std::remove_if (selected.begin(), selected.end(), [&all] (const auto& node)
        {
            for (auto up = node.getParent(); up.isValid(); up = up.getParent())
                if (std::find (all.begin(), all.end(), up) != all.end()) return true;
            return false;
        }), selected.end());
        auto parent = selected.front().getParent();
        const auto containsAll = [&selected] (const juce::ValueTree& candidate)
        {
            for (const auto& node : selected)
            {
                auto up = node.getParent();
                while (up.isValid() && up != candidate) up = up.getParent();
                if (! up.isValid()) return false;
            }
            return true;
        };
        while (parent.isValid() && ! containsAll (parent)) parent = parent.getParent();
        const auto* parentSchema = Schema::instance().element (parent.getType().toString().toStdString());
        if (! parentSchema || ! parentSchema->mayContain ("Group")) return EditResult::failed (reason::badAddress);
        std::vector<juce::ValueTree> ordered;
        const auto walk = [&] (auto&& self, const juce::ValueTree& node) -> void
        {
            if (std::find (selected.begin(), selected.end(), node) != selected.end()) ordered.push_back (node);
            else for (const auto& child : node) self (self, child);
        };
        walk (walk, parent);
        auto first = ordered.front();
        while (first.getParent() != parent) first = first.getParent();
        int position = 0;
        for (const auto& sibling : parent)
        {
            if (sibling == first) break;
            if (isSequenceChild (sibling)) ++position;
        }
        /*  A new sampler takes only what a sampler may hold (§39, §49), asked
            before anything is made: sounds, pictures, and a sound locked to a
            movie only with its movie picked too. */
        std::vector<juce::String> moviesPicked;

        for (const auto& node : ordered)
            if (node.hasType ("Video"))
                moviesPicked.push_back (node[idProperty].toString());

        for (const auto& [name, value] : attributes)
            if (name == "mode" && cue::isSampler (cue::GroupMode { value, {} }))
                for (const auto& node : ordered)
                {
                    const auto lockedTo = node["lockedTo"].toString();

                    /*  A NEW BANK IN A CART takes any cue a press can start
                        (namespace draft §74, AQN). */
                    if (cue::isCart (parent) && ! node.hasType ("Media"))
                    {
                        if (node.hasType ("Cue") || node.hasType ("Timecode"))
                            return EditResult::failed (reason::typeMismatch);

                        continue;
                    }

                    //  A pool is one member of a bank (§168, BQT).
                    if (! node.hasType ("Video") && ! isPool (node)
                          && (! node.hasType ("Media")
                                || (lockedTo.isNotEmpty()
                                      && std::find (moviesPicked.begin(), moviesPicked.end(), lockedTo) == moviesPicked.end())))
                        return EditResult::failed (reason::typeMismatch);
                }

        /*  A NEW POOL (namespace draft §168, BQS) stands directly in a sampler
            group and takes only what a pool may hold, asked before anything is
            made, as the two above are. */
        for (const auto& [name, value] : attributes)
            if (name == "mode" && cue::isPool (cue::GroupMode { value, {} }))
            {
                if (! isSampler (parent))
                    return EditResult::failed (reason::typeMismatch);

                for (const auto& node : ordered)
                    if (! poolTakes (node.getType().toString().toStdString(), node["lockedTo"].toString(),
                                     carriesLockedSounds (node)))
                        return EditResult::failed (reason::typeMismatch);
            }

        /*  And a new time group only what a time group may hold (namespace
            draft §60, AIK): sounds, pictures, timelines and automatic
            sequences, asked before anything is made, with the sampler's
            refusal. */
        for (const auto& [name, value] : attributes)
            if (name == "mode" && cue::isTimeGroup (cue::GroupMode { value, {} }))
                for (const auto& node : ordered)
                    if (! timeGroupTakes (node.getType().toString().toStdString(), groupModeOf (node)))
                        return EditResult::failed (reason::typeMismatch);

        // All sources and the destination are validated before the first edit.
        const auto created = createCue (parent[idProperty].toString().toStdString(), position, "group", "", id,
                                        attributes);
        if (! created.ok) return created;
        const auto group = findById (created.id);
        for (const auto& node : ordered)
        {
            /*  A SOUND ITS MOVIE CARRIED IN ALREADY (a dual cue moves as one,
                37.5 WM) is not moved again: to the end of the group, it would
                land apart from its movie. */
            if (node.hasType ("Media") && node.getParent() == group && node["lockedTo"].toString().isNotEmpty())
                continue;
            move (node[idProperty].toString().toStdString(), created.id, endOfSequence);
        }
        return created;
    }

    EditResult ShowDocument::createRoute (const std::string& cueId,
                                          const std::string& busId,
                                          const std::string& id)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        /*  Only a media cue has anywhere for a sound to go. Refusing here
            rather than in the grammar means the client is told which of its two
            identifiers was wrong, and told it at the moment it asked. */
        if (! isSoundingCue (cue))
            return EditResult::failed (reason::typeMismatch);

        return insertObject (cue, endOfSequence, "Route", id,
                             { { "bus", busId } });
    }

    EditResult ShowDocument::defaultMediaRoute (const std::string& cueId, int channels,
                                               const std::string& id)
    {
        if (auto refusal = refuseIfLocked()) return *refusal;
        const auto cue = findById (cueId);
        if (! cue.isValid()) return EditResult::failed (reason::unknownId);
        if (! cue.hasType ("Media") || channels < 1 || channels > 512)
            return EditResult::failed (reason::typeMismatch);
        for (const auto& child : cue)
            if (child.hasType ("Route") || child.hasType ("Feed"))
                return EditResult::succeeded (child[idProperty].toString().toStdString());

        juce::ValueTree destination;
        for (const auto& bus : showNode.getChildWithName ("Audio"))
            if (bus.hasType ("Bus") && (! destination.isValid()
                || static_cast<int> (bus.getProperty ("firstChannel", 0)) < static_cast<int> (destination.getProperty ("firstChannel", 0))))
                destination = bus;
        if (! destination.isValid()) return EditResult::failed (reason::badAddress);
        const auto width = static_cast<int> (destination.getProperty ("width", 1));
        if (width < 1 || width > 512) return EditResult::failed (reason::typeMismatch);
        // Input-major coefficients: mono feeds both sides of a stereo bus;
        // wider files map matching channels, without an implicit downmix.
        std::string gains;
        for (int input = 0; input < channels; ++input)
            for (int output = 0; output < width; ++output)
            {
                if (! gains.empty()) gains += ' ';
                gains += (input == output || (channels == 1 && width == 2)) ? '1' : '0';
            }
        return insertObject (cue, endOfSequence, "Route", id,
                             { { "bus", destination[idProperty].toString().toStdString() }, { "gains", gains } });
    }

    namespace
    {
        /*  A grid as the document holds it: numbers with a space between,
            spelled the way every number here is, whatever the locale. */
        std::string gridText (const std::vector<double>& grid)
        {
            std::string out;

            for (const auto gain : grid)
            {
                if (! out.empty())
                    out += ' ';

                out += osc::formatDouble (gain);
            }

            return out;
        }
    }

    EditResult ShowDocument::presetMixdown (const std::string& cueId, const std::string& layout, int width)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! cue.hasType ("Media"))
            return EditResult::failed (reason::typeMismatch);

        const auto base = "/godot/cue/" + cueId + "/";
        const auto channels = juce::String (getAttribute (base + "channels").value_or ("0")).getIntValue();

        /*  NO SUCH LAYOUT, A WIDTH THAT IS NOT ONE OR TWO, OR A FILE WITH
            FEWER CHANNELS THAN THE LAYOUT HAS: nothing is written. A file
            with more is taken - a master's objects after its bed, a field's
            higher orders - and those rows are nought. */
        const auto grid = cue::mixdown::preset (layout, width, channels);

        if (grid.empty())
            return EditResult::failed (reason::badValue);

        /*  THE GRID EMPTIED FIRST, so the width may change under it; then
            what the channels are, the grid, and that the cue is mixed down -
            choosing how is choosing to. One transaction, the command's. */
        for (const auto& [row, value] : std::vector<std::pair<std::string, std::string>> {
                 { "mixdown", {} },
                 { "mixdownWidth", std::to_string (width) },
                 { "layout", layout },
                 { "mixdown", gridText (grid) },
                 { "multichannel", "mixdown" } })
            if (const auto result = setAttribute (base + row, value); ! result.ok)
                return result;

        return EditResult::succeeded (cueId);
    }

    EditResult ShowDocument::aimMixdown (const std::string& cueId, double degrees)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! cue.hasType ("Media"))
            return EditResult::failed (reason::typeMismatch);

        const auto base = "/godot/cue/" + cueId + "/";
        const auto channels = juce::String (getAttribute (base + "channels").value_or ("0")).getIntValue();
        const auto width = juce::String (getAttribute (base + "mixdownWidth").value_or ("2")).getIntValue();

        //  A field's alone: a 5.1 has no aim to turn.
        const auto grid = cue::mixdown::aimed (getAttribute (base + "layout").value_or (std::string {}),
                                               width, channels, degrees);

        if (grid.empty() || ! std::isfinite (degrees))
            return EditResult::failed (reason::badValue);

        return setAttribute (base + "mixdown", gridText (grid));
    }

    EditResult ShowDocument::createSlot (const std::string& mountId,
                                         const std::string& address,
                                         const std::string& id)
    {
        auto mount = findById (mountId);

        if (! mount.isValid())
            return EditResult::failed (reason::unknownId);

        /*  A slot belongs to the processor it is an input of. Declared on the
            mount rather than in a pool of its own, because "which of WFS-DIY's
            inputs this show uses" is a fact about that mount and moves with it
            when somebody re-points the show at another box. */
        if (mount.getType().toString() != "Mount")
            return EditResult::failed (reason::typeMismatch);

        return insertObject (mount, endOfSequence, "Slot", id,
                             { { "address", address } });
    }

    EditResult ShowDocument::createRackChannel (const std::string& channelClass,
                                                const std::string& id,
                                                const std::string& access,
                                                const std::string& name)
    {
        /*  ASKED HERE AS WELL AS AT THE DOOR, because this is the one create
            that changes the document before it reaches `insertObject`: the
            `<Rack/>` below is made on demand and added to the tree first. A
            lock asked only at the door would let a locked show gain an empty
            rack, move `revision()` and `showRevision()` through the listener,
            light the dirty dot - and THEN refuse. A document changed by a
            refusal, in the phase whose subject is trusting the save.

            No other create has that shape: `createRole` and
            `createPersistent` answer with an existing child before they
            insert anything, and every other create only reads on its way to
            the door. A create added later that makes a container on demand
            needs this line too. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        auto audio = showNode.getChildWithName ("Audio");

        if (! audio.isValid())
            return EditResult::failed (reason::unknownId);

        /*  AND WHAT THE DOOR WOULD REFUSE, asked before the rack is made for
            the same reason (audit 2026-12-02): a class or access the schema
            does not know, or an identifier malformed or taken, refused after
            the add and left an empty `<Rack/>` in a dirty show. The name is
            free text. */
        if (const auto* channel = Schema::instance().element ("Channel"); channel != nullptr)
        {
            for (const auto& [attributeName, text] : { std::pair<std::string_view, std::string> { "class", channelClass },
                                                       std::pair<std::string_view, std::string> { "access", access } })
            {
                if (attributeName == "access" && text.empty())
                    continue;

                Value value;
                const auto* attribute = channel->attribute (attributeName);

                if (attribute == nullptr || ! Schema::parseValue (*attribute, text, value).ok)
                    return EditResult::failed (reason::typeMismatch);
            }
        }

        if (! id.empty() && (! Id::isValid (id) || registry.isTaken (id)))
            return EditResult::failed (reason::unknownId);

        /*  THE RACK IS MADE ON DEMAND, the way a group's header is: there is at
            most one, it carries nothing itself, and a show with no rack should
            not have an empty one in the file for the sake of it. */
        auto rack = audio.getChildWithName ("Rack");

        if (! rack.isValid())
        {
            rack = juce::ValueTree ("Rack");
            audio.addChild (rack, -1, nullptr);
        }

        std::vector<std::pair<std::string_view, std::string>> attributes { { "class", channelClass } };

        if (! access.empty())
            attributes.push_back ({ "access", access });

        /*  A NAME IT CAN BE CALLED BY AT ONCE (the author, 2026-11-23: a mic
            cue on a channel nobody had named showed its identifier, which
            "looks like a bug"), as an output arrives "Mix 2" and an input
            "Input 3": "Channel 2", or "Aux 1" for a shared one, counted over
            the rack's channels of its own kind - the words the Rack tab gave
            an unnamed channel already. Renamed when somebody knows what it is. */
        auto called = name;

        if (called.empty())
        {
            const auto shared = access == "shared";
            auto same = 0;

            for (const auto& child : rack)
                if (child.hasType ("Channel") && (child["access"].toString() == "shared") == shared)
                    ++same;

            called = (shared ? std::string ("Aux ") : std::string ("Channel ")) + std::to_string (same + 1);
        }

        attributes.push_back ({ "name", called });

        return insertObject (rack, endOfSequence, "Channel", id, attributes);
    }

    //==============================================================================
    EditResult ShowDocument::writeOwned (juce::ValueTree node, std::string_view element,
                                         std::string_view name, std::string_view text)
    {
        const auto* attribute = Schema::instance().attribute (element, name);

        if (attribute == nullptr || ! node.isValid())
            return EditResult::failed (reason::badAddress);

        Value value;

        if (! Schema::parseValue (*attribute, text, value).ok)
            return EditResult::failed (reason::typeMismatch);

        if (const juce::Identifier property { juce::String (std::string (name)) }; ! standsAbsent (node, property, *attribute, toVar (value)))
            node.setProperty (property, toVar (value), historyFor (*attribute));

        return EditResult::succeeded (node[idProperty].toString().toStdString());
    }

    std::vector<juce::ValueTree> ShowDocument::busNodes() const
    {
        const auto audio = showNode.getChildWithName ("Audio");

        std::vector<juce::ValueTree> buses;

        if (! audio.isValid())
            return buses;

        for (const auto& child : audio)
            if (child.hasType ("Bus"))
                buses.push_back (child);

        /*  READ ORDER IS CHANNEL ORDER. A show written by the layout commands
            has the two the same and this changes nothing; a show written by
            hand may not, and then the list the designer is shown reads up the
            interface rather than down the file, which is the order they wired
            it in. Stable, so two buses that somehow start on the same channel
            keep the order the file gave them rather than swapping about
            between one command and the next. */
        const auto* first = Schema::instance().attribute ("Bus", "firstChannel");
        const auto defaultFirst = first != nullptr
                                    ? juce::String (juce::CharPointer_UTF8 (first->defaultText().data()),
                                                    first->defaultText().size()).getIntValue()
                                    : 0;

        const auto channelOf = [defaultFirst] (const juce::ValueTree& bus)
        {
            static const juce::Identifier property { "firstChannel" };

            return bus.hasProperty (property) ? static_cast<int> (bus[property]) : defaultFirst;
        };

        std::stable_sort (buses.begin(), buses.end(),
                          [&channelOf] (const juce::ValueTree& a, const juce::ValueTree& b)
                          { return channelOf (a) < channelOf (b); });

        return buses;
    }

    std::vector<juce::ValueTree> ShowDocument::inputNodes() const
    {
        std::vector<juce::ValueTree> inputs;

        const auto container = showNode.getChildWithName ("Audio").getChildWithName ("Inputs");

        if (! container.isValid())
            return inputs;

        for (const auto& child : container)
            if (child.hasType ("Input"))
                inputs.push_back (child);

        /*  READ ORDER IS CHANNEL ORDER, as the buses' is and for their reason:
            the list is read beside an interface, not beside a file. The default
            first channel is nought, which is what the table says. */
        const auto channelOf = [] (const juce::ValueTree& input)
        {
            static const juce::Identifier property { "firstChannel" };

            return input.hasProperty (property) ? static_cast<int> (input[property]) : 0;
        };

        std::stable_sort (inputs.begin(), inputs.end(),
                          [&channelOf] (const juce::ValueTree& a, const juce::ValueTree& b)
                          { return channelOf (a) < channelOf (b); });

        return inputs;
    }

    juce::ValueTree ShowDocument::inputsContainer (bool make)
    {
        auto audio = showNode.getChildWithName ("Audio");

        if (! audio.isValid())
            return {};

        auto inputs = audio.getChildWithName ("Inputs");

        if (! inputs.isValid() && make)
        {
            /*  AT A FIXED PLACE - after the last bus - whichever container was
                asked for first, so the canonical bytes of a show do not depend
                on the order two creates happened in: `createPlugin` puts the
                plugin set after the last bus AND after this. Outside the
                history, as the plugin set's container is: it carries nothing,
                and the input that made it is the step Undo takes back. */
            int at = 0;

            for (int i = 0; i < audio.getNumChildren(); ++i)
                if (audio.getChild (i).hasType ("Bus"))
                    at = i + 1;

            inputs = juce::ValueTree ("Inputs");
            audio.addChild (inputs, at, nullptr);
        }

        return inputs;
    }

    /*  THE GAINS INTO SOMETHING MADE WIDER OR NARROWER, an output's routes
        (`Route`, `bus`) or a processor's input's feeds (`Feed`, `slot`). Each
        row keeps the coefficients of the channels that stay and gains a nought
        for each new one - a channel nobody has routed anything to receives
        nothing. A list that was no whole number of rows before is left as it
        was found. */
    void ShowDocument::reshapeGains (const char* element, const char* target, const std::string& id, int was, int now)
    {
        was = std::max (1, was);
        now = std::max (1, now);

        const juce::Identifier type { element }, targetRow { target }, gains { "gains" };
        const auto* gainsRow = Schema::instance().attribute (element, "gains");

        if (was == now || gainsRow == nullptr)
            return;

        const std::function<void (const juce::ValueTree&)> reshape = [&] (const juce::ValueTree& node)
        {
            for (auto child : node)
            {
                if (child.hasType (type) && child[targetRow].toString().toStdString() == id)
                {
                    juce::StringArray old;
                    old.addTokens (child[gains].toString(), " ", {});
                    old.removeEmptyStrings();

                    if (old.isEmpty() || old.size() % was != 0)
                        continue;

                    juce::StringArray rows;

                    for (int row = 0; row < old.size() / was; ++row)
                        for (int column = 0; column < now; ++column)
                            rows.add (column < was ? old[row * was + column] : juce::String ("0"));

                    std::string canonical;

                    if (Schema::parseList (*gainsRow, rows.joinIntoString (" ").toStdString(), canonical).ok)
                    {
                        auto* const onto = historyFor (*gainsRow);
                        keepBefore (child, gains, onto);
                        child.setProperty (gains, juce::String (canonical), onto);
                    }
                }

                reshape (child);
            }
        };

        reshape (showNode);
    }

    namespace
    {
        /*  The rows each side of the interface is written in. */
        struct LayoutRows
        {
            const char* element;
            const char* prefix;
            const char* patch;
            const char* settled;
        };

        LayoutRows layoutRows (bool outputs)
        {
            return outputs ? LayoutRows { "Bus", "/godot/bus/", "outputPatch", "patchSettled" }
                           : LayoutRows { "Input", "/godot/input/", "inputPatch", "inputPatchSettled" };
        }
    }

    ShowDocument::HardwareOf ShowDocument::hardwareNow (LayoutSide side) const
    {
        HardwareOf out;

        //  Only asked for the sake of two histories on one show.
        if (agentHistory.empty())
            return out;

        const auto outputs = side == LayoutSide::outputs;
        const auto rows = layoutRows (outputs);
        std::vector<int> patch;

        if (! audio::readPatch (getAttribute (std::string ("/godot/audio/") + rows.patch).value_or (std::string {}), patch))
            return out;

        std::vector<BusShape> shapes;

        for (const auto& node : outputs ? busNodes() : inputNodes())
        {
            const auto id = node[idProperty].toString().toStdString();
            const auto number = [this, &rows, &id] (const char* row, int otherwise)
            {
                const auto text = getAttribute (rows.prefix + id + "/" + row);
                return text.has_value() ? juce::String (*text).getIntValue() : otherwise;
            };

            shapes.push_back ({ id, number ("width", 1), number ("firstChannel", 0) });
            out.channels[id] = hardwareOf (shapes.back(), patch);
        }

        out.isPacked = isPacked (shapes);
        return out;
    }

    void ShowDocument::settleLayout (LayoutSide side, const HardwareOf& before, const HardwareOf& moved)
    {
        const auto outputs = side == LayoutSide::outputs;
        const auto rows = layoutRows (outputs);
        const auto nodes = outputs ? busNodes() : inputNodes();

        std::vector<BusShape> shapes;
        auto ends = 0;
        auto shared = false;

        for (const auto& node : nodes)
        {
            BusShape shape;
            shape.id = node[idProperty].toString().toStdString();
            shape.width = juce::String (getAttribute (rows.prefix + shape.id + "/width").value_or ("1")).getIntValue();
            shape.firstChannel = juce::String (getAttribute (rows.prefix + shape.id + "/firstChannel").value_or ("0")).getIntValue();
            shared = shared || (! shapes.empty() && shape.firstChannel < ends);
            ends = std::max (ends, shape.firstChannel + shape.width);
            shapes.push_back (std::move (shape));
        }

        /*  NOR ONE ON SOCKETS NEITHER HISTORY PUT IT ON (C27, read by others): with an
            output deleted by the agent, the Undo of another's delete put the first back
            on the channels and left the agent's shorter patch, in order and without a
            gap - and it came out of its neighbour's speakers. What the move itself
            brought is somebody's: a patch, undone. */
        const auto strayed = [now = hardwareNow (side).channels, &before, &moved]
        {
            return std::any_of (now.begin(), now.end(), [&] (const auto& one)
            {
                const auto had = before.channels.find (one.first), came = moved.channels.find (one.first);
                const auto isThat = [&one] (const auto& found, const auto& seen) { return found != seen.channels.end() && found->second == one.second; };
                return (had != before.channels.end() || came != moved.channels.end()) && ! isThat (had, before) && ! isThat (came, moved);
            });
        }();

        /*  A list the commands had kept without a gap has none after it either; one with
            a hole in it is somebody's rig, and is laid out again only where two share. */
        if (! shared && ! strayed && ! (before.isPacked && ! isPacked (shapes)))
            return;

        std::vector<int> patch;

        if (! audio::readPatch (getAttribute (std::string ("/godot/audio/") + rows.patch).value_or (std::string {}), patch))
            return;

        std::vector<std::vector<int>> hardware;

        for (const auto& shape : shapes)
        {
            const auto fits = [&shape] (const HardwareOf& seen)
            {
                const auto found = seen.channels.find (shape.id);
                return found != seen.channels.end() && static_cast<int> (found->second.size()) == shape.width ? &found->second : nullptr;
            };

            const auto* had = fits (before);
            const auto* came = fits (moved);
            hardware.push_back (had != nullptr ? *had : came != nullptr ? *came : std::vector<int> {});

            //  Made wider or narrower by the move: what it had, and the rest after.
            if (had == nullptr && came == nullptr)
                if (const auto found = before.channels.find (shape.id); found != before.channels.end())
                    hardware.back().assign (found->second.begin(),
                                            found->second.begin() + std::min (static_cast<std::ptrdiff_t> (found->second.size()),
                                                                              static_cast<std::ptrdiff_t> (std::max (shape.width, 0))));
        }

        const auto following = patch.empty() && getAttribute (std::string ("/godot/audio/") + rows.settled).value_or ("false") != "true";
        const auto laid = packed (shapes, std::move (hardware), patch, following);

        if (! laid.problem.empty())
            return;

        const auto write = [] (juce::ValueTree node, const char* element, const char* row, const std::string& text)
        {
            Value value;

            if (const auto* attribute = Schema::instance().attribute (element, row);
                attribute != nullptr && Schema::parseValue (*attribute, text, value).ok)
                node.setProperty (juce::Identifier (row), toVar (value), nullptr);
        };

        //  Nor does any of them count as written on since (`lastWriteInside`).
        const auto stamps = lastShowWrite;
        historyMoving = true;

        for (std::size_t at = 0; at < laid.buses.size() && at < nodes.size(); ++at)
            write (nodes[at], rows.element, "firstChannel", std::to_string (laid.buses[at].firstChannel));

        auto audioNode = showNode.getChildWithName ("Audio");

        if (laid.patchChanged)
            write (audioNode, "Audio", rows.patch, audio::writePatch (laid.outputPatch));

        historyMoving = false;
        movedRows.clear();
        lastShowWrite = stamps;

        /*  WORKED OUT, AND SO NOBODY'S WRITE since a step of the agent's: what it left
            there is what is there now, or it could not be taken back. */
        for (auto& step : agentHistory)
            if (! step.undone)
                for (auto& value : step.values)
                    if (value.property.toString() == rows.patch
                          || (value.property.toString() == "firstChannel" && value.node.hasType (rows.element)))
                        value.after = value.node.getProperty (value.property);
    }

    EditResult ShowDocument::applyLayout (const LayoutEdit& asked, const std::string& id,
                                          const std::string& kind, LayoutSide side)
    {
        //  What is done, which is what was asked unless the matrix has a say (below).
        auto edit = asked;

        /*  ASKED HERE, not only at `insertObject`'s door, for the reason
            `createRackChannel` gives: everything below changes the document
            before any create is reached - the repacked channels, the reorder,
            the patch - so a lock asked later would let a locked show be
            rearranged and THEN refuse. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        auto audio = showNode.getChildWithName ("Audio");

        if (! audio.isValid())
            return EditResult::failed (reason::unknownId);

        /*  THE TWO SIDES OF THE INTERFACE (2026-09-26, namespace draft §18.2).
            The buses are the outputs and live in <Audio> itself; the named
            inputs are the other side and live in its <Inputs>. One arithmetic,
            and these are everything that differs. */
        const auto outputs = side == LayoutSide::outputs;
        const std::string element = outputs ? "Bus" : "Input";
        const juce::Identifier elementType { element.c_str() };
        const std::string prefix = outputs ? "/godot/bus/" : "/godot/input/";
        const std::string patchRow = outputs ? "/godot/audio/outputPatch" : "/godot/audio/inputPatch";
        const std::string settledRow = outputs ? "/godot/audio/patchSettled"
                                               : "/godot/audio/inputPatchSettled";

        const auto nodes = outputs ? busNodes() : inputNodes();

        /*  ONE MATRIX, AND LAST (namespace draft 156, BMJ). The matrix is the
            block of plain outputs after every direct out and mix, so whatever
            is made or moved lands before it, and it is neither made twice nor
            moved. Said here and not by the arithmetic, which knows nothing of
            kinds: to it this is a create at an index. What follows from last
            is worth having - the matrix grows and shrinks at the end of the
            channels, and moves no other output's. */
        auto matrixAt = -1;

        if (outputs)
            for (std::size_t at = 0; at < nodes.size(); ++at)
                if (nodes[at][juce::Identifier ("kind")].toString() == "matrix")
                    matrixAt = static_cast<int> (at);

        if (edit.kind == LayoutEdit::Kind::create && kind == "matrix")
        {
            if (matrixAt >= 0)
                return EditResult::failed (reason::badValue);

            edit.index = -1;
        }
        else if (matrixAt >= 0 && edit.kind == LayoutEdit::Kind::create)
        {
            if (edit.index < 0 || edit.index > matrixAt)
                edit.index = matrixAt;
        }
        else if (matrixAt >= 0 && edit.kind == LayoutEdit::Kind::move)
        {
            if (nodes[static_cast<std::size_t> (matrixAt)][idProperty].toString().toStdString() == id)
                return EditResult::failed (reason::badValue);

            if (edit.index < 0 || edit.index >= matrixAt)
                edit.index = matrixAt - 1;
        }

        std::vector<BusShape> before;
        before.reserve (nodes.size());

        for (const auto& bus : nodes)
        {
            BusShape shape;
            shape.id = bus[idProperty].toString().toStdString();

            /*  Through `getAttribute`, so a bus whose width the canonical
                writer dropped for being its default reads 1 rather than
                nought. Reading the property raw is the bug that made every
                saved-and-reopened show refuse its feeds as `bad-route`
                (`cue/ShowWalk.h` records it), and it is the same tree and the
                same omission here. */
            const auto width = getAttribute (prefix + shape.id + "/width");
            const auto first = getAttribute (prefix + shape.id + "/firstChannel");

            /*  `getIntValue` rather than `std::stoi`, which throws: every value
                here has been through the schema, so a number is what is there -
                but a door that reads a document must not be the one place a
                malformed file becomes an exception. */
            shape.width = width.has_value() ? juce::String (*width).getIntValue() : 1;
            shape.firstChannel = first.has_value() ? juce::String (*first).getIntValue() : 0;
            before.push_back (std::move (shape));
        }

        const auto settledText = getAttribute (settledRow);
        const auto patchText = getAttribute (patchRow);

        std::vector<int> patch;

        if (patchText.has_value() && ! audio::readPatch (*patchText, patch))
            return EditResult::failed (reason::badValue);

        const auto layout = applyLayoutEdit (before, patch,
                                             settledText.value_or ("false") == "true", edit);

        if (! layout.problem.empty())
            return EditResult::failed (edit.kind == LayoutEdit::Kind::create
                                         || edit.kind == LayoutEdit::Kind::resize
                                       ? reason::badValue : reason::unknownId);

        /*  AN INPUT IS ONE TO EIGHT CHANNELS - a microphone, a stereo line, a
            small multichannel feed - where a bus may be as wide as a processor
            send. Said here rather than by the arithmetic, which knows nothing
            of either side. */
        if (! outputs && (edit.kind == LayoutEdit::Kind::create || edit.kind == LayoutEdit::Kind::resize)
              && (edit.width < 1 || edit.width > 8))
            return EditResult::failed (reason::badValue);

        /*  AN OUTPUT IS NOT MADE NARROWER THAN A PROCESSOR INPUT IT CARRIES
            (audit 2026-12-24, A9; namespace draft §183): `validate()` refuses
            the file for a slot that runs off the end of its bus, so the resize
            that would leave one is refused here, before anything has moved. */
        if (outputs && edit.kind == LayoutEdit::Kind::resize)
            for (const auto& mounts : showNode)
                if (mounts.getType().toString() == "Mounts")
                    for (const auto& mount : mounts)
                        for (const auto& slot : mount)
                            if (slot.getType().toString() == "Slot"
                                  && slot[juce::Identifier ("bus")].toString().toStdString() == id
                                  && static_cast<int> (slot.getProperty ("firstChannel", 0))
                                       + static_cast<int> (slot.getProperty ("width", 1)) > edit.width)
                                return EditResult::failed (reason::badValue);

        /*  WHERE THE LIST LIVES: <Audio> for the buses, its <Inputs> for the
            named inputs - made by the first input, after every check above has
            passed, so a refused create leaves no container behind. */
        auto parent = outputs ? audio : inputsContainer (edit.kind == LayoutEdit::Kind::create);

        if (! parent.isValid())
            return EditResult::failed (reason::unknownId);

        /*  THE STRUCTURAL STEP FIRST, so that a refusal inside it - an
            identifier already taken, a lock that arrived between two lines -
            leaves the channels as they were rather than repacked around a bus
            that was never made. */
        std::string made = id;

        switch (edit.kind)
        {
            case LayoutEdit::Kind::create:
            {
                /*  AN INPUT IS NAMED AS AN OUTPUT IS, by how many there are:
                    "Input 3", renamed when somebody knows it is Voix solo. */
                if (! outputs)
                {
                    const auto created = insertObject (parent, edit.index < 0 ? endOfSequence : edit.index,
                                                       element, id,
                                                       { { "name", "Input " + std::to_string (nodes.size() + 1) } });

                    if (! created.ok)
                        return created;

                    made = created.id;
                    break;
                }

                /*  A NAME IT CAN BE CALLED BY AT ONCE. An output with no name
                    is a row reading "Bus" in a menu of them, and the first
                    thing anybody would do is type one - so it arrives with
                    "Direct 3" or "Mix 2" and is renamed if that is wrong.
                    Counted over the outputs of its own kind rather than over
                    all of them, and by how many there are rather than by the
                    highest number in use: two outputs called "Mix 2" is a
                    smaller surprise than a designer's own names being read for
                    numbering.

                    `name` is `rw`, so a rename is an ordinary `node.set` and
                    nothing here has to know about it. */
                auto sameKind = 0;

                for (const auto& bus : nodes)
                    if (getAttribute ("/godot/bus/" + bus[idProperty].toString().toStdString() + "/kind")
                          .value_or ("direct") == kind)
                        ++sameKind;

                //  The matrix is the one of its kind, and its outputs are numbers: no count in its name.
                const auto name = kind == "matrix" ? std::string ("Matrix")
                                                   : (kind == "mix" ? std::string ("Mix ") : std::string ("Direct "))
                                                       + std::to_string (sameKind + 1);

                const auto created = insertObject (audio, edit.index < 0 ? endOfSequence : edit.index,
                                                   "Bus", id, { { "kind", kind }, { "name", name } });

                if (! created.ok)
                    return created;

                made = created.id;
                break;
            }

            case LayoutEdit::Kind::remove:
            {
                auto node = findById (id);

                if (! node.isValid() || ! node.hasType (elementType))
                    return EditResult::failed (reason::unknownId);

                /*  AN INPUT TAKES NOTHING WITH IT, on purpose: what names it -
                    a mic cue, the LTC input, an insert's key - is left as it
                    was written. Empty or naming nothing, each ends the same
                    way at GO and is said by validate, and Undo, which puts
                    the input back under its identifier, finds them whole. */
                if (! outputs)
                {
                    std::vector<std::string> released;
                    collectIds (node, released);
                    undoable::removeChild (parent, node, structuralHistory());

                    for (const auto& gone : released)
                        registry.release (gone);

                    break;
                }

                /*  EVERY DESTINATION THAT NAMED IT GOES WITH IT, in this same
                    transaction. A route left naming a bus that has gone is a
                    run that fails `bad-route`, and it fails at GO rather than
                    here - months later, in a room with an audience in it. */
                std::vector<juce::ValueTree> orphans;
                std::vector<juce::ValueTree> clear;
                std::vector<juce::ValueTree> unpoint;

                const auto visit = [&] (const juce::ValueTree& node_, auto&& recurse) -> void
                {
                    for (const auto& child : node_)
                    {
                        /*  A SEND GOES THE WAY A ROUTE DOES. Both are objects
                            whose whole content is a destination and what
                            reaching it costs; with the destination gone there
                            is nothing left for either to be, and a send
                            naming no bus would be a strip in the mixer that
                            feeds nowhere. */
                        if ((child.hasType ("Route") || child.hasType ("Send"))
                              && child["bus"].toString().toStdString() == id)
                            orphans.push_back (child);
                        else if (child.hasType ("Slot") && child["bus"].toString().toStdString() == id)
                            clear.push_back (child);
                        else if (isSoundingCue (child)
                                   && child["directOut"].toString().toStdString() == id)
                            unpoint.push_back (child);

                        recurse (child, recurse);
                    }
                };

                visit (showNode, visit);

                for (const auto& orphan : orphans)
                {
                    std::vector<std::string> released;
                    collectIds (orphan, released);
                    undoable::removeChild (orphan.getParent(), orphan, structuralHistory());

                    for (const auto& gone : released)
                        registry.release (gone);
                }

                /*  A processor input keeps its name and its width and loses the
                    bus it fed from: the slot is a declaration about the
                    processor, which has not changed, and `wfg validate` then
                    says it feeds from nowhere. Deleting it would throw away
                    an address and a width somebody typed. */
                for (const auto& slot : clear)
                    setAttribute ("/godot/slot/" + slot[idProperty].toString().toStdString() + "/bus", "");

                /*  AND A CUE KEEPS EVERYTHING BUT THE POINTER. Deleting the
                    cue, or leaving it aimed at a bus that is gone, would both
                    be worse than saying it lands nowhere: the file, the level
                    and the ranges are what somebody wrote, and only the
                    destination has stopped existing. */
                for (const auto& cue : unpoint)
                    setAttribute ("/godot/cue/" + cue[idProperty].toString().toStdString() + "/directOut", "");

                std::vector<std::string> released;
                collectIds (node, released);
                undoable::removeChild (audio, node, structuralHistory());

                for (const auto& gone : released)
                    registry.release (gone);

                break;
            }

            case LayoutEdit::Kind::move:
            case LayoutEdit::Kind::resize:
            {
                const auto node = findById (id);

                if (! node.isValid() || ! node.hasType (elementType))
                    return EditResult::failed (reason::unknownId);

                break;
            }
        }

        /*  THE DOCUMENT IS PUT INTO THE LIST'S ORDER, which for a show written
            by these commands it already is. `moveChild` one at a time rather
            than a sort, because every step has to be an undoable action on the
            same history - and because the answer is one pass: each bus in
            turn is moved to where the layout says it goes. */
        for (std::size_t at = 0; at < layout.buses.size(); ++at)
        {
            const auto& wanted = layout.buses[at];
            const auto node = wanted.id.empty() ? findById (made) : findById (wanted.id);

            if (! node.isValid())
                continue;

            if (const auto raw = parent.indexOf (node);
                raw >= 0 && raw != rawIndexForPosition (parent, static_cast<int> (at)))
                undoable::moveChild (parent, raw,
                                     std::min (rawIndexForPosition (parent, static_cast<int> (at)),
                                               parent.getNumChildren() - 1),
                                     structuralHistory());
        }

        for (const auto& wanted : layout.buses)
        {
            const auto node = wanted.id.empty() ? findById (made) : findById (wanted.id);

            if (! node.isValid())
                continue;

            if (const auto result = writeOwned (node, element, "firstChannel",
                                                std::to_string (wanted.firstChannel));
                ! result.ok)
                return result;

            if (const auto result = writeOwned (node, element, "width",
                                                std::to_string (wanted.width));
                ! result.ok)
                return result;
        }

        /*  A MATRIX MADE NARROWER LOSES THE TRIMS OF THE OUTPUTS IT LOST
            (namespace draft 156): a trim is one output's, and a list longer
            than the matrix is one the write door refuses. */
        if (outputs && edit.kind == LayoutEdit::Kind::resize)
            if (const auto node = findById (id); node.isValid() && node[juce::Identifier ("kind")].toString() == "matrix")
            {
                juce::StringArray trims;
                trims.addTokens (node[juce::Identifier ("trims")].toString(), " ", {});
                trims.removeEmptyStrings();

                if (trims.size() > edit.width)
                {
                    trims.removeRange (edit.width, trims.size() - edit.width);

                    if (const auto result = setAttribute ("/godot/bus/" + id + "/trims",
                                                          trims.joinIntoString (" ").toStdString());
                        ! result.ok)
                        return result;
                }
            }

        /*  AND EVERY ROUTE INTO AN OUTPUT MADE WIDER OR NARROWER KEEPS ITS ROWS
            (audit 2026-12-24, A9; namespace draft §183, BVD). Gains are rows
            as wide as their output, so a list written for the old width did
            not divide into the new one, and `validate()` refused the saved
            show: a stereo out made three wide was a show that did not open.
            In the resize's own step of undo. */
        if (outputs && edit.kind == LayoutEdit::Kind::resize)
        {
            auto was = 1;

            for (const auto& shape : before)
                if (shape.id == id)
                    was = shape.width;

            reshapeGains ("Route", "bus", id, was, edit.width);
        }

        /*  AND THE PATCH LAST. `patchChanged` is false in the two cases that
            must not write: a show still following its list, where the patch
            stays empty and the outputs follow the order, and an edit that
            moved nothing the patch could see. */
        if (layout.patchChanged)
            if (const auto result = setAttribute (patchRow, audio::writePatch (layout.outputPatch));
                ! result.ok)
                return result;

        return EditResult::succeeded (made);
    }

    EditResult ShowDocument::createBus (const std::string& kind, int width, int index,
                                        const std::string& id)
    {
        if (kind != "direct" && kind != "mix" && kind != "matrix")
            return EditResult::failed (reason::badValue);

        LayoutEdit edit;
        edit.kind = LayoutEdit::Kind::create;
        edit.index = index;
        edit.width = width;

        return applyLayout (edit, id, kind);
    }

    EditResult ShowDocument::startNewShow (int tracks)
    {
        if (tracks < 0)
            return EditResult::failed (reason::badValue);

        if (const auto list = createList ("Main"); ! list.ok)
            return list;

        if (const auto count = setAttribute ("/godot/audio/tracks", std::to_string (tracks));
            ! count.ok)
            return count;

        /*  A STEREO MIX ON THE FIRST TWO CHANNELS, named the way anybody wiring
            a rig would. A mix and not a direct out (the author, 2026-11-20:
            "The default output should be a stereo mix and not a stereo direct
            out"): every cue can send into it at once, where a direct out is
            one cue's own. A show with tracks and no bus is refused at the door
            of the audio graph, so this is not a convenience. */
        const auto out = createBus ("mix", 2);

        if (! out.ok)
            return out;

        if (const auto named = setAttribute ("/godot/bus/" + out.id + "/name", "Main L/R");
            ! named.ok)
            return named;

        return EditResult::succeeded (out.id);
    }

    EditResult ShowDocument::removeBus (const std::string& id)
    {
        LayoutEdit edit;
        edit.kind = LayoutEdit::Kind::remove;
        edit.id = id;

        return applyLayout (edit, id, {});
    }

    EditResult ShowDocument::moveBus (const std::string& id, int index)
    {
        LayoutEdit edit;
        edit.kind = LayoutEdit::Kind::move;
        edit.id = id;
        edit.index = index;

        return applyLayout (edit, id, {});
    }

    EditResult ShowDocument::resizeBus (const std::string& id, int width)
    {
        LayoutEdit edit;
        edit.kind = LayoutEdit::Kind::resize;
        edit.id = id;
        edit.width = width;

        return applyLayout (edit, id, {});
    }

    EditResult ShowDocument::createInput (int width, int index, const std::string& id)
    {
        LayoutEdit edit;
        edit.kind = LayoutEdit::Kind::create;
        edit.index = index;
        edit.width = width;

        return applyLayout (edit, id, {}, LayoutSide::inputs);
    }

    EditResult ShowDocument::removeInput (const std::string& id)
    {
        LayoutEdit edit;
        edit.kind = LayoutEdit::Kind::remove;
        edit.id = id;

        return applyLayout (edit, id, {}, LayoutSide::inputs);
    }

    EditResult ShowDocument::moveInput (const std::string& id, int index)
    {
        LayoutEdit edit;
        edit.kind = LayoutEdit::Kind::move;
        edit.id = id;
        edit.index = index;

        return applyLayout (edit, id, {}, LayoutSide::inputs);
    }

    EditResult ShowDocument::resizeInput (const std::string& id, int width)
    {
        LayoutEdit edit;
        edit.kind = LayoutEdit::Kind::resize;
        edit.id = id;
        edit.width = width;

        return applyLayout (edit, id, {}, LayoutSide::inputs);
    }

    EditResult ShowDocument::createFeed (const std::string& cueId,
                                         const std::string& slotId,
                                         const std::string& id)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! isSoundingCue (cue))
            return EditResult::failed (reason::typeMismatch);

        return insertObject (cue, endOfSequence, "Feed", id,
                             { { "slot", slotId } });
    }

    EditResult ShowDocument::createInsert (const std::string& cueId,
                                           const std::string& channelId,
                                           const std::string& id)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (cue.getType().toString() != "Media")
            return EditResult::failed (reason::typeMismatch);

        return insertObject (cue, endOfSequence, "Insert", id,
                             { { "channel", channelId } });
    }

    EditResult ShowDocument::createSend (const std::string& cueId,
                                         const std::string& busId,
                                         const std::string& id,
                                         const std::string& level,
                                         bool keepLoop)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! isSoundingCue (cue))
            return EditResult::failed (reason::typeMismatch);

        /*  ONE SEND PER BUS PER CUE, refused here rather than tolerated.

            Two sends into one mix channel would sum to a level that is on no
            fader: the mixer would draw two strips for one destination and the
            sound would be the sum of both, so moving either would be a
            surprise. A send is the level of a cue at a mix, and there is one
            of those. `badValue` rather than `typeMismatch` because both
            identifiers name what they claim to - it is the pairing that
            already exists. */
        for (const auto& child : cue)
            if (child.hasType ("Send")
                 && child.getProperty ("bus").toString().toStdString() == busId)
                return EditResult::failed (reason::badValue);

        /*  NO SEND THAT WOULD MAKE AN AUX HEAR ITSELF (namespace draft §176,
            BUE): into itself, or into an aux that comes back to it. */
        if (! keepLoop && sendClosesLoop (cue, busId))
            return EditResult::failed (reason::feedbackLoop);

        /*  BORN AT ITS LEVEL WHEN ONE IS GIVEN: in the object before it is
            added, so no tick ever routes it at the default (see the command's
            own note in DocumentCommands.cpp). */
        std::vector<std::pair<std::string_view, std::string>> attributes { { "bus", busId } };

        if (! level.empty())
            attributes.push_back ({ "level", level });

        return insertObject (cue, endOfSequence, "Send", id, attributes);
    }

    EditResult ShowDocument::createFx (const std::string& cueId,
                                       const std::string& pluginId,
                                       const std::string& id)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! isSoundingCue (cue))
            return EditResult::failed (reason::typeMismatch);

        /*  AN ENTRY OF THE SET, by its id: a plugin the show declared, whether
            or not tonight's machine has it. */
        const auto entry = findById (pluginId);

        if (! entry.isValid() || entry.getType().toString() != "Plugin")
            return EditResult::failed (reason::unknownId);

        /*  AND OF THE RIGHT LIST (Phase 9b, namespace draft 18.3): a media cue
            switches in an entry of the set, which every voice carries; a mic
            cue a plugin of the rack channel it plays through, which only that
            channel's track carries. A plugin of the other list is the wrong
            kind of plugin for this cue - `bad-value`, as a second Fx for one
            entry is - and not an unknown one. Both answers are the document's,
            so a replay refuses what the session refused. */
        const auto list = entry.getParent();
        const auto rightList = cue.hasType ("Media")
                                 ? list.hasType ("Plugins")
                                 : cue.hasType ("Channel")
                                     ? list == cue          // an aux switches in its own chain's (§93)
                                     : list.hasType ("Channel")
                                         && list[idProperty].toString() == cue["channel"].toString();

        if (! rightList)
            return EditResult::failed (reason::badValue);

        /*  ONE FX PER ENTRY PER CUE, for createSend's reason: the entry is on
            the voice once, and two children switching it in would be two
            sets of values for one instance. */
        auto inserts = 0;

        for (const auto& child : cue)
        {
            if (! child.hasType ("Fx"))
                continue;

            if (child.getProperty ("plugin").toString().toStdString() == pluginId)
                return EditResult::failed (reason::badValue);

            ++inserts;
        }

        /*  EIGHT ON A MEDIA CUE AT MOST (namespace draft §133, stage 4): a
            voice has that many insert places and no more, and an insert the
            voice has no place for would be on the cue and never heard. */
        if (cue.hasType ("Media") && inserts >= cue::insertPlacesAtMost)
            return EditResult::failed (reason::chainFull);

        return insertObject (cue, endOfSequence, "Fx", id,
                             { { "plugin", pluginId } });
    }

    EditResult ShowDocument::moveFx (const std::string& fxId, int position)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto fx = findById (fxId);

        if (! fx.isValid())
            return EditResult::failed (reason::unknownId);

        auto cue = fx.getParent();

        //  A mic cue's and an aux's chain is their channel's, in the channel's order.
        if (! fx.hasType ("Fx") || ! cue.hasType ("Media"))
            return EditResult::failed (reason::typeMismatch);

        std::vector<int> places;

        for (int i = 0; i < cue.getNumChildren(); ++i)
            if (cue.getChild (i).hasType ("Fx"))
                places.push_back (i);

        if (position < 0 || position >= static_cast<int> (places.size()))
            return EditResult::failed (reason::badValue);

        const auto from = cue.indexOf (fx);
        const auto to = places[static_cast<std::size_t> (position)];

        if (from != to)
            undoable::moveChild (cue, from, to, structuralHistory());

        return EditResult::succeeded (fxId);
    }

    EditResult ShowDocument::removeFx (const std::string& fxId)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto fx = findById (fxId);

        if (! fx.isValid())
            return EditResult::failed (reason::unknownId);

        if (! fx.hasType ("Fx"))
            return EditResult::failed (reason::typeMismatch);

        const auto pluginId = fx.getProperty ("plugin").toString().toStdString();
        const auto ofTheSet = fx.getParent().hasType ("Media");

        const auto gone = remove (fxId);

        if (! gone.ok || ! ofTheSet)
            return gone;

        /*  THE ENTRY GOES WITH ITS LAST INSERT. Only an entry of the set: a
            dangling name, or one that turned out to be a channel's, is left
            for `wfg validate` to say. */
        const auto entry = findById (pluginId);

        if (! entry.isValid() || ! entry.hasType ("Plugin") || ! entry.getParent().hasType ("Plugins"))
            return gone;

        const auto named = [&pluginId] (const juce::ValueTree& at, auto&& recurse) -> bool
        {
            for (const auto& child : at)
                if ((child.hasType ("Fx") && child.getProperty ("plugin").toString().toStdString() == pluginId)
                      || recurse (child, recurse))
                    return true;

            return false;
        };

        if (named (showNode, named))
            return gone;

        if (const auto entryGone = remove (pluginId); ! entryGone.ok)
            return entryGone;

        return gone;
    }

    EditResult ShowDocument::createRange (const std::string& cueId, double in, double out,
                                          const std::string& id, bool toEnd, int loops)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        /*  ONLY A MEDIA CUE OR A VIDEO CUE, because a range is a region of the
            cue's own file (§3.24) and a cue that plays nothing has no file to
            cut up - a movie's since namespace draft 37.5 (WL). The element name
            is asked directly here rather than through the owner word, unlike a
            trigger: `cue` is the answer for every kind. */
        if (cue.getType().toString() != "Media" && cue.getType().toString() != "Video")
            return EditResult::failed (reason::typeMismatch);

        /*  A RANGE THAT ENDS BEFORE IT BEGINS is not a range, and this is the
            one thing about one that can be judged without reading the file.
            Whether `out` is past the end of the media is answered when the cue
            is armed, which is when the file is opened - a show whose media has
            not arrived yet still has to open. */
        if (in < 0.0 || ! (out > in))
            return EditResult::failed (reason::badValue);

        if (! keepingSounds && followsAMovie (cue))
            return EditResult::failed (reason::lockedToMovie);

        const auto first = ! cue.getChildWithName ("Range").isValid();

        auto made = insertObject (cue, endOfSequence, "Range", id,
                                  { { "in", osc::formatDouble (in) },
                                    { "out", osc::formatDouble (out) } });

        //  TO THE END, SAID (§99, AXQ): a row of its own, after the out point that would clear it.
        if (made.ok && toEnd)
            if (const auto ended = setAttribute ("/godot/range/" + made.id + "/toEnd", "true"); ! ended.ok)
                return ended;

        /*  BORN WITH ITS PASSES (namespace draft §175): the cue list's Loop for
            ever and Repeats on a sound with no range, the range and its count
            one step of Undo. */
        if (made.ok && loops >= 0)
            if (const auto counted = setAttribute ("/godot/range/" + made.id + "/loops", std::to_string (loops));
                ! counted.ok)
                return counted;

        if (made.ok)
            keepSoundsAfter (findById (made.id), "in");

        /*  THE FIRST RANGE TAKES THE START OFFSET IN (namespace draft §81, ATZ):
            a cue with ranges plays them, so an offset beside them is a second
            answer the reader refuses - a show saved so would not open. The
            offset goes to nought in the same step; whoever made the range from
            it (the table's +, Set to end) began it there. */
        if (made.ok && first && static_cast<double> (cue.getProperty ("startOffset", 0.0)) > 0.0)
            if (const auto folded = setAttribute ("/godot/cue/" + cueId + "/startOffset", "0"); ! folded.ok)
                return folded;

        return made;
    }

    EditResult ShowDocument::splitRange (const std::string& cueId, double at,
                                         const std::string& id)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (cue.getType().toString() != "Media" && cue.getType().toString() != "Video")
            return EditResult::failed (reason::typeMismatch);

        if (! keepingSounds && followsAMovie (cue))
            return EditResult::failed (reason::lockedToMovie);

        /*  A MILLISECOND, which is the resolution a range is placed at by a
            hand on a bar and the same one the client calls "the same instant".
            Inside this of either edge, there is already a cut here and a
            second one would make a range of no length - so nothing happens,
            and that one rule answers for a cut, for the top of the file and
            for its end alike - `doc::sameInstant`, the edit's too. */

        for (int index = 0; index < cue.getNumChildren(); ++index)
        {
            auto child = cue.getChild (index);

            if (! child.hasType ("Range"))
                continue;

            const auto in = static_cast<double> (child.getProperty ("in"));
            const auto out = static_cast<double> (child.getProperty ("out"));

            if (! (at > in + sameInstant) || ! (at < out - sameInstant))
                continue;

            const auto first = child[idProperty].toString().toStdString();

            /*  THE SECOND HALF GOES DIRECTLY AFTER THE FIRST, because document
                order is playlist order (§3.24): a half appended to the end of
                the list would play after everything else, which is not what
                cutting something in two means.

                It inherits the loop count, so cutting a bed that goes round
                for ever gives two pieces that each go round for ever rather
                than one that stops. That is the reading of "split" a designer
                slicing a loop has; a piece that quietly stopped looping would
                be the gesture changing what the cue does. */
            const auto made = insertObject (cue, index + 1, "Range", id,
                                             { { "in", osc::formatDouble (at) },
                                               { "out", osc::formatDouble (out) } });

            if (! made.ok)
                return made;

            if (const auto loops = static_cast<int> (child.getProperty ("loops", 1)); loops != 1)
                if (const auto kept = setAttribute ("/godot/range/" + made.id + "/loops",
                                                    std::to_string (loops)); ! kept.ok)
                    return kept;

            //  Back and forth as the first half is (audit 2026-12-26, B106).
            if (static_cast<bool> (child.getProperty ("pingPong", false)))
                if (const auto kept = setAttribute ("/godot/range/" + made.id + "/pingPong", "true"); ! kept.ok)
                    return kept;

            //  The end, if the range ran to it, is the second half's now (§99).
            if (static_cast<bool> (child.getProperty ("toEnd", false)))
                if (const auto ended = setAttribute ("/godot/range/" + made.id + "/toEnd", "true"); ! ended.ok)
                    return ended;

            /*  AND THE FIRST HALF STOPS WHERE THE SECOND BEGINS. Written last,
                so that at no point in this edit does the cue hold two ranges
                claiming the same seconds - and, a number, it no longer runs to
                the end. */
            if (const auto shortened = setAttribute ("/godot/range/" + first + "/out",
                                                     osc::formatDouble (at)); ! shortened.ok)
                return shortened;

            return made;
        }

        return EditResult::failed (reason::badValue);
    }

    //==============================================================================
    namespace
    {
        /*  A cue's ranges as an edit of them sees them (namespace draft §81): in
            document order - the playlist's - with the node each is. */
        struct HeldRange
        {
            juce::ValueTree node;
            std::string id;
            double in = 0.0;
            double out = 0.0;
            bool toEnd = false;     // §99: read before any write of the out point clears it
        };

        std::vector<HeldRange> heldRangesOf (const juce::ValueTree& cue)
        {
            std::vector<HeldRange> out;

            for (const auto& child : cue)
                if (child.hasType ("Range"))
                    out.push_back ({ child, child[idProperty].toString().toStdString(),
                                     static_cast<double> (child.getProperty ("in", 0.0)),
                                     static_cast<double> (child.getProperty ("out", 0.0)),
                                     static_cast<bool> (child.getProperty ("toEnd", false)) });

            return out;
        }

        bool playsAFile (const juce::ValueTree& cue)
        {
            return cue.hasType ("Media") || cue.hasType ("Video");
        }

        /*  The identifiers a record carries for the objects a verb made, space-
            separated, in the order it made them; what a replay hands back. */
        std::vector<std::string> idWords (const std::string& text)
        {
            std::vector<std::string> words;
            std::string word;

            for (const auto c : text)
            {
                if (c == ' ')
                {
                    if (! word.empty())
                        words.push_back (std::move (word));

                    word.clear();
                    continue;
                }

                word += c;
            }

            if (! word.empty())
                words.push_back (std::move (word));

            return words;
        }

        bool differs (double now, double was) noexcept
        {
            return std::abs (now - was) >= 1.0e-9;
        }
    }

    EditResult ShowDocument::splitWhole (const std::string& cueId, double at, double length,
                                         std::string& id, std::string& wholeId)
    {
        const auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! playsAFile (cue))
            return EditResult::failed (reason::typeMismatch);

        if (! keepingSounds && followsAMovie (cue))
            return EditResult::failed (reason::lockedToMovie);

        /*  WITH RANGES, the split it always was. */
        if (! heldRangesOf (cue).empty())
        {
            const auto made = splitRange (cueId, at, id);

            if (made.ok)
                id = made.id;

            return made;
        }

        /*  WITHOUT, the whole of what the cue plays - from its offset to the end
            of its material - made one range and cut: two slices, the rest of the
            cue playing on either side of the cut as it did. */
        const auto start = std::max (0.0, static_cast<double> (cue.getProperty ("startOffset", 0.0)));

        if (! (length > start + sameInstant) || ! (at > start + sameInstant) || ! (at < length - sameInstant))
            return EditResult::failed (reason::badValue);

        //  To the end of its material, said so (§99): the second slice keeps it.
        const auto whole = createRange (cueId, start, length, wholeId, true);

        if (! whole.ok)
            return whole;

        wholeId = whole.id;

        const auto made = splitRange (cueId, at, id);

        if (made.ok)
            id = made.id;

        return made;
    }

    EditResult ShowDocument::spanRanges (const std::string& cueId, std::optional<double> start,
                                         std::optional<double> end, std::string& id)
    {
        const auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! playsAFile (cue))
            return EditResult::failed (reason::typeMismatch);

        if (! keepingSounds && followsAMovie (cue))
            return EditResult::failed (reason::lockedToMovie);

        if ((! start && ! end)
              || (start && ! (*start >= 0.0 && std::isfinite (*start)))
              || (end && ! (*end > 0.0 && std::isfinite (*end)))
              || (start && end && ! (*end > *start + sameInstant)))
            return EditResult::failed (reason::badValue);

        const auto held = heldRangesOf (cue);

        /*  NO RANGES: the start is the start offset, and an end makes the first
            range - from the start given, else from the offset, which it takes
            in (createRange folds it). */
        if (held.empty())
        {
            if (! end)
                return setAttribute ("/godot/cue/" + cueId + "/startOffset", osc::formatDouble (*start));

            const auto from = start.value_or (std::max (0.0, static_cast<double> (cue.getProperty ("startOffset", 0.0))));

            if (! (*end > from + sameInstant))
                return EditResult::failed (reason::badValue);

            const auto made = createRange (cueId, from, *end, id);

            if (made.ok)
                id = made.id;

            return made;
        }

        /*  CUT TO THE POINT (ATT): what is kept is what plays after the start
            and before the end; a range with nothing there is taken out. */
        const auto kept = [&start, &end] (const HeldRange& range)
        {
            return (! start || range.out > *start + sameInstant) && (! end || range.in < *end - sameInstant);
        };

        std::vector<HeldRange> left;

        for (const auto& range : held)
            if (kept (range))
                left.push_back (range);

        /*  NOTHING LEFT: with both ends that is a span between the ranges, and
            it becomes the one range; with one, there is nothing to play. */
        if (left.empty() && ! (start && end))
            return EditResult::failed (reason::badValue);

        for (const auto& range : held)
            if (! kept (range))
                if (const auto taken = remove (range.id); ! taken.ok)
                    return taken;

        if (left.empty())
        {
            const auto made = createRange (cueId, *start, *end, id);

            if (made.ok)
                id = made.id;

            return made;
        }

        auto wanted = left;

        for (auto& range : wanted)
        {
            if (start)
                range.in = std::max (range.in, *start);

            if (end)
                range.out = std::min (range.out, *end);
        }

        /*  AND THE POINT REACHED: the earliest in point brought back to a start
            before it, the furthest out point on to an end after it. */
        if (start)
        {
            const auto earliest = std::min_element (wanted.begin(), wanted.end(),
                                                    [] (const HeldRange& a, const HeldRange& b) { return a.in < b.in; });

            if (earliest->in > *start + sameInstant)
                earliest->in = *start;
        }

        if (end)
        {
            const auto furthest = std::max_element (wanted.begin(), wanted.end(),
                                                    [] (const HeldRange& a, const HeldRange& b) { return a.out < b.out; });

            if (furthest->out < *end - sameInstant)
                furthest->out = *end;
        }

        /*  The in point first: it only ever lands before the old out point, and
            the out point then after the new in - a range is never for a moment
            one that ends before it begins. */
        for (std::size_t i = 0; i < wanted.size(); ++i)
        {
            const auto base = "/godot/range/" + wanted[i].id + "/";

            if (differs (wanted[i].in, left[i].in))
                if (const auto written = setAttribute (base + "in", osc::formatDouble (wanted[i].in)); ! written.ok)
                    return written;

            if (differs (wanted[i].out, left[i].out))
                if (const auto written = setAttribute (base + "out", osc::formatDouble (wanted[i].out)); ! written.ok)
                    return written;
        }

        return EditResult::succeeded (cueId);
    }

    EditResult ShowDocument::sliceSpan (const std::string& cueId, double from, double to, int count,
                                        double length, std::string& ids)
    {
        const auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! playsAFile (cue))
            return EditResult::failed (reason::typeMismatch);

        if (! keepingSounds && followsAMovie (cue))
            return EditResult::failed (reason::lockedToMovie);

        /*  A HUNDREDTH OF A SECOND A SLICE AT LEAST, and no more than a show's
            launcher could ever hold: past `maxSlices` the request is a typing
            slip, not a plan. */
        constexpr int maxSlices = 64;
        constexpr double smallestSlice = 0.01;

        if (count < 1 || count > maxSlices || ! (from >= 0.0) || ! std::isfinite (to)
              || ! ((to - from) / count >= smallestSlice))
            return EditResult::failed (reason::badValue);

        const auto step = (to - from) / count;
        const auto given = idWords (ids);
        std::size_t nextGiven = 0;
        std::vector<std::string> drawn;

        const auto takeId = [&given, &nextGiven]
        {
            return nextGiven < given.size() ? given[nextGiven++] : std::string {};
        };

        /*  A CUE WITH NO RANGES first has the whole of what it plays made one,
            from its offset to the end of its material, so the rest of the file
            still plays around the slices rather than the cue shrinking to them. */
        if (heldRangesOf (cue).empty())
        {
            const auto offset = std::max (0.0, static_cast<double> (cue.getProperty ("startOffset", 0.0)));

            if (! (length > offset + sameInstant))
                return EditResult::failed (reason::badValue);

            //  To the end of its material, said so (§99), unless the slices reach past what was given.
            const auto whole = createRange (cueId, offset, std::max (length, to), takeId(),
                                            to <= length + sameInstant);

            if (! whole.ok)
                return whole;

            drawn.push_back (whole.id);
        }

        const auto held = heldRangesOf (cue);

        /*  WHAT THE SLICES PLAY LIKE: the range their first one is cut from. */
        auto loops = 1;
        auto pingPong = false;

        for (const auto& range : held)
            if (const auto middle = from + step * 0.5; range.in <= middle && middle < range.out)
            {
                loops = static_cast<int> (range.node.getProperty ("loops", 1));
                pingPong = static_cast<bool> (range.node.getProperty ("pingPong", false));
                break;
            }

        /*  WHERE THEY GO, decided by the first range the span touches in the
            playlist: after one it cuts back (or cuts in two), in the place of
            one it takes in or cuts the front off. Touching none, they go in file
            order, before the first range that starts after them. */
        juce::ValueTree after, before;
        std::vector<std::string> inside;
        std::vector<HeldRange> holders;

        for (const auto& range : held)
        {
            if (range.out <= from + sameInstant || range.in >= to - sameInstant)
                continue;

            const auto startsInside = range.in >= from - sameInstant;
            const auto endsInside = range.out <= to + sameInstant;

            if (! after.isValid() && ! before.isValid())
                (startsInside ? before : after) = range.node;

            if (startsInside && endsInside)
                inside.push_back (range.id);
            else if (! startsInside && ! endsInside)
                holders.push_back (range);
            else if (! startsInside)
            {
                if (const auto cut = setAttribute ("/godot/range/" + range.id + "/out", osc::formatDouble (from)); ! cut.ok)
                    return cut;
            }
            else if (const auto cut = setAttribute ("/godot/range/" + range.id + "/in", osc::formatDouble (to)); ! cut.ok)
                return cut;
        }

        if (! after.isValid() && ! before.isValid())
            for (const auto& range : held)
                if (range.in >= to - sameInstant)
                {
                    before = range.node;
                    break;
                }

        /*  ONE HOLDING THE WHOLE SPAN keeps its front, and its tail is made
            after the slices with its loops - each, in a playlist that plays a
            part of the file twice. */
        for (const auto& holder : holders)
            if (const auto cut = setAttribute ("/godot/range/" + holder.id + "/out", osc::formatDouble (from)); ! cut.ok)
                return cut;

        auto at = after.isValid() ? cue.indexOf (after) + 1
                : before.isValid() ? cue.indexOf (before)
                                   : endOfSequence;

        const auto place = [this, &cue, &at] (double in, double out, const std::string& id)
        {
            const auto made = insertObject (cue, at, "Range", id,
                                            { { "in", osc::formatDouble (in) }, { "out", osc::formatDouble (out) } });

            if (made.ok && at != endOfSequence)
                ++at;

            return made;
        };

        std::string first;

        for (int k = 0; k < count; ++k)
        {
            const auto in = from + step * k;
            const auto out = k + 1 == count ? to : from + step * (k + 1);
            const auto made = place (in, out, takeId());

            if (! made.ok)
                return made;

            drawn.push_back (made.id);

            if (first.empty())
                first = made.id;

            const auto base = "/godot/range/" + made.id + "/";

            if (loops != 1)
                if (const auto written = setAttribute (base + "loops", std::to_string (loops)); ! written.ok)
                    return written;

            if (pingPong)
                if (const auto written = setAttribute (base + "pingPong", "true"); ! written.ok)
                    return written;
        }

        for (const auto& holder : holders)
        {
            const auto tail = place (to, holder.out, takeId());

            if (! tail.ok)
                return tail;

            drawn.push_back (tail.id);

            const auto base = "/godot/range/" + tail.id + "/";

            if (const auto holderLoops = static_cast<int> (holder.node.getProperty ("loops", 1)); holderLoops != 1)
                if (const auto written = setAttribute (base + "loops", std::to_string (holderLoops)); ! written.ok)
                    return written;

            if (static_cast<bool> (holder.node.getProperty ("pingPong", false)))
                if (const auto written = setAttribute (base + "pingPong", "true"); ! written.ok)
                    return written;

            //  The tail ends where the holder did: at the end, if it ran to it (§99).
            if (holder.toEnd)
                if (const auto written = setAttribute (base + "toEnd", "true"); ! written.ok)
                    return written;
        }

        for (const auto& id : inside)
            if (const auto taken = remove (id); ! taken.ok)
                return taken;

        //  A movie's sounds follow its ranges (37.5, WL); an insert knocks at no door.
        if (cue.hasType ("Video"))
            keepSoundsAfter (cue, "startOffset");

        ids.clear();

        for (const auto& id : drawn)
            ids += (ids.empty() ? "" : " ") + id;

        return EditResult::succeeded (first);
    }

    EditResult ShowDocument::createMarker (const std::string& cueId, double at, const std::string& name,
                                           const std::string& id)
    {
        const auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        /*  A SOUND'S OR A MOVIE'S, as a range is: a point in material a cue
            that plays nothing has not got. */
        if (! playsAFile (cue))
            return EditResult::failed (reason::typeMismatch);

        if (! (at >= 0.0) || ! std::isfinite (at))
            return EditResult::failed (reason::badValue);

        std::vector<std::pair<std::string_view, std::string>> attributes { { "at", osc::formatDouble (at) } };

        if (! name.empty())
            attributes.emplace_back ("name", name);

        return insertObject (cue, endOfSequence, "Marker", id, attributes);
    }


    //==============================================================================
    /*  A SOUND'S EDIT (namespace draft §55). */

    std::vector<Section> ShowDocument::sectionsOf (const juce::ValueTree& cue) const
    {
        std::vector<Section> sections;

        //  A video cue that is not a movie now has no time to cut: any it kept are asleep (BXR).
        if (! cue.isValid() || (cue.hasType ("Video") && ! isMovieCue (cue)))
            return sections;

        for (const auto& child : cue)
        {
            if (! child.hasType ("Section"))
                continue;

            sections.push_back (sectionFromNode (child));
        }

        return sections;
    }

    bool ShowDocument::isMovieCue (const juce::ValueTree& cue) const
    {
        return cue.isValid() && cue.hasType ("Video") && cue["source"].toString() == "movie";
    }

    bool ShowDocument::hasOpenEdit (const juce::ValueTree& cue) const
    {
        return cue.isValid() && (cue.hasType ("Media") || isMovieCue (cue))
            && cue.getChildWithName ("Section").isValid()
            && cue["editSource"].toString().isEmpty();
    }

    bool ShowDocument::isFrozenEdit (const juce::ValueTree& cue) const
    {
        return cue.isValid() && (cue.hasType ("Media") || isMovieCue (cue)) && ! cue["editSource"].toString().isEmpty();
    }

    std::optional<EditResult> ShowDocument::refuseSectionEdit (const juce::ValueTree& cue) const
    {
        if (auto refusal = refuseIfLocked())
            return refusal;

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! cue.hasType ("Media") && ! isMovieCue (cue))
            return EditResult::failed (reason::typeMismatch);

        if (followsAMovie (cue))
            return EditResult::failed (reason::lockedToMovie);

        if (isFrozenEdit (cue))
            return EditResult::failed (reason::frozen);

        return std::nullopt;
    }

    std::string ShowDocument::derivedIdFor (const std::string& joined)
    {
        /*  FNV-1a over the words, the same on every machine, salted until the
            identifier is free: the pattern a sound's copy of a movie's range
            uses, so a replay of the log that made it makes the same one. */
        /*  AND OF THE SHOW ALONE (audit 2026-12-27, document-3). For a day it
            passed over every name it had given before (audit 2026-12-26, B103),
            and a machine that opened the show since had given none: a sound cut,
            cleared and cut again had another first slice on the backup, whose
            show was not the main's from then on. What an Undo brings back beside
            a second of its name is renamed there instead (`settleTwins`). */
        for (std::uint64_t salt = 0; salt < 4096; ++salt)
        {
            std::uint64_t hash = 14695981039346656037ull ^ salt;

            for (const auto c : joined)
            {
                hash ^= static_cast<std::uint8_t> (c);
                hash *= 1099511628211ull;
            }

            /*  Free, not reserved: the door that makes the object reserves it,
                and would refuse one reserved twice. */
            if (const auto candidate = Id::encode (hash); ! registry.isTaken (candidate))
                return candidate;
        }

        return {};
    }

    namespace
    {
        /*  The section and the sound it belongs to; the sound is nothing when
            the identifier is not a section's. */
        std::pair<juce::ValueTree, juce::ValueTree> sectionAndCue (const ShowDocument& document, const std::string& sectionId)
        {
            const auto section = document.findById (sectionId);

            if (! section.isValid() || ! section.hasType ("Section"))
                return { section, {} };

            return { section, section.getParent() };
        }
    }

    EditResult ShowDocument::splitSection (const std::string& cueId, double at, double fileLength,
                                           const std::string& id)
    {
        auto cue = findById (cueId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (at))
            return EditResult::failed (reason::badValue);

        /*  A SPLIT SHIFTS NOTHING: the two halves abut where the one was, so
            the doors write plainly and nothing is carried. */
        const juce::ScopedValueSetter<bool> cutting (carryingSections, true);

        auto sections = sectionsOf (cue);

        if (sections.empty())
        {
            /*  THE WHOLE FILE FIRST, as the one section every edit starts from,
                under an identifier drawn from the cue's - the record carries the
                second half's, and a replay must make the same first half. */
            if (! std::isfinite (fileLength) || ! (fileLength > 0.0))
                return EditResult::failed (reason::badValue);

            /*  THE PLACE JUDGED FIRST (audit 2026-12-26, B16): refused below, at
                the file's top or its end, it left the whole file as a section -
                and a movie that disagreed with the sound locked to it. */
            if (! (at > sameInstant) || ! (at < fileLength - sameInstant))
                return EditResult::failed (reason::badValue);

            const auto wholeId = derivedIdFor (cueId + "/whole");

            if (wholeId.empty())
                return EditResult::failed (reason::unknownId);

            /*  The file as recorded: no fade at either end (55.9, AEA). */
            const auto whole = insertObject (cue, endOfSequence, "Section", wholeId,
                                             { { "in", "0" }, { "out", osc::formatDouble (fileLength) },
                                               { "fadeIn", "0" }, { "fadeOut", "0" } });

            if (! whole.ok)
                return whole;

            sections = sectionsOf (cue);
        }

        const auto place = placeOf (sections, at);

        if (! place.has_value())
            return EditResult::failed (reason::badValue);

        const auto& section = sections[place->index];
        const auto from = sectionStarts (sections)[place->index];

        /*  Inside a millisecond of either end there is already a cut here,
            which answers for a cut, for the top of the file and for its end. */
        if (! (at > from + sameInstant) || ! (at < from + section.length() - sameInstant))
            return EditResult::failed (reason::badValue);

        int childIndex = -1;

        for (int i = 0; i < cue.getNumChildren(); ++i)
            if (cue.getChild (i).hasType ("Section")
                  && cue.getChild (i)[idProperty].toString().toStdString() == section.id)
                childIndex = i;

        if (childIndex < 0)
            return EditResult::failed (reason::unknownId);

        /*  THE SECOND HALF GOES DIRECTLY AFTER THE FIRST, as a range's does,
            with the first half's trim: cutting a quiet piece gives two quiet
            pieces. The new join's two fades are the default, unheard while
            the join is continuous and there for when a move parts them; the
            second half takes the first's fade out, being its end now (55.9). */
        const auto made = insertObject (cue, childIndex + 1, "Section", id,
                                         { { "in", osc::formatDouble (place->fileSecond) },
                                           { "out", osc::formatDouble (section.out) },
                                           { "trim", osc::formatDouble (section.trimDb) },
                                           { "fadeOut", osc::formatDouble (section.fadeOut) },
                                           { "fadeOutCurve", osc::formatDouble (section.fadeOutCurve) } });

        if (! made.ok)
            return made;

        const auto first = "/godot/section/" + section.id + "/";

        for (const auto& [row, value] : { std::pair<std::string, double> { "out", place->fileSecond },
                                          std::pair<std::string, double> { "fadeOut", defaultFade },
                                          std::pair<std::string, double> { "fadeOutCurve", 0.0 } })
            if (const auto written = setAttribute (first + row, osc::formatDouble (value)); ! written.ok)
                return written;

        /*  A MOVIE'S SOUND FOLLOWS (55.5): the cut copied onto it. */
        if (isMovieCue (cue))
            keepSoundsAfter (cue, "startOffset");

        return made;
    }

    EditResult ShowDocument::joinSection (const std::string& sectionId)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        const auto sections = sectionsOf (cue);
        std::size_t k = sections.size();

        for (std::size_t i = 0; i < sections.size(); ++i)
            if (sections[i].id == sectionId)
                k = i;

        if (k + 1 >= sections.size() || ! isJoin (sections, k + 1)
              || ! isContinuousJoin (sections[k], sections[k + 1]))
            return EditResult::failed (reason::badValue);

        /*  One in the file again: the identity on the timeline, so nothing is
            carried. The survivor keeps its trim, its gap and its fade in, and
            takes the other's fade out, its end now (55.9). */
        const juce::ScopedValueSetter<bool> joining (carryingSections, true);
        const auto nextId = sections[k + 1].id;
        const auto base = "/godot/section/" + sectionId + "/";

        for (const auto& [row, value] : { std::pair<std::string, double> { "out", sections[k + 1].out },
                                          std::pair<std::string, double> { "fadeOut", sections[k + 1].fadeOut },
                                          std::pair<std::string, double> { "fadeOutCurve", sections[k + 1].fadeOutCurve } })
            if (const auto widened = setAttribute (base + row, osc::formatDouble (value)); ! widened.ok)
                return widened;

        if (const auto taken = remove (nextId); ! taken.ok)
            return taken;

        if (isMovieCue (cue))
            keepSoundsAfter (cue, "startOffset");

        return EditResult::succeeded (sectionId);
    }

    EditResult ShowDocument::trimSection (const std::string& sectionId, double in, double out)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (in) || ! std::isfinite (out) || in < 0.0 || ! (out > in))
            return EditResult::failed (reason::badValue);

        const auto base = "/godot/section/" + sectionId + "/";

        return carrySectionEdit (cue, [this, base, in, out]
        {
            if (const auto moved = setAttribute (base + "in", osc::formatDouble (in)); ! moved.ok)
                return moved;

            return setAttribute (base + "out", osc::formatDouble (out));
        });
    }

    EditResult ShowDocument::moveSection (const std::string& sectionId, int index)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (index < 0)
            return EditResult::failed (reason::badAddress);

        return carrySectionEdit (cue, [this, section, cue, sectionId, index]
        {
            /*  The place is counted among the sections; the raw index is that
                of the section holding it, which is where a `moveChild` lands
                the child - directly before it moving earlier, directly after it
                moving later, both of which are "that place" once the moved
                section is no longer counted where it was. */
            std::vector<int> raws;

            for (int i = 0; i < cue.getNumChildren(); ++i)
                if (cue.getChild (i).hasType ("Section"))
                    raws.push_back (i);

            if (raws.empty())
                return EditResult::failed (reason::unknownId);

            auto parent = cue;
            const auto from = parent.indexOf (section);
            const auto to = raws[static_cast<std::size_t> (std::min<int> (index, static_cast<int> (raws.size()) - 1))];

            if (from != to)
                undoable::moveChild (parent, from, to, structuralHistory());

            return EditResult::succeeded (sectionId);
        });
    }

    EditResult ShowDocument::removeSection (const std::string& sectionId, bool leaveGap)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        return carrySectionEdit (cue, [this, cue, sectionId, leaveGap]
        {
            /*  THE SECTION AFTER IT keeps the silence that stood before this
                one, and with `leaveGap` this one's time as well, so it stays
                where it was (55.9, AEE). At the end there is nothing after. */
            const auto sections = sectionsOf (cue);
            const auto starts = sectionStarts (sections);

            for (std::size_t k = 0; k + 1 < sections.size(); ++k)
            {
                if (sections[k].id != sectionId)
                    continue;

                const auto before = k == 0 ? 0.0 : starts[k - 1] + sections[k - 1].length();
                const auto until = leaveGap ? starts[k + 1] : starts[k + 1] - sections[k].length();
                const auto gap = std::max (0.0, until - before);

                if (const auto written = setAttribute ("/godot/section/" + sections[k + 1].id + "/gap",
                                                       osc::formatDouble (gap < sameInstant ? 0.0 : gap));
                    ! written.ok)
                    return written;
            }

            return remove (sectionId);
        });
    }

    //==============================================================================
    /*  THE HANDLES (namespace draft §55.9-55.11). */

    namespace
    {
        std::size_t indexOfSection (const std::vector<Section>& sections, const std::string& sectionId)
        {
            for (std::size_t k = 0; k < sections.size(); ++k)
                if (sections[k].id == sectionId)
                    return k;

            return sections.size();
        }
    }

    EditResult ShowDocument::edgeSection (const std::string& sectionId, bool inSide, double seconds)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        const auto sections = sectionsOf (cue);
        const auto k = indexOfSection (sections, sectionId);

        if (k >= sections.size())
            return EditResult::failed (reason::unknownId);

        if (! std::isfinite (seconds) || seconds < 0.0)
            return EditResult::failed (reason::badValue);

        const auto& self = sections[k];
        std::vector<std::pair<std::string, double>> writes;
        const auto row = [] (const Section& s, const char* name) { return "/godot/section/" + s.id + "/" + name; };

        if (inSide)
        {
            const auto delta = seconds - self.in;

            if (! (seconds < self.out - sameInstant))
                return EditResult::failed (reason::badValue);

            if (isJoin (sections, k))
            {
                /*  A ROLL (AEC): the cut between the two moves, the one before
                    longer or shorter by as much, nothing else moving. */
                const auto& before = sections[k - 1];

                if (! (before.out + delta > before.in + sameInstant))
                    return EditResult::failed (reason::badValue);

                writes.push_back ({ row (before, "out"), before.out + delta });
            }
            else
            {
                //  INTO THE SILENCE BEFORE IT, or out of it; never past it.
                const auto gap = (self.gap >= sameInstant ? self.gap : 0.0) + delta;

                if (gap < -sameInstant / 2.0)
                    return EditResult::failed (reason::badValue);

                writes.push_back ({ row (self, "gap"), gap < sameInstant ? 0.0 : gap });
            }

            writes.push_back ({ row (self, "in"), seconds });
        }
        else
        {
            const auto delta = seconds - self.out;

            if (! (seconds > self.in + sameInstant))
                return EditResult::failed (reason::badValue);

            if (k + 1 < sections.size() && isJoin (sections, k + 1))
            {
                const auto& after = sections[k + 1];

                if (after.in + delta < 0.0 || ! (after.in + delta < after.out - sameInstant))
                    return EditResult::failed (reason::badValue);

                writes.push_back ({ row (after, "in"), after.in + delta });
            }
            else if (k + 1 < sections.size())
            {
                const auto& after = sections[k + 1];
                const auto gap = (after.gap >= sameInstant ? after.gap : 0.0) - delta;

                if (gap < -sameInstant / 2.0)
                    return EditResult::failed (reason::badValue);

                writes.push_back ({ row (after, "gap"), gap < sameInstant ? 0.0 : gap });
            }

            writes.push_back ({ row (self, "out"), seconds });
        }

        return carrySectionEdit (cue, [this, writes, sectionId]
        {
            for (const auto& [address, value] : writes)
                if (const auto written = setAttribute (address, osc::formatDouble (value)); ! written.ok)
                    return written;

            return EditResult::succeeded (sectionId);
        });
    }

    EditResult ShowDocument::fadeSection (const std::string& sectionId, bool inSide, double seconds, bool alone)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (seconds) || seconds < 0.0)
            return EditResult::failed (reason::badValue);

        const auto sections = sectionsOf (cue);
        const auto k = indexOfSection (sections, sectionId);

        if (k >= sections.size())
            return EditResult::failed (reason::unknownId);

        /*  ITS PARTNER ACROSS A JOIN moves by as much, keeping any difference
            a Shift drag made (AED); alone, it stays. */
        const auto delta = seconds - (inSide ? sections[k].fadeIn : sections[k].fadeOut);
        const juce::ScopedValueSetter<bool> plain (carryingSections, true);

        if (const auto written = setAttribute ("/godot/section/" + sectionId + (inSide ? "/fadeIn" : "/fadeOut"),
                                               osc::formatDouble (seconds)); ! written.ok)
            return written;

        if (! alone)
        {
            const auto partner = inSide ? (isJoin (sections, k) ? k - 1 : sections.size())
                                        : (isJoin (sections, k + 1) ? k + 1 : sections.size());

            if (partner < sections.size())
            {
                const auto now = inSide ? sections[partner].fadeOut : sections[partner].fadeIn;

                if (const auto moved = setAttribute ("/godot/section/" + sections[partner].id
                                                       + (inSide ? "/fadeOut" : "/fadeIn"),
                                                     osc::formatDouble (std::max (0.0, now + delta)));
                    ! moved.ok)
                    return moved;
            }
        }

        if (const auto held = holdFades (cue); ! held.ok)
            return held;

        return EditResult::succeeded (sectionId);
    }

    EditResult ShowDocument::curveSection (const std::string& sectionId, bool inSide, double curve, bool alone)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (curve) || curve < -1.0 || curve > 1.0)
            return EditResult::failed (reason::badValue);

        const auto sections = sectionsOf (cue);
        const auto k = indexOfSection (sections, sectionId);

        if (k >= sections.size())
            return EditResult::failed (reason::unknownId);

        const auto delta = curve - (inSide ? sections[k].fadeInCurve : sections[k].fadeOutCurve);
        const juce::ScopedValueSetter<bool> plain (carryingSections, true);

        if (const auto written = setAttribute ("/godot/section/" + sectionId + (inSide ? "/fadeInCurve" : "/fadeOutCurve"),
                                               osc::formatDouble (curve)); ! written.ok)
            return written;

        if (! alone)
        {
            const auto partner = inSide ? (isJoin (sections, k) ? k - 1 : sections.size())
                                        : (isJoin (sections, k + 1) ? k + 1 : sections.size());

            if (partner < sections.size())
            {
                const auto now = inSide ? sections[partner].fadeOutCurve : sections[partner].fadeInCurve;

                if (const auto moved = setAttribute ("/godot/section/" + sections[partner].id
                                                       + (inSide ? "/fadeOutCurve" : "/fadeInCurve"),
                                                     osc::formatDouble (std::clamp (now + delta, -1.0, 1.0)));
                    ! moved.ok)
                    return moved;
            }
        }

        return EditResult::succeeded (sectionId);
    }

    EditResult ShowDocument::placeSection (const std::string& sectionId, double seconds)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (seconds))
            return EditResult::failed (reason::badValue);

        const auto sections = sectionsOf (cue);
        const auto k = indexOfSection (sections, sectionId);

        if (k >= sections.size())
            return EditResult::failed (reason::unknownId);

        /*  BETWEEN ITS NEIGHBOURS: from where the one before ends - the cue's
            start for the first - to where the next begins, less its own length;
            the last may go on as far as it likes. */
        const auto starts = sectionStarts (sections);
        const auto length = sections[k].length();
        const auto before = k == 0 ? 0.0 : starts[k - 1] + sections[k - 1].length();
        const auto hasNext = k + 1 < sections.size();
        const auto after = hasNext ? starts[k + 1] : 0.0;

        if (seconds < before - sameInstant / 2.0 || (hasNext && seconds + length > after + sameInstant / 2.0))
            return EditResult::failed (reason::badValue);

        /*  A SLIVER OF SILENCE UNDER A MILLISECOND IS NONE: the section meets
            its neighbour, and the two make a join. */
        auto start = std::max (before, seconds);

        if (hasNext)
            start = std::min (start, after - length);

        if (start - before < sameInstant)
            start = before;
        else if (hasNext && after - (start + length) < sameInstant)
            start = after - length;

        std::vector<std::pair<std::string, double>> writes { { "/godot/section/" + sectionId + "/gap", start - before } };

        if (hasNext)
            writes.push_back ({ "/godot/section/" + sections[k + 1].id + "/gap", std::max (0.0, after - (start + length)) });

        return carrySectionEdit (cue, [this, writes, sectionId]
        {
            for (const auto& [address, value] : writes)
                if (const auto written = setAttribute (address, osc::formatDouble (value < sameInstant ? 0.0 : value)); ! written.ok)
                    return written;

            return EditResult::succeeded (sectionId);
        });
    }

    EditResult ShowDocument::slideSection (const std::string& sectionId, double seconds)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (seconds))
            return EditResult::failed (reason::badValue);

        const auto sections = sectionsOf (cue);
        const auto k = indexOfSection (sections, sectionId);

        if (k >= sections.size())
            return EditResult::failed (reason::unknownId);

        const auto& slid = sections[k];
        const auto starts = sectionStarts (sections);
        const auto before = k == 0 ? 0.0 : starts[k - 1] + sections[k - 1].length();

        /*  THE WHOLE PIECE, covered head and all: where it begins in the file
            and on the timeline, and how long it is. Never more covered than
            there is file before its in - an edge moved since may have left less. */
        const auto covered = std::clamp (std::isfinite (slid.under) ? slid.under : 0.0, 0.0, std::max (0.0, slid.in));
        const auto wholeIn = slid.in - covered;
        const auto wholeLength = slid.out - wholeIn;
        const auto wholeStart = starts[k] - covered + seconds;

        //  Beneath the one before as far as it went - a hundredth of it, at least, still heard.
        constexpr double leastHeard = 0.01;
        auto under = std::clamp (before - wholeStart, 0.0, std::max (0.0, wholeLength - leastHeard));
        auto gap = under > 0.0 ? 0.0 : wholeStart - before;

        /*  UNDER A MILLISECOND IS NONE, either way: the section meets the one
            before, and the two make a join. */
        if (under < sameInstant)
            under = 0.0;

        if (gap < sameInstant)
            gap = 0.0;

        const auto base = "/godot/section/" + sectionId + "/";
        const std::vector<std::pair<std::string, double>> writes {
            { base + "in", wholeIn + under }, { base + "under", under }, { base + "gap", gap } };

        return carrySectionEdit (cue, [this, writes, sectionId]
        {
            for (const auto& [address, value] : writes)
                if (const auto written = setAttribute (address, osc::formatDouble (value)); ! written.ok)
                    return written;

            return EditResult::succeeded (sectionId);
        });
    }

    EditResult ShowDocument::setSectionGap (const std::string& sectionId, double gap)
    {
        const auto [section, cue] = sectionAndCue (*this, sectionId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (gap) || gap < 0.0)
            return EditResult::failed (reason::badValue);

        const auto address = "/godot/section/" + sectionId + "/gap";
        const auto value = gap < sameInstant ? 0.0 : gap;

        return carrySectionEdit (cue, [this, address, value] { return setAttribute (address, osc::formatDouble (value)); });
    }

    EditResult ShowDocument::splitSpan (const std::string& cueId, double from, double to, double fileLength,
                                        std::string& firstId, std::string& secondId)
    {
        auto cue = findById (cueId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (from) || ! std::isfinite (to))
            return EditResult::failed (reason::badValue);

        if (from > to)
            std::swap (from, to);

        /*  WHICH ENDS CUT, asked of the edit as it stands - with no sections,
            of the whole file the first split will make - before anything is
            written, so a refusal leaves the show as it was. */
        auto sections = sectionsOf (cue);

        if (sections.empty())
        {
            if (! std::isfinite (fileLength) || ! (fileLength > 0.0))
                return EditResult::failed (reason::badValue);

            Section whole;
            whole.out = fileLength;
            sections.push_back (whole);
        }

        const auto starts = sectionStarts (sections);

        const auto cuts = [&sections, &starts] (double at)
        {
            const auto place = placeOf (sections, at);
            return place.has_value() && at > starts[place->index] + sameInstant
                && at < starts[place->index] + sections[place->index].length() - sameInstant;
        };

        const auto cutFrom = cuts (from);
        const auto cutTo = to > from + sameInstant && cuts (to);

        if (! cutFrom && ! cutTo)
        {
            firstId.clear();
            secondId.clear();
            return EditResult::failed (reason::badValue);
        }

        if (cutFrom)
        {
            const auto made = splitSection (cueId, from, fileLength, firstId);

            if (! made.ok)
                return made;

            firstId = made.id;
        }
        else
        {
            firstId.clear();
        }

        if (cutTo)
        {
            const auto made = splitSection (cueId, to, fileLength, secondId);

            if (! made.ok)
                return made;

            secondId = made.id;
        }
        else
        {
            secondId.clear();
        }

        return EditResult::succeeded (cutFrom ? firstId : secondId);
    }

    EditResult ShowDocument::deleteSpan (const std::string& cueId, double from, double to, bool ripple,
                                         double fileLength, std::string& firstId, std::string& secondId)
    {
        auto cue = findById (cueId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        if (! std::isfinite (from) || ! std::isfinite (to))
            return EditResult::failed (reason::badValue);

        if (from > to)
            std::swap (from, to);

        if (! (to > from + sameInstant))
            return EditResult::failed (reason::badValue);

        /*  ASKED FIRST, of the edit as it stands: a selection over all of it
            would leave nothing - and no sections is the whole file again, the
            opposite of what was asked; without ripple, one over silence alone
            has nothing to take. */
        {
            auto sections = sectionsOf (cue);

            if (sections.empty())
            {
                if (! std::isfinite (fileLength) || ! (fileLength > 0.0))
                    return EditResult::failed (reason::badValue);

                Section whole;
                whole.out = fileLength;
                sections.push_back (whole);
            }

            const auto starts = sectionStarts (sections);
            auto material = false;
            auto everything = true;

            for (std::size_t k = 0; k < sections.size(); ++k)
            {
                const auto a = starts[k];
                const auto b = starts[k] + sections[k].length();

                material = material || (std::min (b, to) > std::max (a, from) + sameInstant);
                everything = everything && a >= from - sameInstant && b <= to + sameInstant;
            }

            if (everything)
                return EditResult::failed (reason::badValue);

            if (! material && ! ripple)
                return EditResult::failed (reason::badValue);
        }

        /*  THE TWO ENDS CUT FIRST - the identity on the timeline - then the
            material between taken out, carried as one edit. */
        std::string madeFirst = firstId, madeSecond = secondId;

        if (const auto cut = splitSpan (cueId, from, to, fileLength, madeFirst, madeSecond);
            ! cut.ok && cut.reason != reason::badValue)
            return cut;

        firstId = madeFirst;
        secondId = madeSecond;

        return carrySectionEdit (cue, [this, cue, cueId, from, to, ripple]
        {
            const auto sections = sectionsOf (cue);
            const auto starts = sectionStarts (sections);

            std::vector<std::string> inside;
            std::size_t next = sections.size();
            auto before = 0.0;

            for (std::size_t k = 0; k < sections.size(); ++k)
            {
                const auto a = starts[k];
                const auto b = starts[k] + sections[k].length();

                if (a >= from - sameInstant && b <= to + sameInstant)
                    inside.push_back (sections[k].id);
                else if (b <= from + sameInstant)
                    before = b;
                else if (next == sections.size() && a >= to - sameInstant)
                    next = k;
            }

            /*  THE FIRST SECTION AFTER keeps its place, or moves earlier by the
                selection's length with ripple (AEE): its gap says so. */
            if (next < sections.size())
            {
                const auto target = ripple ? starts[next] - (to - from) : starts[next];
                const auto gap = std::max (0.0, target - before);

                if (const auto written = setAttribute ("/godot/section/" + sections[next].id + "/gap",
                                                       osc::formatDouble (gap < sameInstant ? 0.0 : gap));
                    ! written.ok)
                    return written;
            }

            for (const auto& id : inside)
                if (const auto taken = remove (id); ! taken.ok)
                    return taken;

            return EditResult::succeeded (cueId);
        });
    }

    EditResult ShowDocument::clearSections (const std::string& cueId)
    {
        auto cue = findById (cueId);

        if (auto refusal = refuseSectionEdit (cue))
            return *refusal;

        const auto sections = sectionsOf (cue);

        if (sections.empty())
            return EditResult::failed (reason::badValue);

        return carrySectionEdit (cue, [this, sections, cueId]
        {
            for (const auto& section : sections)
                if (const auto taken = remove (section.id); ! taken.ok)
                    return taken;

            return EditResult::succeeded (cueId);
        });
    }

    EditResult ShowDocument::carrySectionEdit (juce::ValueTree cue, const std::function<EditResult()>& write)
    {
        const auto before = sectionsOf (cue);
        const juce::ScopedValueSetter<bool> carrying (carryingSections, true);

        const auto written = write();

        if (! written.ok)
            return written;

        /*  THE MAP FROM THE OLD TIMELINE TO THE NEW; with the last section gone
            the cue plays its whole file again, so the new timeline is the
            file's own. */
        const auto after = sectionsOf (cue);
        const auto runs = after.empty() ? timeMapToFile (before) : timeMap (before, after);

        if (const auto carried = carryThrough (cue, runs); ! carried.ok)
            return carried;

        /*  A MOVIE'S SOUNDS KEEP THEIR OWN LANES on the one timeline (55.5):
            carried through the same map. Their ranges and offset are the
            movie's, copied again by the writes above. */
        if (isMovieCue (cue))
            for (const auto& sound : soundsLockedTo (cue))
            {
                if (const auto lanes = carryLanes (sound, runs); ! lanes.ok)
                    return lanes;

                if (const auto markers = carryMarkers (sound, runs); ! markers.ok)
                    return markers;
            }

        /*  AND THE FADES HELD to the material as it now stands: a section
            moved to the front of the file has nothing before it, a shortened
            one has less room, a gap closed makes a free fade a centred one. */
        if (const auto held = holdFades (cue); ! held.ok)
            return held;

        /*  AND THE SOUND'S SECTIONS MADE THE MOVIE'S AGAIN (55.5): a move is a
            `moveChild` that knocks at no door, so it is asked for here. */
        if (isMovieCue (cue))
            keepSoundsAfter (cue, "startOffset");

        return written;
    }

    EditResult ShowDocument::holdFades (const juce::ValueTree& cue)
    {
        const auto sections = sectionsOf (cue);
        const auto held = clampFades (sections);
        const juce::ScopedValueSetter<bool> plain (carryingSections, true);

        for (std::size_t i = 0; i < sections.size(); ++i)
        {
            const auto base = "/godot/section/" + sections[i].id + "/";

            if (std::abs (held[i].fadeIn - sections[i].fadeIn) >= 1.0e-6)
                if (const auto clamped = setAttribute (base + "fadeIn", osc::formatDouble (held[i].fadeIn)); ! clamped.ok)
                    return clamped;

            if (std::abs (held[i].fadeOut - sections[i].fadeOut) >= 1.0e-6)
                if (const auto clamped = setAttribute (base + "fadeOut", osc::formatDouble (held[i].fadeOut)); ! clamped.ok)
                    return clamped;
        }

        return EditResult::succeeded (cue[idProperty].toString().toStdString());
    }

    EditResult ShowDocument::carryLanes (juce::ValueTree cue, const std::vector<TimeRun>& runs)
    {
        const auto cueId = cue[idProperty].toString().toStdString();
        const auto base = "/godot/cue/" + cueId + "/";

        /*  THE LEVEL LANE, every EQ and dynamics lane (153), and every send's. */
        if (const auto text = cue["levelLane"].toString().toStdString(); ! text.empty())
            if (const auto moved = carryLaneText (text, runs); moved != text)
                if (const auto written = setAttribute (base + "levelLane", moved); ! written.ok)
                    return written;

        for (const auto& lane : cue::paramLanes)
        {
            const auto row = cue::paramLaneRow (lane.row);
            const auto text = cue[juce::Identifier (row)].toString().toStdString();

            if (text.empty())
                continue;

            if (const auto moved = carryLaneText (text, runs); moved != text)
                if (const auto written = setAttribute (base + row, moved); ! written.ok)
                    return written;
        }

        for (const auto& child : cue)
        {
            if (! child.hasType ("Send"))
                continue;

            //  Its level lane and its pan lane (namespace draft 152), on one clock.
            for (const char* row : { "levelLane", "panLane" })
            {
                const auto text = child[row].toString().toStdString();

                if (text.empty())
                    continue;

                if (const auto moved = carryLaneText (text, runs); moved != text)
                    if (const auto written = setAttribute ("/godot/send/" + child[idProperty].toString().toStdString()
                                                             + "/" + row, moved); ! written.ok)
                        return written;
            }
        }

        return EditResult::succeeded (cueId);
    }

    EditResult ShowDocument::carryThrough (juce::ValueTree cue, const std::vector<TimeRun>& runs)
    {
        const auto cueId = cue[idProperty].toString().toStdString();
        const auto base = "/godot/cue/" + cueId + "/";

        if (const auto lanes = carryLanes (cue, runs); ! lanes.ok)
            return lanes;

        /*  THE RANGES: each point on its own; one left ending before it begins
            is taken out. Written in the order that never leaves a range for a
            moment ending before it begins: the in point first when it draws
            away from the old out point, the out point first otherwise. */
        std::vector<CarriedRange> ranges;
        std::vector<bool> ranToEnd;

        for (const auto& child : cue)
            if (child.hasType ("Range"))
            {
                ranges.push_back ({ child[idProperty].toString().toStdString(),
                                    static_cast<double> (child.getProperty ("in", 0.0)),
                                    static_cast<double> (child.getProperty ("out", 0.0)), false });
                ranToEnd.push_back (static_cast<bool> (child.getProperty (rangeToEnd, false)));
            }

        const auto moved = carryRanges (ranges, runs);

        for (std::size_t i = 0; i < moved.size(); ++i)
        {
            const auto& range = moved[i];
            const auto rangeBase = "/godot/range/" + range.id + "/";

            if (range.removed)
            {
                if (const auto taken = remove (range.id); ! taken.ok)
                    return taken;

                continue;
            }

            const auto inText = osc::formatDouble (range.in);
            const auto outText = osc::formatDouble (range.out);
            const auto inFirst = range.in < ranges[i].out;

            if (const auto first = setAttribute (rangeBase + (inFirst ? "in" : "out"), inFirst ? inText : outText); ! first.ok)
                return first;

            if (const auto second = setAttribute (rangeBase + (inFirst ? "out" : "in"), inFirst ? outText : inText); ! second.ok)
                return second;

            /*  TO THE END STILL (§99): the end of the edited timeline is the end,
                however long the edit made it; the out point carried is its length
                as the map put it, for a reader that does not know the row. */
            if (ranToEnd[i])
                if (const auto ended = setAttribute (rangeBase + "toEnd", "true"); ! ended.ok)
                    return ended;
        }

        /*  THE START OFFSET; nought stays nought. */
        if (const auto offset = static_cast<double> (cue.getProperty ("startOffset", 0.0)); offset > 0.0)
            if (const auto carriedOffset = carryStartOffset (offset, runs); std::abs (carriedOffset - offset) >= sameInstant)
                if (const auto written = setAttribute (base + "startOffset", osc::formatDouble (carriedOffset)); ! written.ok)
                    return written;

        return carryMarkers (cue, runs);
    }

    EditResult ShowDocument::carryMarkers (const juce::ValueTree& cue, const std::vector<TimeRun>& runs)
    {
        /*  ITS MARKERS (namespace draft §81, AUA): with their material, or to
            the cut where it went - a point somebody marked is kept when what it
            marked is gone, where an undo would look for it. */
        std::vector<std::pair<std::string, double>> markers;

        for (const auto& child : cue)
            if (child.hasType ("Marker"))
                markers.emplace_back (child[idProperty].toString().toStdString(),
                                      static_cast<double> (child.getProperty ("at", 0.0)));

        for (const auto& [id, at] : markers)
            if (const auto carriedAt = carryMarker (at, runs); std::abs (carriedAt - at) >= 1.0e-9)
                if (const auto written = setAttribute ("/godot/marker/" + id + "/at", osc::formatDouble (carriedAt)); ! written.ok)
                    return written;

        return EditResult::succeeded (cue[idProperty].toString().toStdString());
    }

    EditResult ShowDocument::freezeEdit (const std::string& cueId, const std::string& source, const std::string& bounce,
                                         const std::string& sound, const std::string& soundSource,
                                         const std::string& soundBounce)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! cue.hasType ("Media") && ! isMovieCue (cue))
            return EditResult::failed (reason::typeMismatch);

        if (followsAMovie (cue))
            return EditResult::failed (reason::lockedToMovie);

        /*  Only an open edit freezes, and only onto the file it was made from:
            a record that names another file is a log edited by hand. */
        if (sectionsOf (cue).empty() || isFrozenEdit (cue) || source.empty() || bounce.empty()
              || cue["file"].toString().toStdString() != source)
            return EditResult::failed (reason::badValue);

        /*  THE PAIR (55.5, ADW): a movie's locked sound, whose sections are the
            movie's copied, is frozen in the same record onto a bounce of its own -
            named here, with the file it was made from. A record that leaves it
            out, or names another sound, is a log edited by hand. */
        juce::ValueTree follower;

        if (isMovieCue (cue))
        {
            for (const auto& candidate : soundsLockedTo (cue))
                if (! follower.isValid() && ! sectionsOf (candidate).empty())
                    follower = candidate;

            if (follower.isValid() != ! sound.empty())
                return EditResult::failed (reason::badValue);

            if (follower.isValid()
                  && (follower[idProperty].toString().toStdString() != sound
                        || follower["file"].toString().toStdString() != soundSource
                        || soundSource.empty() || soundBounce.empty() || isFrozenEdit (follower)))
                return EditResult::failed (reason::badValue);
        }
        else if (! sound.empty())
        {
            return EditResult::failed (reason::badValue);
        }

        const auto base = "/godot/cue/" + cueId + "/";

        if (const auto kept = setAttribute (base + "editSource", source); ! kept.ok)
            return kept;

        if (const auto swapped = setAttribute (base + "file", bounce); ! swapped.ok)
            return swapped;

        if (follower.isValid())
        {
            const auto soundBase = "/godot/cue/" + sound + "/";

            if (const auto kept = setAttribute (soundBase + "editSource", soundSource); ! kept.ok)
                return kept;

            if (const auto swapped = setAttribute (soundBase + "file", soundBounce); ! swapped.ok)
                return swapped;
        }

        return EditResult::succeeded (cueId);
    }

    EditResult ShowDocument::unfreezeEdit (const std::string& cueId)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! cue.hasType ("Media") && ! isMovieCue (cue))
            return EditResult::failed (reason::typeMismatch);

        if (followsAMovie (cue))
            return EditResult::failed (reason::lockedToMovie);

        if (! isFrozenEdit (cue))
            return EditResult::failed (reason::badValue);

        const auto back = [this] (const juce::ValueTree& frozen)
        {
            const auto base = "/godot/cue/" + frozen[idProperty].toString().toStdString() + "/";
            const auto source = frozen["editSource"].toString().toStdString();

            if (const auto swapped = setAttribute (base + "file", source); ! swapped.ok)
                return swapped;

            return setAttribute (base + "editSource", "");
        };

        if (const auto swapped = back (cue); ! swapped.ok)
            return swapped;

        /*  AND THE PAIR'S OTHER HALF (55.5, ADW). */
        if (isMovieCue (cue))
            for (const auto& sound : soundsLockedTo (cue))
                if (isFrozenEdit (sound))
                    if (const auto swapped = back (sound); ! swapped.ok)
                        return swapped;

        return EditResult::succeeded (cueId);
    }

    EditResult ShowDocument::shiftSections (const std::string& cueId, double delta)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! std::isfinite (delta))
            return EditResult::failed (reason::badValue);

        const juce::ScopedValueSetter<bool> plain (carryingSections, true);

        for (const auto& section : sectionsOf (cue))
        {
            const auto base = "/godot/section/" + section.id + "/";
            const auto in = osc::formatDouble (std::max (0.0, section.in + delta));
            const auto out = osc::formatDouble (std::max (0.0, section.out + delta));

            //  Moving back, the in point first draws away from the out; moving on, the out first.
            const auto inFirst = delta <= 0.0;

            if (const auto first = setAttribute (base + (inFirst ? "in" : "out"), inFirst ? in : out); ! first.ok)
                return first;

            if (const auto second = setAttribute (base + (inFirst ? "out" : "in"), inFirst ? out : in); ! second.ok)
                return second;
        }

        if (isMovieCue (cue))
            keepSoundsAfter (cue, "startOffset");

        return EditResult::succeeded (cueId);
    }

    EditResult ShowDocument::createTrigger (const std::string& cueId, const std::string& kind,
                                            const std::string& id, const Attributes& attributes)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        /*  ON ANY CUE, which is what §3.7 says: "a cue or a group carries a
            trigger list". So the question asked is whether the parent IS a cue,
            through the owner word the parameter table already answers it with -
            not whether its element name is one of a list. That list has grown
            twice since Phase 1 and both times something was forgotten. */
        if (ownerForElement (cue.getType().toString().toStdString()) != "cue")
            return EditResult::failed (reason::typeMismatch);

        //  And a sound crossing a level (namespace draft §168, BRF), on any cue: off a bank it is said, not refused (BRG).
        if (kind != "osc" && kind != "midi" && kind != "clock" && kind != "key" && kind != "deck"
              && kind != cue::triggerKind::sound)
            return EditResult::failed (reason::badValue);

        /*  BORN WITH ITS SETTINGS (namespace draft §74), as a cue is: a key
            trigger made with its key is one step. The kind has its own
            argument; a key is refused here as the door refuses it. */
        std::vector<std::pair<std::string_view, std::string>> born { { "kind", kind } };

        for (const auto& [attributeName, text] : attributes)
        {
            if (attributeName == "kind" || attributeName == "id")
                return EditResult::failed (reason::badValue);

            if (attributeName == "key" && ! isLegalKey (text))
                return EditResult::failed (reason::badValue);

            born.emplace_back (attributeName, text);
        }

        return insertObject (cue, endOfSequence, "Trigger", id, born);
    }

    EditResult ShowDocument::createRole (const std::string& groupId, const std::string& role,
                                         const std::string& id)
    {
        auto group = findById (groupId);

        if (! group.isValid())
            return EditResult::failed (reason::unknownId);

        /*  Only a group has members to run before or after. A header on a media
            cue would be a statement about an order that does not exist. */
        if (group.getType().toString() != "Group")
            return EditResult::failed (reason::typeMismatch);

        const auto element = role == "header" ? "Header"
                           : role == "footer" ? "Footer"
                                              : "";

        if (*element == '\0')
            return EditResult::failed (reason::typeMismatch);

        /*  ASKING TWICE ANSWERS WITH THE FIRST. A group has at most one of
            each, so a second is not a thing to refuse OR to create - the caller
            wanted the group's footer and there it is. It also makes the command
            idempotent, which is what a replay needs from anything that can
            arrive more than once. */
        if (const auto existing = group.getChildWithName (element); existing.isValid())
            return EditResult::succeeded (existing[idProperty].toString().toStdString());

        /*  AT THE END, whatever it is. Where a header sits among the members is
            not what makes it a header - the element is - and it HAS no member
            position to ask for: `order` does not name it, which is the whole
            reason `document/Sequence.h` exists. So it asks for none, and
            `endOfSequence` lands it after the last child, where `createRole`
            has always put it. */
        return insertObject (group, endOfSequence, element, id, {});
    }

    EditResult ShowDocument::createPersistent (const std::string& listId, const std::string& id)
    {
        auto list = findById (listId);

        if (! list.isValid())
            return EditResult::failed (reason::unknownId);

        if (list.getType().toString() != "List")
            return EditResult::failed (reason::typeMismatch);

        /*  One per list, and the second ask is the first's answer - the same
            idempotence `createRole` has, for the same replay reason. */
        if (const auto existing = list.getChildWithName ("Persistent"); existing.isValid())
            return EditResult::succeeded (existing[idProperty].toString().toStdString());

        /*  At the end and with no member position, for the reason the header
            above gives: `order` does not name the section either. */
        return insertObject (list, endOfSequence, "Persistent", id, {});
    }

    EditResult ShowDocument::createPort (const std::string& name, const std::string& id)
    {
        /*  `<MidiPorts>` is one of the containers `ensureContainers` makes, so
            it is here whether the show was opened or just made - which is why
            this create needs none of `createRackChannel`'s on-demand lines. */
        return insertObject (showNode.getChildWithName ("MidiPorts"),
                             endOfSequence, "Port", id, { { "name", name } });
    }

    EditResult ShowDocument::createMount (const std::string& prefix,
                                          const std::string& namespaceFile,
                                          const std::string& id)
    {
        auto mounts = showNode.getChildWithName ("Mounts");

        /*  AN EMPTY NAMESPACE IS NOT AN ATTRIBUTE, it is the absence of one.

            A device somebody typed an address into has no description file,
            and since 2026-09-22 that is the ordinary case rather than a
            degenerate one (PRD 3.22): the show says where the box is, and the
            cues say what to write. Writing namespace="" would put a value in
            the file that the canonical writer drops again anyway, since it
            equals the row's default - so it is left out here, where the reason
            is visible, rather than in the writer, where it would look like a
            coincidence. */
        std::vector<std::pair<std::string_view, std::string>> attributes {
            { "prefix", prefix } };

        if (! namespaceFile.empty())
            attributes.push_back ({ "namespace", namespaceFile });

        return insertObject (mounts, endOfSequence, "Mount", id, attributes);
    }

    //==============================================================================
    bool ShowDocument::dcaChainReaches (const std::string& start, const std::string& self) const
    {
        const auto dcas = showNode.getChildWithName ("Dcas");

        if (! dcas.isValid())
            return false;

        const juce::Identifier parentProperty { "dca" };
        auto current = start;

        for (int steps = 0; steps <= dcas.getNumChildren() && ! current.empty(); ++steps)
        {
            if (current == self)
                return true;

            const auto node = dcas.getChildWithProperty (idProperty, juce::String (current));

            if (! node.isValid())
                return false;

            current = node[parentProperty].toString().toStdString();
        }

        return false;
    }

    int ShowDocument::stripsForProfile (std::string_view profile)
    {
        /*  WHAT A FRESH SURFACE OF EACH KIND IS MADE WITH, and nothing more:
            strips are objects, so a pad controller with nine pads loses seven
            with `object.delete`. A Mackie and a D700 are made as their master
            section, eight faders on one port, and gain each extension with
            `surface.extend`, which brings its eight strips (namespace draft
            §172, BTB, BTE): a D700 desk or a D700-Rack, two banks of eight on
            two port pairs (docs/D700_CONTROL_GUIDE.md 1.1), is the master and
            one extension. A pad controller is most often sixteen; a virtual
            panel starts where a Mackie unit does. A Stream Deck has none
            (namespace draft §95): its keys are a cart's and the show's, and a
            strip on it would take a sampler bank's place from the faders that
            play it. */
        if (profile == "virtual")    return 8;
        if (profile == "mcu")        return 8;
        if (profile == "d700")       return 8;
        if (profile == "midiPads")   return 16;
        if (profile == "streamDeck") return 0;
        return -1;
    }

    EditResult ShowDocument::createSurface (const std::string& profile, const std::string& name,
                                            const std::string& id,
                                            const std::vector<std::string>& stripIds,
                                            std::vector<std::string>& madeStrips)
    {
        madeStrips.clear();

        const auto count = stripsForProfile (profile);

        if (count < 0)
            return EditResult::failed (reason::badValue);

        /*  EVERY SUPPLIED IDENTIFIER IS ASKED ABOUT BEFORE ANYTHING IS MADE.
            A surface is one command and several objects, and a replay hands
            back the identifiers the live session drew; one of them malformed
            or already taken would otherwise leave a surface with half its
            strips - a document the refusal had changed. So the whole list is
            checked first, duplicates within it included, and a refusal leaves
            nothing behind. More identifiers than the profile makes is the
            same refusal: the record describes a different surface. */
        if (stripIds.size() > static_cast<std::size_t> (count))
            return EditResult::failed (reason::unknownId);

        for (std::size_t i = 0; i < stripIds.size(); ++i)
        {
            if (! Id::isValid (stripIds[i]) || registry.isTaken (stripIds[i]) || stripIds[i] == id)
                return EditResult::failed (reason::unknownId);

            for (std::size_t j = 0; j < i; ++j)
                if (stripIds[j] == stripIds[i])
                    return EditResult::failed (reason::unknownId);
        }

        std::vector<std::pair<std::string_view, std::string>> attributes {
            { "profile", profile } };

        if (! name.empty())
            attributes.push_back ({ "name", name });

        auto made = insertObject (showNode.getChildWithName ("Surfaces"), endOfSequence,
                                  "Surface", id, attributes);

        if (! made.ok)
            return made;

        auto surface = findById (made.id);

        for (int i = 0; i < count; ++i)
        {
            const auto wanted = static_cast<std::size_t> (i) < stripIds.size()
                                  ? stripIds[static_cast<std::size_t> (i)]
                                  : std::string {};

            const auto strip = insertObject (surface, endOfSequence, "Strip", wanted, {});

            /*  Cannot fail once the identifiers above passed and the surface
                exists - but a create that could fail must say so rather than
                answer with a surface short of strips. */
            if (! strip.ok)
                return strip;

            madeStrips.push_back (strip.id);
        }

        return made;
    }

    EditResult ShowDocument::createStrip (const std::string& surfaceId, const std::string& id)
    {
        auto surface = findById (surfaceId);

        if (! surface.isValid())
            return EditResult::failed (reason::unknownId);

        if (surface.getType().toString() != "Surface")
            return EditResult::failed (reason::typeMismatch);

        //  A Stream Deck has no strips (§95): its keys are not faders.
        if (surface[juce::Identifier ("profile")].toString() == "streamDeck")
            return EditResult::failed (reason::typeMismatch);

        return insertObject (surface, endOfSequence, "Strip", id, {});
    }

    EditResult ShowDocument::extendSurface (const std::string& surfaceId, const std::string& port,
                                            const std::vector<std::string>& stripIds,
                                            std::vector<std::string>& madeStrips)
    {
        madeStrips.clear();

        if (auto refusal = refuseIfLocked())
            return *refusal;

        auto surface = findById (surfaceId);

        if (! surface.isValid())
            return EditResult::failed (reason::unknownId);

        if (! surface.hasType ("Surface"))
            return EditResult::failed (reason::typeMismatch);

        /*  A MACKIE AND A D700 HAVE EXTENSIONS, eight faders a port; a pad
            controller is one box on one port, and the rest have none. */
        const auto profile = surface["profile"].toString();

        if (profile != "mcu" && profile != "d700")
            return EditResult::failed (reason::typeMismatch);

        std::vector<std::string> lines;

        {
            std::istringstream words (surface["ports"].toString().toStdString());

            for (std::string word; words >> word;)
                lines.push_back (word);
        }

        //  No port anywhere is the master's line still waiting for its port.
        if (lines.empty())
            lines.push_back (std::string (wfg::surface::unsetPort));

        if (! port.empty())
        {
            const auto named = findById (port);

            if (! named.isValid())
                return EditResult::failed (reason::unknownId);

            if (! named.hasType ("Port"))
                return EditResult::failed (reason::typeMismatch);

            //  One cable, one unit: a port already a line of this surface is not a second.
            if (std::find (lines.begin(), lines.end(), port) != lines.end())
                return EditResult::failed (reason::badValue);
        }

        lines.push_back (port.empty() ? std::string (wfg::surface::unsetPort) : port);

        const auto wanted = static_cast<int> (lines.size()) * 8;
        const auto count = std::max (0, wanted - surface.getNumChildren());

        //  Every identifier asked about before anything is written, as `createSurface` does.
        if (stripIds.size() > static_cast<std::size_t> (count))
            return EditResult::failed (reason::unknownId);

        for (std::size_t i = 0; i < stripIds.size(); ++i)
        {
            if (! Id::isValid (stripIds[i]) || registry.isTaken (stripIds[i]))
                return EditResult::failed (reason::unknownId);

            for (std::size_t j = 0; j < i; ++j)
                if (stripIds[j] == stripIds[i])
                    return EditResult::failed (reason::unknownId);
        }

        std::string line;

        for (const auto& each : lines)
            line += (line.empty() ? "" : " ") + each;

        const auto written = setAttribute ("/godot/surface/" + surfaceId + "/ports", line);

        if (! written.ok)
            return written;

        for (int i = 0; i < count; ++i)
        {
            const auto given = static_cast<std::size_t> (i) < stripIds.size()
                                 ? stripIds[static_cast<std::size_t> (i)]
                                 : std::string {};

            const auto strip = insertObject (surface, endOfSequence, "Strip", given, {});

            if (! strip.ok)
                return strip;

            madeStrips.push_back (strip.id);
        }

        return EditResult::succeeded (surfaceId);
    }

    EditResult ShowDocument::createDca (const std::string& name, const std::string& id)
    {
        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! name.empty())
            attributes.push_back ({ "name", name });

        return insertObject (showNode.getChildWithName ("Dcas"), endOfSequence, "Dca", id,
                             attributes);
    }

    juce::ValueTree ShowDocument::videoContainer (std::string_view element, bool make)
    {
        auto container = showNode.getChildWithName (juce::Identifier (juce::String (std::string (element))));

        if (! container.isValid() && make)
        {
            /*  AT A FIXED PLACE - the canvases after the DCAs, the outputs
                after the canvases, the inputs after the outputs - whichever was
                asked for first, so the canonical bytes of a show do not depend
                on the order two creates happened in, and a show that has no
                picture gains no line.
                Outside the history, as the named inputs' container is: it
                carries nothing, and the object that made it is the step Undo
                takes back. */
            int at = 0;

            for (int i = 0; i < showNode.getNumChildren(); ++i)
            {
                const auto type = showNode.getChild (i).getType().toString();

                if (type == "Dcas" || (element != "Canvases" && type == "Canvases")
                      || ((element == "VideoInputs" || element == "VideoInserts") && type == "VideoOutputs")
                      || (element == "VideoInserts" && type == "VideoInputs"))
                    at = i + 1;
            }

            container = juce::ValueTree (juce::Identifier (juce::String (std::string (element))));
            showNode.addChild (container, at, nullptr);
        }

        return container;
    }

    EditResult ShowDocument::createSerial (const std::string& name, const std::string& id)
    {
        /*  ASKED HERE AS WELL AS AT THE DOOR, for createCanvas's reason: a
            locked show must not gain an empty container from a refusal. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        /*  AT THE END OF THE SHOW, made by the first port and outside the
            history as the video containers are: every container the schema
            declares before it is either always there or inserted before it
            by its own first create, so the canonical order holds.

            BEFORE <Sync> since namespace draft §59 (AHE): the timecode
            settings are the one container always after it. Appended, a show
            that made its first port wrote one that `wfg validate` passed and
            the canonical golden did not. */
        auto container = showNode.getChildWithName ("SerialPorts");
        if (! container.isValid())
        {
            container = juce::ValueTree ("SerialPorts");
            showNode.addChild (container, showNode.indexOf (showNode.getChildWithName ("Sync")), nullptr);
        }

        std::vector<std::pair<std::string_view, std::string>> attributes;
        if (! name.empty())
            attributes.push_back ({ "name", name });

        return insertObject (container, endOfSequence, "Serial", id, attributes);
    }

    EditResult ShowDocument::createBinding (const std::string& cueId, const std::string& id,
                                            const Attributes& attributes)
    {
        /*  ASKED HERE AS WELL AS AT THE DOOR, as a canvas's is: the collection
            is made on demand before the door is reached, and a locked show
            must not gain an empty one from a refusal. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        /*  A BINDING OF A CUE NAMES ONE (namespace draft §74, AQY): any kind,
            a group included - its run is what arms the binding. */
        if (! cueId.empty())
        {
            const auto cue = findById (cueId);

            if (! cue.isValid())
                return EditResult::failed (reason::unknownId);

            if (ownerForElement (cue.getType().toString().toStdString()) != "cue")
                return EditResult::failed (reason::typeMismatch);
        }

        /*  BORN WITH ITS SETTINGS, refused as a cue's are and before anything
            is made: the cue has its own argument, and a row nobody could write
            later is no setting to be born with. */
        const auto* element = Schema::instance().element ("Binding");
        std::vector<std::pair<std::string_view, std::string>> born;

        if (! cueId.empty())
            born.emplace_back ("cue", cueId);

        for (const auto& [attributeName, text] : attributes)
        {
            if (attributeName == "cue" || attributeName == "id")
                return EditResult::failed (reason::badValue);

            if (attributeName == "address" && ! isLegalBindingAddress (text))
                return EditResult::failed (reason::badValue);

            if (element != nullptr)
                if (const auto* attribute = element->attribute (attributeName);
                    attribute != nullptr
                      && (attribute->access() == Access::read || attribute->persist() == Persist::none))
                    return EditResult::failed (reason::readOnly);

            born.emplace_back (attributeName, text);
        }

        /*  AT THE END OF THE SHOW, BEFORE <Sync>, made by the first binding and
            outside the history as the serial ports' collection is. */
        auto container = showNode.getChildWithName ("Bindings");

        if (! container.isValid())
        {
            container = juce::ValueTree ("Bindings");
            showNode.addChild (container, showNode.indexOf (showNode.getChildWithName ("Sync")), nullptr);
        }

        return insertObject (container, endOfSequence, "Binding", id, born);
    }

    EditResult ShowDocument::createCanvas (const std::string& name, const std::string& id)
    {
        /*  ASKED HERE AS WELL AS AT THE DOOR, for createPlugin's reason: the
            container is made on demand before the door is reached, and a
            locked show must not gain an empty one from a refusal. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! name.empty())
            attributes.push_back ({ "name", name });

        return insertObject (videoContainer ("Canvases", true), endOfSequence, "Canvas", id,
                             attributes);
    }

    EditResult ShowDocument::createVideoOutput (const std::string& name, const std::string& canvasId,
                                                const std::string& id)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        /*  A CANVAS NAMED IS A CANVAS THAT EXISTS: an output made pointing at
            nothing would be the `refers` warning a moment after it was made.
            Empty is allowed, and shows black. */
        if (! canvasId.empty())
        {
            const auto canvas = findById (canvasId);

            if (! canvas.isValid())
                return EditResult::failed (reason::unknownId);

            if (! canvas.hasType ("Canvas"))
                return EditResult::failed (reason::typeMismatch);
        }

        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! name.empty())
            attributes.push_back ({ "name", name });

        if (! canvasId.empty())
            attributes.push_back ({ "canvas", canvasId });

        return insertObject (videoContainer ("VideoOutputs", true), endOfSequence, "VideoOutput", id,
                             attributes);
    }

    EditResult ShowDocument::createVideoInput (const std::string& name, const std::string& kind,
                                               const std::string& sender, const std::string& id)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        //  The kinds, and nothing else: a word nobody can send under is no
        //  input. A device on this machine - a card's input, a camera - is one
        //  too (§71 APM, §72 APR).
        if (! kind.empty() && kind != "ndi" && kind != "spout" && kind != "syphon" && kind != "device")
            return EditResult::failed (reason::badValue);

        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! name.empty())
            attributes.push_back ({ "name", name });

        if (! kind.empty())
            attributes.push_back ({ "kind", kind });

        if (! sender.empty())
            attributes.push_back ({ "sender", sender });

        return insertObject (videoContainer ("VideoInputs", true), endOfSequence, "VideoInput", id, attributes);
    }

    EditResult ShowDocument::createVideoInsert (const std::string& name, const std::string& kind,
                                                const std::string& sendName, const std::string& returnSender,
                                                const std::string& id)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        if (! kind.empty() && kind != "ndi" && kind != "spout" && kind != "syphon")
            return EditResult::failed (reason::badValue);

        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! name.empty())
            attributes.push_back ({ "name", name });

        if (! kind.empty())
            attributes.push_back ({ "kind", kind });

        if (! sendName.empty())
            attributes.push_back ({ "sendName", sendName });

        if (! returnSender.empty())
            attributes.push_back ({ "returnSender", returnSender });

        return insertObject (videoContainer ("VideoInserts", true), endOfSequence, "VideoInsert", id, attributes);
    }

    EditResult ShowDocument::createZone (const std::string& outputId, const std::string& canvasId,
                                         const std::string& id)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto output = findById (outputId);

        if (! output.isValid())
            return EditResult::failed (reason::unknownId);

        if (! output.hasType ("VideoOutput"))
            return EditResult::failed (reason::typeMismatch);

        if (! canvasId.empty())
        {
            const auto canvas = findById (canvasId);

            if (! canvas.isValid())
                return EditResult::failed (reason::unknownId);

            if (! canvas.hasType ("Canvas"))
                return EditResult::failed (reason::typeMismatch);
        }

        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! canvasId.empty())
            attributes.push_back ({ "canvas", canvasId });

        return insertObject (output, endOfSequence, "Zone", id, attributes);
    }

    EditResult ShowDocument::createMessage (const std::string& cueId, const std::string& address,
                                            const std::string& value, const std::string& id)
    {
        auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! cue.hasType ("Osc"))
            return EditResult::failed (reason::typeMismatch);

        /*  THE FIRST MESSAGE IS THE CUE'S OWN, so a cue with no address has no
            first message for another to follow - and a run that sent the
            second with no first would be a cue nobody could read top down. */
        if (cue[juce::Identifier ("address")].toString().isEmpty())
            return EditResult::failed (reason::badValue);

        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! address.empty())
            attributes.push_back ({ "address", address });

        if (! value.empty())
            attributes.push_back ({ "value", value });

        return insertObject (cue, endOfSequence, "Message", id, attributes);
    }

    EditResult ShowDocument::createCurve (const std::string& parentId, int arg, const std::string& id)
    {
        auto parent = findById (parentId);

        if (! parent.isValid())
            return EditResult::failed (reason::unknownId);

        if (! parent.hasType ("Osc") && ! parent.hasType ("Message"))
            return EditResult::failed (reason::typeMismatch);

        /*  A VALUE THE MESSAGE HAS, AND A NUMBER: a curve moves a number
            between two others, and a word has nowhere in between to be. */
        const auto values = osc::valuesFromAtoms (parent[juce::Identifier ("value")].toString().toStdString());

        if (! values.has_value() || arg < 0 || static_cast<std::size_t> (arg) >= values->size()
              || ! (*values)[static_cast<std::size_t> (arg)].isNumber())
            return EditResult::failed (reason::badValue);

        //  ONE CURVE TO A VALUE: two would be two hands on one number.
        for (const auto& child : parent)
            if (child.hasType ("Curve") && static_cast<int> (child[juce::Identifier ("arg")]) == arg)
                return EditResult::failed (reason::badValue);

        /*  THE PUCK'S MOVEMENT, GUESSED (namespace draft 45, YS, O.11): a
            message of three numbers is a position, its first, second and third
            the puck's three pushes; else an address ending in X, Y or Z names
            its push. Y and Z inverted - the puck's own y points at the hand and
            its z down, spatcore's default profile - at two units a second.
            Anything else moves with nothing until somebody picks. */
        std::vector<std::pair<std::string_view, std::string>> attributes { { "arg", std::to_string (arg) } };

        const auto allNumbers = std::all_of (values->begin(), values->end(),
                                             [] (const osc::Value& value) { return value.isNumber(); });
        const auto address = parent[juce::Identifier ("address")].toString().toStdString();
        const auto last = address.empty() ? '\0' : static_cast<char> (std::tolower (static_cast<unsigned char> (address.back())));
        auto push = -1;

        if (values->size() == 3 && allNumbers)
            push = arg;
        else if (last == 'x' || last == 'y' || last == 'z')
            push = last - 'x';

        if (push >= 0 && push < 3)
        {
            attributes.emplace_back ("axis", push == 0 ? "tx" : push == 1 ? "ty" : "tz");
            attributes.emplace_back ("speed", "2");

            if (push > 0)
                attributes.emplace_back ("invert", "true");
        }

        return insertObject (parent, endOfSequence, "Curve", id, attributes);
    }

    EditResult ShowDocument::promoteMessage (const std::string& messageId)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto message = findById (messageId);

        if (! message.isValid())
            return EditResult::failed (reason::unknownId);

        const auto cue = message.getParent();

        if (! message.hasType ("Message") || ! cue.hasType ("Osc"))
            return EditResult::failed (reason::typeMismatch);

        const auto cueId = cue[idProperty].toString().toStdString();
        const auto base = "/godot/cue/" + cueId + "/";

        /*  THE CUE'S OWN CURVES GO WITH ITS OWN MESSAGE (namespace draft 45):
            they moved values of an address the cue no longer sends. */
        std::vector<std::string> ownCurves, comingCurves;

        for (const auto& child : cue)
            if (child.hasType ("Curve"))
                ownCurves.push_back (child[idProperty].toString().toStdString());

        for (const auto& child : message)
            if (child.hasType ("Curve"))
                comingCurves.push_back (child[idProperty].toString().toStdString());

        for (const auto& curveId : ownCurves)
            if (const auto edit = remove (curveId); ! edit.ok)
                return edit;

        /*  THE MESSAGE'S WORDS BECOME THE CUE'S, through the cue's own door so
            the schema reads them as it reads any write, and the message goes -
            all inside the command's one transaction - its curves coming to the
            cue first, to ride the cue's own message now. */
        for (const auto* row : { "address", "value" })
        {
            const juce::Identifier name { row };
            const auto edit = setAttribute (base + row, message[name].toString().toStdString());

            if (! edit.ok)
                return edit;
        }

        for (const auto& curveId : comingCurves)
            if (const auto edit = move (curveId, cueId, endOfSequence); ! edit.ok)
                return edit;

        const auto removed = remove (messageId);

        if (! removed.ok)
            return removed;

        return EditResult::succeeded (cueId);
    }

    EditResult ShowDocument::createPlugin (const std::string& name, const std::string& identifier,
                                          const std::string& format, const std::string& path,
                                          const std::string& id)
    {
        /*  ASKED HERE AS WELL AS AT THE DOOR, for createRackChannel's reason:
            the container below is made on demand before the door is reached,
            and a locked show must not gain an empty one from a refusal. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        /*  THE SHOW'S THREE WORDS FOR A FORMAT, and nothing else (2026-09-26):
            the schema allows `VST3 | AU | LV2`, and JUCE calls an AU
            `AudioUnit` - a client passing the scan's own name through would
            write a show that no longer validates. The known list publishes
            the show's words; this is the door that holds them to it. */
        if (! format.empty() && format != "VST3" && format != "AU" && format != "LV2")
            return EditResult::failed (reason::badValue);

        auto audio = showNode.getChildWithName ("Audio");

        if (! audio.isValid())
            return EditResult::failed (reason::unknownId);

        auto plugins = audio.getChildWithName ("Plugins");

        if (! plugins.isValid())
        {
            /*  AT A FIXED PLACE - after the last bus and the named inputs,
                before the rack - whichever container was asked for first, so
                the canonical bytes of a show do not depend on the order two
                creates happened in. The rack appends itself at the end; a bus
                made afterwards lands among the buses through its own create. */
            int at = 0;

            for (int i = 0; i < audio.getNumChildren(); ++i)
                if (audio.getChild (i).hasType ("Bus") || audio.getChild (i).hasType ("Inputs"))
                    at = i + 1;

            /*  A CUE'S CHAIN IS ITS OWN from the first plugin of a show made
                now (namespace draft §133, stage 4); a show written before is
                marked as it is read (CanonicalXml). */
            plugins = juce::ValueTree ("Plugins");
            plugins.setProperty ("chains", "own", nullptr);
            audio.addChild (plugins, at, nullptr);
        }

        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! name.empty())
            attributes.push_back ({ "name", name });

        attributes.push_back ({ "identifier", identifier });

        if (! format.empty())
            attributes.push_back ({ "format", format });

        if (! path.empty())
            attributes.push_back ({ "path", path });

        return insertObject (plugins, endOfSequence, "Plugin", id, attributes);
    }

    EditResult ShowDocument::createChannelPlugin (const std::string& channelId, const std::string& name,
                                                  const std::string& identifier, const std::string& format,
                                                  const std::string& path, const std::string& id)
    {
        if (! format.empty() && format != "VST3" && format != "AU" && format != "LV2")
            return EditResult::failed (reason::badValue);

        auto channel = findById (channelId);

        if (! channel.isValid() || ! channel.hasType ("Channel"))
            return EditResult::failed (reason::unknownId);

        std::vector<std::pair<std::string_view, std::string>> attributes;

        if (! name.empty())
            attributes.push_back ({ "name", name });

        attributes.push_back ({ "identifier", identifier });

        if (! format.empty())
            attributes.push_back ({ "format", format });

        if (! path.empty())
            attributes.push_back ({ "path", path });

        return insertObject (channel, endOfSequence, "Plugin", id, attributes);
    }

    EditResult ShowDocument::createCuePlugin (const std::string& cueId, const std::string& name,
                                              const std::string& identifier, const std::string& format,
                                              const std::string& path, std::string& madePlugin,
                                              const std::string& pluginId, const std::string& fxId)
    {
        const auto cue = findById (cueId);

        if (! cue.isValid())
            return EditResult::failed (reason::unknownId);

        if (! isSoundingCue (cue))
            return EditResult::failed (reason::typeMismatch);

        //  Asked before anything is written, so a refusal leaves no entry behind.
        const auto channelId = cue.hasType ("Channel") ? cueId : cue["channel"].toString().toStdString();

        if (cue.hasType ("Mic") && channelId.empty())
            return EditResult::failed (reason::badValue);

        //  And a media cue with its eight inserts takes no ninth (namespace draft 133, stage 4).
        if (cue.hasType ("Media"))
        {
            auto inserts = 0;

            for (const auto& child : cue)
                if (child.hasType ("Fx"))
                    ++inserts;

            if (inserts >= cue::insertPlacesAtMost)
                return EditResult::failed (reason::chainFull);
        }

        const auto entry = cue.hasType ("Media")
                             ? createPlugin (name, identifier, format, path, pluginId)
                             : createChannelPlugin (channelId, name, identifier, format, path, pluginId);

        if (! entry.ok)
            return entry;

        madePlugin = entry.id;
        return createFx (cueId, entry.id, fxId);
    }

    //==============================================================================
    void ShowDocument::collectIds (const juce::ValueTree& node, std::vector<std::string>& out) const
    {
        if (node.hasProperty (idProperty))
            out.push_back (node[idProperty].toString().toStdString());

        for (const auto& child : node)
            collectIds (child, out);
    }

    EditResult ShowDocument::remove (const std::string& id)
    {
        /*  First, before the identifier is looked up. A locked show refuses
            the corrected command as well, so of the two things that could be
            wrong with a delete on a locked show the lock is the one worth
            reading first. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        auto node = findById (id);

        if (! node.isValid())
            return EditResult::failed (reason::unknownId);

        auto parent = node.getParent();

        if (! parent.isValid())
            return EditResult::failed (reason::unknownId);

        /*  NEVER THE SHOW'S LAST CUE LIST (the author, 2026-10-18: "There can't
            be less than one cuelist"; namespace draft §85): GO acts on one. A
            cart may always go; so may a cue list beside another. */
        if (node.hasType ("List") && ! cue::isCart (node))
        {
            auto showLists = 0;

            for (const auto& sibling : parent)
                if (sibling.hasType ("List") && ! cue::isCart (sibling))
                    ++showLists;

            if (showLists <= 1)
                return EditResult::failed (reason::lastList);
        }

        /*  A RANGE OF A SOUND LOCKED TO ITS MOVIE is the movie's to take away
            (namespace draft 37.5, WL). */
        if (node.hasType ("Range") && ! keepingSounds && followsAMovie (parent))
            return EditResult::failed (reason::lockedToMovie);

        /*  A SECTION TAKEN OUT carries what sat on it (namespace draft §55,
            ADO): the one implementation, whichever verb asked. */
        if (node.hasType ("Section") && ! carryingSections)
            return removeSection (id);

        /*  AN OUTPUT OR AN INPUT GOES BY ITS OWN DOOR, whichever verb asked
            (proofread 2026-12-02; OutputLayout.h: "one door, one rule"). Taken
            out here it left every route, send and direct out that named it -
            each a run that fails bad-route at GO, silent on every output and
            not only the one deleted - and the outputs after it unpacked.
            `object.delete` is the delete the agent's guide names, so it must
            be `bus.delete` for a bus. The door takes the node out itself. */
        if (node.hasType ("Bus"))
            return removeBus (id);

        if (node.hasType ("Input"))
            return removeInput (id);

        /*  Every identifier under it comes back, not just its own — deleting a
            group deletes its cues, and leaving their identifiers reserved would
            slowly poison the registry over a long editing session. */
        std::vector<std::string> released;
        collectIds (node, released);

        /*  AN AUX TAKES THE SENDS INTO IT WITH IT (namespace draft §93), in
            this same transaction, as an output takes its routes and sends: a
            send naming nothing would be a strip in the mixer that feeds
            nowhere. Its own sends go with it as its children. */
        if (node.hasType ("Channel"))
        {
            std::vector<juce::ValueTree> orphans;

            const auto visit = [&] (const juce::ValueTree& at, auto&& recurse) -> void
            {
                for (const auto& child : at)
                {
                    if (child.hasType ("Send") && child["bus"].toString().toStdString() == id
                          && ! child.isAChildOf (node))
                        orphans.push_back (child);

                    recurse (child, recurse);
                }
            };

            visit (showNode, visit);

            for (auto& orphan : orphans)
            {
                collectIds (orphan, released);
                undoable::removeChild (orphan.getParent(), orphan, structuralHistory());
            }
        }

        /*  If the list this cue belongs to is parked on it, work out where the
            standby goes BEFORE the cue disappears - afterwards there is no
            sequence left to ask.

            It advances to the next remaining sibling rather than clearing
            (author, 2026-09-06): during tech, deleting the cue you are parked
            on should leave you parked on the next one. Done inside the applied
            command rather than as a second event, so a replay reproduces it for
            free and the log does not need a repair record nobody sent. */
        /*  DEEPER THAN A LIST'S TOP LEVEL, since PR 3.4. The pointer can stand
            inside a manual sequence group, so the list that is parked on this
            cue may be several levels above it - and asking only the immediate
            parent would have left a standby pointing at a cue that had gone.

            Where it goes is the next remaining SIBLING, which is the same
            answer one level down as it was at the top: during tech, deleting
            the cue you are parked on should leave you parked on the next one.
            When it was the last member of a group, that is empty and the
            walk below falls back to the group's own successor - which is where
            `next` would have taken the pointer anyway.

            Worked out BEFORE the cue disappears, because afterwards there is no
            sequence left to ask, and done inside the applied command so a
            replay reproduces it with no repair record in the log. */
        std::string repairList, repairStandby;

        const auto list = listContaining (parent);
        const auto standby = list.isValid()
                               ? list[standbyProperty].toString().toStdString()
                               : std::string {};

        /*  PARKED ON IT, OR ON SOMETHING INSIDE IT - and the second is the half
            that was missing.

            PR 3.4 widened the LOOKUP (a list several levels above the cue) and
            left the MATCH asking only whether the deleted node WAS the standby.
            Deleting a group the pointer was standing inside therefore released
            the pointer's cue and left the list still naming it, which is the
            invariant broken by the very route the widening was for.

            It does not heal: `standby.next` finds nothing on the path, answers
            with the identifier it was given, and the write-back is then refused
            because that cue is no longer in the list - so the pointer is frozen.
            GO is worse. The standby is not empty, so it passes the early return;
            the advance fails and its result is discarded; and firing a cue that
            does not exist does nothing. The operator's GO key goes quietly dead
            until somebody thinks to move standby by hand.

            `released` is already every identifier under the node, collected
            above because they all go back to the registry - so asking whether
            the pointer is one of them is the same question in one test, and
            cannot come apart from the release the way a second walk could. */
        const auto parked = ! standby.empty()
                              && std::find (released.begin(), released.end(), standby)
                                   != released.end();

        if (parked)
        {
            repairList = list[idProperty].toString().toStdString();

            /*  WHERE THE POINTER GOES IS MEASURED FROM THE NODE BEING DELETED,
                not from the cue it was on: the cue may be three levels inside
                the thing that is disappearing, and its own siblings are going
                with it. What survives is whatever follows the deleted node,
                which is where `next` would have carried the pointer once the
                subtree was gone. */
            repairStandby = siblingAfter (parent, id);

            if (repairStandby.empty())
                repairStandby = cue::nextStandby (list, id);

            /*  `nextStandby` answers with the identifier it was given when
                there is nowhere to go, and that one is about to stop existing.
                It can also answer with something else inside the doomed
                subtree, so the whole released set is the test rather than just
                the node's own identifier. */
            if (std::find (released.begin(), released.end(), repairStandby) != released.end())
                repairStandby.clear();

            /*  NOR ONE THE POINTER MAY NOT STAND ON (audit 2026-12-26, known and
                left open until then): with the next cue switched off the write
                below was refused, the pointer went on naming the cue that had
                gone, and GO, next and previous did nothing until somebody
                clicked a cue. The next one it may, else the one before, as an
                Undo's repair looks for it (A11). */
            if (! repairStandby.empty() && ! isLegalStandbyFor (list, repairStandby))
            {
                repairStandby.clear();

                for (const auto& watch : watchStandbys (showNode))
                    if (watch.list == repairList)
                        for (const auto& candidate : watch.fallbacks)
                            if (repairStandby.empty() && isLegalStandbyFor (list, candidate)
                                  && std::find (released.begin(), released.end(), candidate) == released.end())
                                repairStandby = candidate;
            }
        }

        /*  THE HISTORY IS THE SECOND ARGUMENT TO THIS OVERLOAD, not the third:
            `removeChild (const ValueTree&, UndoManager*)`. The action it makes
            holds a ref-counted handle on the whole subtree, which is what lets
            an undo put the cues back with the identifiers they had - and is why
            the registry has to be told afterwards rather than the document. */
        undoable::removeChild (parent, node, structuralHistory());

        for (const auto& released_id : released)
            registry.release (released_id);

        if (! repairList.empty())
            setAttribute ("/godot/list/" + repairList + "/standby", repairStandby);

        /*  A MOVIE'S RANGE OR SECTION GONE, and its sounds' with it. */
        if ((node.hasType ("Range") || node.hasType ("Section")) && parent.hasType ("Video"))
            keepSoundsAfter (parent, "startOffset");

        /*  A POOL'S MEMBER DELETED (namespace draft §168, BRB): a pool left
            with one is dissolved, with none deleted, in this same step. */
        notePoolLeft (parent, node);

        return EditResult::succeeded (id);
    }

    EditResult ShowDocument::move (const std::string& id, const std::string& newParentId, int newIndex)
    {
        /*  First, for the reason `remove` gives. A reorder is an edit to the
            show like any other - the order of the rows IS the show - so a
            locked show refuses it, and the standby repair below, which writes
            a state row, is never reached. */
        if (auto refusal = refuseIfLocked())
            return *refusal;

        auto node = findById (id);

        if (! node.isValid())
            return EditResult::failed (reason::unknownId);

        auto newParent = findById (newParentId);

        if (! newParent.isValid())
            return EditResult::failed (reason::unknownId);

        if (newIndex < 0)
            return EditResult::failed (reason::badAddress);

        if (const auto* refused = moveRefused (node, newParent))
            return EditResult::failed (refused);

        auto oldParent = node.getParent();

        /*  A SECTION MOVED is moved among its cue's sections and carries what
            sat on the timeline (namespace draft §55, ADO); into another cue it
            goes nowhere, since its points are seconds of this cue's file. */
        if (node.hasType ("Section") && ! carryingSections)
        {
            if (newParent != oldParent)
                return EditResult::failed (reason::badAddress);

            return moveSection (id, newIndex);
        }

        /*  A RANGE MOVED OUT OF OR INTO A SOUND LOCKED TO ITS MOVIE is the
            movie's to move (namespace draft 37.5, WL). */
        if (node.hasType ("Range") && ! keepingSounds && (followsAMovie (oldParent) || followsAMovie (newParent)))
            return EditResult::failed (reason::lockedToMovie);

        /*  A move WITHIN one list's top level is a reorder, and a reorder never
            moves the standby: it still names the same cue, which is still a
            top-level child, and PRD §3.5 is explicit that the pointer does not
            follow the shape of the list around.

            A move OUT of that top level is different. The cue is no longer
            somewhere the standby is allowed to point - into a group, or into
            another list entirely - so the list it left is cleared rather than
            advanced. Advancing would be guessing that the operator meant to
            stay where they were; clearing says plainly that what they were
            parked on has gone somewhere else. */
        /*  WIDENED TWICE, AND THE TEST IS ALWAYS THE SAME ONE: does the pointer
            still have anywhere to be. PR 3.4 took it from "leaving a list's top
            level" to "leaving the manual path"; 2026-09-16 took it to "leaving
            the places the pointer may stand", which is now any enabled cue the
            list holds at any depth.

            Moving a cue from one of those places to another leaves the pointer
            alone - it stores an identifier, and §3.5 is explicit that it does
            not follow the shape of the list around. What clears it is the cue
            landing somewhere the pointer is not allowed to be: in a header, in a
            footer, in a persistent section, or in another list.

            The test below asks `cue::mayStandOn` rather than listing those four,
            which is why the line itself has come through both widenings
            unedited: whatever the rule becomes, it asks the rule. */
        const auto vacated = listContaining (oldParent);

        const auto wasParkedOnIt = vacated.isValid()
                                     && vacated[standbyProperty].toString().toStdString() == id;

        const auto vacatedList = wasParkedOnIt
                                   ? vacated[idProperty].toString().toStdString()
                                   : std::string {};

        /*  BOTH LIMBS TAKE THE HISTORY, or an undo of a cross-parent move would
            put the cue back without taking it out of where it went.

            A within-parent move is one action, which JUCE coalesces with the
            next move of the same parent on its own - so it is the transaction
            rule above, and not this line, that keeps two ▲ presses from
            collapsing into one step. A cross-parent move is two actions in one
            transaction, undone in reverse.

            AND BOTH LIMBS READ `newIndex` AS A MEMBER POSITION, translated
            through the one rule in `document/Sequence.h`. A raw child index is
            a number no client has ever been able to see; this is the number
            they all send.

            THE SAME TRANSLATION SERVES BOTH, which is worth the paragraph it
            takes, because the two JUCE calls underneath want different things
            and it is not obvious that one answer satisfies them.

            `addChild (child, index)` INSERTS: the child lands at `index` and
            everything from there on shifts along. `rawIndexForPosition` answers
            the raw index of the member holding that position, so the newcomer
            takes its place and pushes it down - which is what an insert at a
            position means. The cross-parent limb has also taken the child out
            of its old parent by then, and the new parent never held it, so the
            children it walks are the ones that will be there.

            `moveChild (from, to)` does NOT insert: JUCE takes the child out and
            puts it back so that it ENDS UP at index `to` in a list of the same
            length (juce_ArrayBase.h, moveInternal - a memmove either way, then
            the element written at `to`). The answer is the same all the same,
            and here is why. Moving EARLIER, to a member at raw index m below
            the child: m is below the removal point, so nothing before it
            shifts, and the child lands exactly where that member was - in front
            of it. Moving LATER, to a member at raw index m above the child:
            taking the child out drops that member to m-1, so ending up at m
            puts the child directly after it - and after the member that holds
            position p is where position p is, once the child itself is no
            longer counted below it. Both give the member the caller asked for.

            THE CLAMP IS STILL HERE for the move, and only for the move: a
            position past the end answers `getNumChildren()`, which is a legal
            insertion point but one index past the last slot a move can end at.
            JUCE clamps it too, with and without an undo manager - this says so
            where it is read rather than leaving it to a library detail. */
        /*  A DUAL CUE MOVES AS ONE (namespace draft 37.5, WM): the sounds
            locked to a movie that sit straight after it go with it, and land
            straight after it again - in this edit, so one undo puts all back. */
        std::vector<juce::ValueTree> itsSounds;

        if (node.hasType ("Video"))
            for (auto at = oldParent.indexOf (node) + 1; at < oldParent.getNumChildren(); ++at)
            {
                const auto next = oldParent.getChild (at);

                if (! next.hasType ("Media") || next["lockedTo"] != node[idProperty])
                    break;

                itsSounds.push_back (next);
            }

        if (oldParent == newParent)
        {
            const auto from = newParent.indexOf (node);
            const auto to = std::min (rawIndexForPosition (newParent, newIndex),
                                      newParent.getNumChildren() - 1);
            undoable::moveChild (newParent, from, to, structuralHistory());
        }
        else
        {
            undoable::removeChild (oldParent, node, structuralHistory());
            undoable::addChild (newParent, node, rawIndexForPosition (newParent, newIndex),
                                structuralHistory());
        }

        for (std::size_t n = 0; n < itsSounds.size(); ++n)
        {
            const auto& sound = itsSounds[n];
            auto from = sound.getParent();

            if (from == newParent)
            {
                const auto at = newParent.indexOf (sound);
                auto to = newParent.indexOf (node) + 1 + static_cast<int> (n);

                if (at < to)
                    --to;

                if (at != to)
                    undoable::moveChild (newParent, at, to, structuralHistory());
            }
            else
            {
                undoable::removeChild (from, sound, structuralHistory());
                undoable::addChild (newParent, sound, newParent.indexOf (node) + 1 + static_cast<int> (n), structuralHistory());
            }
        }

        /*  Asked AFTER the move, because whether the cue is still somewhere the
            pointer may be is a question about where it has landed. A cue that
            moved from one stop of the same list to another keeps the pointer -
            including, since 2026-09-16, a cue dragged into a timeline group,
            which is a move that used to clear it. */
        if (! vacatedList.empty()
              && ! cue::mayStandOn (findById (vacatedList), id))
            setAttribute ("/godot/list/" + vacatedList + "/standby", "");

        /*  A MOVIE'S RANGES OR SECTIONS REORDERED, or one moved between movies:
            their sounds follow. */
        if (node.hasType ("Range") || node.hasType ("Section"))
            for (const auto& movie : { oldParent, newParent })
                if (movie.hasType ("Video"))
                    keepSoundsAfter (movie, "startOffset");

        /*  A POOL'S MEMBER MOVED OUT, by a drag, a wrap or a script
            (namespace draft §168, BRB): the pool it left is settled in this
            same step. A reorder inside the pool leaves nothing. */
        if (oldParent != newParent)
            notePoolLeft (oldParent, node);

        return EditResult::succeeded (id);
    }

    EditResult ShowDocument::moveMany (const std::vector<std::string>& ids, const std::string& newParentId,
                                       int newIndex)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        if (ids.empty() || newIndex < 0)
            return EditResult::failed (ids.empty() ? reason::badValue : reason::badAddress);

        const auto newParent = findById (newParentId);

        if (! newParent.isValid())
            return EditResult::failed (reason::unknownId);

        /*  EVERY ONE ASKED FIRST, so the set moves whole or not at all: the
            answer for each depends on the cue and the parent alone, and the
            parent is the same for all of them. Cues only - a range or a
            section is a part of its own cue and moves by `object.move`. */
        std::vector<juce::ValueTree> nodes;

        for (const auto& id : ids)
        {
            const auto node = findById (id);

            if (! node.isValid())
                return EditResult::failed (reason::unknownId);

            if (ownerForElement (node.getType().toString().toStdString()) != "cue"
                  || std::find (nodes.begin(), nodes.end(), node) != nodes.end())
                return EditResult::failed (reason::badValue);

            if (const auto* refused = moveRefused (node, newParent))
                return EditResult::failed (refused);

            nodes.push_back (node);
        }

        /*  THEY LAND TOGETHER, IN THE ORDER GIVEN, before the member that holds
            `newIndex` now - the first from there on that is not one of them -
            or at the end. Each is one `move` to the position that puts it just
            before that member: the member's own, or one less for a cue already
            above it in the same parent, which `move` lands after the member
            holding the position it is given. */
        const auto membersOf = [&newParent]
        {
            std::vector<juce::ValueTree> members;

            for (const auto& child : newParent)
                if (isSequenceChild (child))
                    members.push_back (child);

            return members;
        };

        juce::ValueTree before;

        /*  POOLS LEFT THIN ARE SETTLED AFTER THE LAST MOVE (namespace draft
            §168, BRB), not between two: the member `before` names may be the
            very pool two of them are leaving, and a dissolve halfway would take
            it away under the positions still to come. */
        const PoolHold holding { *this };

        {
            const auto members = membersOf();

            for (auto at = static_cast<std::size_t> (newIndex); at < members.size() && ! before.isValid(); ++at)
                if (std::find (nodes.begin(), nodes.end(), members[at]) == nodes.end())
                    before = members[at];
        }

        for (std::size_t n = 0; n < nodes.size(); ++n)
        {
            const auto members = membersOf();
            const auto here = std::find (members.begin(), members.end(), nodes[n]);
            const auto from = here == members.end() ? -1 : static_cast<int> (here - members.begin());
            const auto stop = before.isValid()
                                ? static_cast<int> (std::find (members.begin(), members.end(), before) - members.begin())
                                : static_cast<int> (members.size());

            auto position = stop;

            if (from >= 0 && from < stop)
                --position;

            if (from == position)
                continue;

            /*  Asked first, every one, so a refusal here cannot be: should one
                come all the same, what moved stays moved inside this one step,
                and the set says it was refused. */
            if (const auto moved = move (ids[n], newParentId, position); ! moved.ok)
                return moved;
        }

        return EditResult::succeeded (ids.front());
    }

    //==============================================================================
    /*  POOLS FORMED AND DISSOLVED (namespace draft §168, BQQ, BRB). */
    namespace
    {
        const juce::Identifier stripProperty { "strip" };

        std::string idOf (const juce::ValueTree& node)
        {
            return node[idProperty].toString().toStdString();
        }

        bool isCueNode (const juce::ValueTree& node)
        {
            return ShowDocument::ownerForElement (node.getType().toString().toStdString()) == "cue";
        }

        //  A pool's members: its cues, and not its triggers, which are its own.
        std::vector<juce::ValueTree> cuesOf (const juce::ValueTree& group)
        {
            std::vector<juce::ValueTree> out;

            for (const auto& child : group)
                if (isCueNode (child))
                    out.push_back (child);

            return out;
        }

        //  Its member position, the number `move` and `createCue` take.
        int positionOf (const juce::ValueTree& node)
        {
            auto position = 0;

            for (const auto& sibling : node.getParent())
            {
                if (sibling == node)
                    break;

                if (isSequenceChild (sibling))
                    ++position;
            }

            return position;
        }

        //  A cue a pool may hold, asked of a node where it stands (BQS, BRC).
        bool aPoolTakes (const juce::ValueTree& node)
        {
            return isCueNode (node)
                && poolTakes (node.getType().toString().toStdString(), node["lockedTo"].toString(),
                              carriesLockedSounds (node));
        }
    }

    void ShowDocument::notePoolLeft (const juce::ValueTree& parent, const juce::ValueTree& left)
    {
        //  A trigger taken off a pool leaves its members as they were.
        if (! isPool (parent) || ! isCueNode (left))
            return;

        poolsLeft.push_back (parent);

        if (poolHold == 0)
            settlePools();
    }

    void ShowDocument::settlePools()
    {
        /*  Held while it settles, so a dissolve's own moves out of the pool it
            is dissolving note it and wait, and the loop finds it gone. */
        ++poolHold;

        while (! poolsLeft.empty())
        {
            const auto pool = poolsLeft.back();
            poolsLeft.pop_back();

            if (isInShow (pool) && isPool (pool) && cuesOf (pool).size() <= 1)
                dissolvePool (pool);
        }

        --poolHold;
    }

    EditResult ShowDocument::dissolvePool (juce::ValueTree pool)
    {
        const PoolHold holding { *this };

        const auto poolId = idOf (pool);
        const auto bankId = idOf (pool.getParent());
        const auto members = cuesOf (pool);

        if (! members.empty())
        {
            /*  ITS MEMBERS IN ITS PLACE, IN ITS ORDER, each on no pin of its
                own - a pool did not read them - and the first on the pool's
                own pin, with every trigger the pool carried, moved and not
                copied (BRB): what pressed the pool presses what is left. */
            auto at = positionOf (pool);

            /*  EVERY ONE ASKED BEFORE THE FIRST MOVES (audit 2027-01-02, C63): a sound
                locked to a movie since it joined may not stand in the bank, and the
                refusal left the pool with the one before it gone. */
            for (const auto& member : members)
                if (const auto* refused = moveRefused (member, pool.getParent()); refused != nullptr)
                    return EditResult::failed (refused);

            for (const auto& member : members)
            {
                if (const auto moved = move (idOf (member), bankId, at++); ! moved.ok)
                    return moved;

                if (member.hasProperty (stripProperty))
                    setAttribute ("/godot/cue/" + idOf (member) + "/strip", "");
            }

            const auto firstId = idOf (members.front());

            if (const auto pin = pool[stripProperty].toString().toStdString(); ! pin.empty())
                setAttribute ("/godot/cue/" + firstId + "/strip", pin);

            std::vector<juce::ValueTree> triggers;

            for (const auto& child : pool)
                if (child.hasType ("Trigger"))
                    triggers.push_back (child);

            for (const auto& trigger : triggers)
                if (const auto moved = move (idOf (trigger), firstId, endOfSequence); ! moved.ok)
                    return moved;
        }

        return remove (poolId);
    }

    juce::ValueTree ShowDocument::stripHolder (const juce::ValueTree& bank, const std::string& strip,
                                               const juce::ValueTree& besides) const
    {
        const auto roster = cue::samplerStripsOf (*this);

        //  A strip that is no sampler strip holds nothing: a pin on it is no pin.
        if (strip.empty() || std::find (roster.begin(), roster.end(), strip) == roster.end())
            return {};

        const auto besidesId = idOf (besides);

        for (const auto& placed : cue::placeMembers (*this, bank, roster))
            if (placed.strip == strip && placed.cue != besidesId)
                return findById (placed.cue);

        /*  AND ONE THAT NAMES IT AND IS PLACED NOWHERE - switched off, or
            second to a pin on the same strip: it has the strip as soon as it
            plays, so it is the strip's as much as anyone's. */
        for (const auto& child : bank)
            if (child != besides && isCueNode (child) && child[stripProperty].toString().toStdString() == strip)
                return child;

        return {};
    }

    EditResult ShowDocument::poolCue (const std::string& cueId, const std::string& ontoId, const std::string& id)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto node = findById (cueId);
        const auto onto = findById (ontoId);

        if (! node.isValid() || ! onto.isValid())
            return EditResult::failed (reason::unknownId);

        if (! isCueNode (node) || ! isCueNode (onto) || node == onto)
            return EditResult::failed (reason::badAddress);

        /*  `onto` A MEMBER OR A POOL OF A BANK, `cueId` a member of the same
            bank or of one of its pools, and no pool into a pool (BQS). */
        const auto bank = onto.getParent();
        const auto from = node.getParent();

        if (! isSampler (bank) || isPool (node)
              || (from != bank && ! (isPool (from) && from.getParent() == bank)))
            return EditResult::failed (reason::badAddress);

        //  Already there.
        if (from == onto)
            return EditResult::succeeded (ontoId);

        /*  WHAT A POOL HOLDS, both of them: a sound or a picture, not a sound
            locked to a movie, not a movie with locked sounds (BRC), not a
            cart's macro - asked before anything is made. */
        if (! aPoolTakes (node) || (! isPool (onto) && ! aPoolTakes (onto)))
            return EditResult::failed (reason::typeMismatch);

        /*  The pool `cueId` leaves, if it was in one, is settled once it has
            landed - not before, while positions are still being read. */
        const PoolHold holding { *this };

        auto poolId = ontoId;

        if (! isPool (onto))
        {
            /*  A NEW POOL IN `onto`'S PLACE, CALLED AFTER IT (the words owed to
                the author): "<its name> pool", its automatic name when it has
                none. It takes `onto`'s pin, so the strip stays where it was. */
            auto called = onto["name"].toString().toStdString();

            if (called.empty())
                called = cue::AutoNames { showNode }.of (onto);

            Attributes born { { "mode", std::string (cue::poolMode) } };

            if (const auto pin = onto[stripProperty].toString().toStdString(); ! pin.empty())
                born.emplace_back ("strip", pin);

            const auto made = createCue (idOf (bank), positionOf (onto), "group",
                                         called.empty() ? std::string ("Pool") : called + " pool",
                                         id.empty() ? derivedIdFor ("pool " + ontoId + " " + cueId) : id, born);

            if (! made.ok)
                return made;

            poolId = made.id;

            if (const auto moved = move (ontoId, poolId, 0); ! moved.ok)
                return moved;
        }

        if (const auto moved = move (cueId, poolId, endOfSequence); ! moved.ok)
            return moved;

        //  Inside a pool a member's own strip is not read, so none is kept (BQT).
        for (const auto& member : { node, onto })
            if (member.getParent() == findById (poolId) && member.hasProperty (stripProperty))
                setAttribute ("/godot/cue/" + idOf (member) + "/strip", "");

        return EditResult::succeeded (poolId);
    }

    EditResult ShowDocument::unpoolCue (const std::string& cueId)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto node = findById (cueId);

        if (! node.isValid())
            return EditResult::failed (reason::unknownId);

        //  A pool: dissolved whole, its members in its place, the first on its strip.
        if (isPool (node))
            return dissolvePool (node);

        const auto pool = node.getParent();

        if (! isCueNode (node) || ! isPool (pool))
            return EditResult::failed (reason::badAddress);

        /*  STRAIGHT AFTER THE POOL, on no pin: placed automatically, as a new
            member is. The pool left with one is dissolved by the move. */
        const auto moved = move (cueId, idOf (pool.getParent()), positionOf (pool) + 1);

        if (! moved.ok)
            return moved;

        if (node.hasProperty (stripProperty))
            setAttribute ("/godot/cue/" + cueId + "/strip", "");

        return EditResult::succeeded (cueId);
    }

    std::optional<EditResult> ShowDocument::stripWrite (const std::string& address, std::string_view text)
    {
        /*  Asked of every value `node.set` writes, so the cheap question first:
            a fader's ride is no strip. And not inside a `node.setMany`, whose
            keeping puts back values and never a cue moved (ScopedKeep): a set
            writes its pins first-wins, as before pools. */
        constexpr std::string_view tail { "/strip" };

        if (keeping != nullptr || address.size() <= tail.size()
              || address.compare (address.size() - tail.size(), tail.size(), tail) != 0)
            return std::nullopt;

        const auto target = resolve (address);

        if (! target.isValid() || target.isDerived || target.attribute->name() != "strip" || ! isCueNode (target.node))
            return std::nullopt;

        if (auto refusal = refuseIfLocked())
            return *refusal;

        const auto strip = std::string (text);
        const auto cueId = idOf (target.node);
        auto node = target.node;

        /*  A POOL GIVEN A STRIP moves whole. One another pool holds is
            refused: two pools are two orders and two `earlier`s, and which
            would survive is not a menu's to guess. A sound or a picture
            holding it joins the pool, as it would dropped onto it; anything
            else, a cart's macro, keeps first-wins. */
        if (isPool (node))
        {
            const auto holder = stripHolder (node.getParent(), strip, node);

            if (! holder.isValid() || ! isSampler (node.getParent()))
                return std::nullopt;

            if (isPool (holder))
                return EditResult::failed (reason::badValue);

            if (aPoolTakes (holder))
                if (const auto joined = poolCue (idOf (holder), cueId); ! joined.ok)
                    return joined;

            return std::nullopt;
        }

        /*  A POOL'S MEMBER: its pool's own strip is where it is already;
            another, or none, takes it out first - and a pool left with one is
            dissolved (BRB) - and then it is a member like any other.

            WHO HAS THE STRIP IS ASKED BEFORE IT LEAVES: what the menu showed.
            Out of its pool it is a member again, in a place of its own, and the
            members after it placed automatically slide one strip on - the one
            asked for would then be its neighbour's. */
        juce::ValueTree holder;
        auto asked = false;

        if (const auto pool = node.getParent(); isPool (pool))
        {
            auto poolOn = pool[stripProperty].toString().toStdString();

            for (const auto& placed : cue::placeMembers (*this, pool.getParent(), cue::samplerStripsOf (*this)))
                if (placed.cue == idOf (pool) && ! placed.strip.empty())
                    poolOn = placed.strip;

            if (! strip.empty() && strip == poolOn)
                return EditResult::succeeded (cueId);

            holder = stripHolder (pool.getParent(), strip, pool);
            asked = true;

            const auto out = unpoolCue (cueId);

            if (! out.ok || strip.empty())
                return out;

            node = findById (cueId);
        }

        const auto bank = node.getParent();

        if (! isSampler (bank) || strip.empty() || node[stripProperty].toString().toStdString() == strip)
            return std::nullopt;

        /*  THE STRIP ANOTHER MEMBER OF ITS BANK HAS (BQQ): where it is played
            from now, not only a pin. A cue a pool cannot hold, on either side,
            keeps first-wins as before pools. */
        if (! asked)
            holder = stripHolder (bank, strip, node);

        if (! holder.isValid() || ! aPoolTakes (node) || (! isPool (holder) && ! aPoolTakes (holder)))
            return std::nullopt;

        const auto pooled = poolCue (cueId, idOf (holder));

        if (! pooled.ok)
            return pooled;

        /*  AND THE POOL PINNED WHERE THE HAND ASKED: a holder placed there
            automatically could otherwise slide when the cue left its place. */
        if (const auto pinned = setAttribute ("/godot/cue/" + pooled.id + "/strip", strip); ! pinned.ok)
            return pinned;

        return pooled;
    }

    //==============================================================================
    std::string ShowDocument::fragmentOf (const std::vector<std::string>& ids) const
    {
        /*  COPIES OF CUES, AND ONLY CUES: a list, a header or a footer is a
            place cues live and not a thing to paste somewhere else, so an id
            that names one of those is passed over. Copies, because the writer
            reads the node and the fragment must not hold a handle on the show. */
        std::vector<juce::ValueTree> chosen;

        for (const auto& id : ids)
        {
            const auto node = findById (id);

            if (! node.isValid() || std::find (chosen.begin(), chosen.end(), node) != chosen.end())
                continue;

            const auto* element = Schema::instance().element (node.getType().toString().toStdString());
            const auto* holder = Schema::instance().element (std::string (Schema::rootElement));

            //  A cue is what a list may hold; a list is what the root may.
            const auto* list = Schema::instance().element ("List");

            if (element == nullptr || list == nullptr || holder == nullptr
                  || ! list->mayContain (node.getType().toString().toStdString()))
                continue;

            chosen.push_back (node);
        }

        /*  A CUE INSIDE A GROUP THAT IS COPIED TOO travels inside it, once (the
            author, 2026-10-17: "Copying items in groups duplicates them after
            the group"). Picking every row - ctrl/⌘-A, or shift across a group -
            picks the group and each cue in it, and a copy of each pasted the
            members twice: inside their new group, and again after it. */
        const auto insideAnother = [&chosen] (const juce::ValueTree& node)
        {
            for (auto above = node.getParent(); above.isValid(); above = above.getParent())
                if (std::find (chosen.begin(), chosen.end(), above) != chosen.end())
                    return true;

            return false;
        };

        std::vector<juce::ValueTree> nodes;

        for (const auto& node : chosen)
            if (! insideAnother (node))
                nodes.push_back (node.createCopy());

        return nodes.empty() ? std::string {} : CanonicalXml::writeFragment (nodes);
    }

    void ShowDocument::copyToClipboard (const std::vector<std::string>& ids)
    {
        clipboard = fragmentOf (ids);
    }

    EditResult ShowDocument::paste (const std::string& parentId, int index, const std::string& fragment,
                                    const std::vector<std::string>& ids)
    {
        if (auto refusal = refuseIfLocked())
            return *refusal;

        auto parent = findById (parentId);

        if (! parent.isValid() || index < 0)
            return EditResult::failed (reason::badAddress);

        const auto* parentElement = Schema::instance().element (parent.getType().toString().toStdString());

        if (parentElement == nullptr)
            return EditResult::failed (reason::badAddress);

        /*  READ UNDER NEW NAMES FIRST, INTO NOTHING: the fragment is built
            whole, its identities reserved, before the show is touched, so a
            fragment that is refused leaves the document as it was. */
        auto read = CanonicalXml::readFragment (fragment, registry, ids);

        if (! read.ok)
            return EditResult::failed (reason::badValue);

        //  The movies this paste brings, under their new names: a sound locked to one comes in with it (§49).
        std::vector<juce::String> moviesArriving;

        for (const auto& node : read.nodes)
            if (node.hasType ("Video"))
                moviesArriving.push_back (node[idProperty].toString());

        for (const auto& node : read.nodes)
        {
            if (! parentElement->mayContain (node.getType().toString().toStdString())
                || samplerRefuses (parent, node, moviesArriving) || timeGroupRefuses (parent, node))
            {
                for (const auto& id : read.ids)
                    registry.release (id);

                return EditResult::failed (reason::badAddress);
            }
        }

        /*  AND WHAT A REOPEN WOULD REFUSE (audit 2026-12-26, B13), asked of the
            whole branch before anything is added, and said: a paste was the one
            door those checks were not on. */
        for (const auto& node : read.nodes)
            if (auto said = branchReopenRefuses (*this, showNode, node); ! said.empty())
            {
                for (const auto& id : read.ids)
                    registry.release (id);

                return EditResult::failed (reason::badValue, std::move (said));
            }

        /*  IN ORDER, EACH ONE FURTHER ALONG, under the structural history so
            the whole paste is one step of undo. The position is a member
            position, translated as every insert's is. */
        auto at = index;

        for (auto& node : read.nodes)
            undoable::addChild (parent, node, rawIndexForPosition (parent, at++), structuralHistory());

        /*  A SOUND LOCKED TO A MOVIE COMES IN WITH THE MOVIE'S CUTS (audit
            2026-12-27, document-4), as one that is locked to it is given them:
            copied before the movie was cut, it was pasted with its own, and the
            show did not open again. */
        const std::function<void (const juce::ValueTree&)> follow = [this, &follow] (const juce::ValueTree& node)
        {
            keepSoundsAfter (node, "lockedTo");

            for (int n = 0; n < node.getNumChildren(); ++n)
                follow (node.getChild (n));
        };

        for (const auto& node : read.nodes)
            follow (node);

        std::string drawn;

        for (std::size_t n = 0; n < read.ids.size(); ++n)
            drawn += (n == 0 ? "" : " ") + read.ids[n];

        return EditResult::succeeded (drawn);
    }

    //==============================================================================
    std::vector<std::string> ShowDocument::validate() const
    {
        std::vector<std::string> problems;
        if (! audio::validAudioSettings (audio::audioSettingsOf (*this)))
            problems.push_back ("/Show/Audio: invalid audio patch or buffer size");
        std::unordered_set<std::string> seenIds;

        const auto& schema = Schema::instance();

        struct Walk
        {
            const Schema& schema;
            std::vector<std::string>& problems;
            std::unordered_set<std::string>& seenIds;

            void visit (const juce::ValueTree& node, const std::string& path)
            {
                const auto elementName = node.getType().toString().toStdString();
                const auto* element = schema.element (elementName);

                if (element == nullptr)
                {
                    problems.push_back (path + ": unknown element <" + elementName + ">");
                    return;
                }

                std::string here = path + "/" + elementName;

                if (element->hasIdentity)
                {
                    if (! node.hasProperty (idProperty))
                    {
                        problems.push_back (here + ": missing id");
                    }
                    else
                    {
                        const auto id = node[idProperty].toString().toStdString();
                        here += "[" + id + "]";

                        if (! Id::isValid (id))
                            problems.push_back (here + ": malformed id");
                        else if (! seenIds.insert (id).second)
                            problems.push_back (here + ": duplicate id");
                    }
                }
                else if (node.hasProperty (idProperty))
                {
                    problems.push_back (here + ": <" + elementName + "> may not carry an id");
                }

                for (int i = 0; i < node.getNumProperties(); ++i)
                {
                    const auto name = node.getPropertyName (i);

                    if (name == idProperty)
                        continue;

                    const auto attributeName = name.toString().toStdString();
                    const auto* attribute = element->attribute (attributeName);

                    /*  A cue's `override` mark: held on the node and in no file
                        (`setOverride`), so a live show validated mid-run is
                        not wrong for carrying it. */
                    if (attribute == nullptr && element->derivedAttribute (attributeName) != nullptr)
                        continue;

                    if (attribute == nullptr)
                    {
                        problems.push_back (here + ": unknown attribute \"" + attributeName + "\"");
                        continue;
                    }

                    /*  Re-parse the value as text. That catches a property whose
                        var carries the wrong type as well as one out of range -
                        which is the whole point, because a string-typed "1" is
                        exactly what a careless loader leaves behind. */
                    const auto text = toText (*attribute, node[name]);

                    /*  A list element by element, as the reader takes one - and
                        a fade's points as a curve besides, by the same function
                        the write door and the Runner ask (FadePoints.h), and a
                        media cue's level lane as a lane (LevelLane.h). */
                    if (attribute->isList())
                    {
                        std::string canonical;
                        const auto list = Schema::parseList (*attribute, text, canonical);

                        if (! list.ok)
                        {
                            problems.push_back (here + ": \"" + attributeName + "\" " + list.error);
                        }
                        else if (elementName == "Fade" && attributeName == "points")
                        {
                            const auto curve = readFadePoints (canonical);

                            if (! curve.problem.empty())
                                problems.push_back (here + ": \"points\" " + curve.problem);
                        }
                        else if (elementName == "Fade" && (attributeName == "curveShape" || attributeName == "fallShape")
                                 && ! cue::readShapePoints (canonical).has_value())
                        {
                            problems.push_back (here + ": \"" + attributeName + "\" is not pairs within 0..1 whose times "
                                                "do not go back");
                        }
                        else if (elementName == "Curve" && (attributeName == "points" || attributeName == "range"))
                        {
                            std::string problem;
                            const auto range = readLaneRange (node[juce::Identifier ("range")].toString().toStdString(),
                                                              problem);

                            if (attributeName == "range" && ! problem.empty())
                                problems.push_back (here + ": \"range\" " + problem);
                            else if (attributeName == "points")
                                if (const auto curve = readLane (canonical, range); ! curve.problem.empty())
                                    problems.push_back (here + ": \"points\" " + curve.problem);
                        }
                        else if (((elementName == "Media" || elementName == "Send") && attributeName == "levelLane")
                                   || (elementName == "Send" && attributeName == "panLane")
                                   || (elementName == "Media" && attributeName.size() > 4
                                         && cue::isParamLane (std::string_view (attributeName).substr (0, attributeName.size() - 4))
                                         && attributeName.compare (attributeName.size() - 4, 4, "Lane") == 0))
                        {
                            const auto param = std::string_view (attributeName).substr (0, attributeName.size() - 4);
                            const auto lane = attributeName == "panLane"   ? readPanLane (canonical)
                                            : attributeName == "levelLane" ? readLevelLane (canonical)
                                                                           : readParamLane (param, canonical);
                            const auto quoted = ": \"" + attributeName + "\" ";

                            if (! lane.problem.empty())
                                problems.push_back (here + quoted + lane.problem);
                            else if (elementName == "Send" && ! canonical.empty()
                                       && ! node.getParent().hasType ("Media"))
                                problems.push_back (here + quoted + "on a send of a cue that plays no "
                                                           "file, which has nothing for a lane to follow");
                        }

                        continue;
                    }

                    Value parsedValue;
                    const auto parsed = Schema::parseValue (*attribute, text, parsedValue);

                    if (! parsed.ok)
                    {
                        problems.push_back (here + ": \"" + attributeName + "\" " + parsed.error);
                        continue;
                    }

                    /*  A TIMECODE CUE'S START, by the judge the write door asks
                        (namespace draft §59, AHF): text that is not a label has
                        no frame to start at under any rate. */
                    if (elementName == "Timecode" && attributeName == "from"
                          && ! readTimecodeLabel (text).has_value())
                        problems.push_back (here + ": \"from\" is \"" + text
                                              + "\", which is not a timecode label - HH:MM:SS:FF, two digits"
                                                " each, hours below 24 and frames below 30");

                    /*  A TIME GROUP MEMBER'S START, by the same judge (namespace
                        draft §60, AIL) - against no source: text that is neither
                        a label nor a time of day is a time under no code at all.
                        One that reads under another source than its group's -
                        the group's source changed after it was written - opens,
                        and `warnings()` names it. */
                    if (attribute->row->owner == "timed" && attributeName == "at"
                          && ! readMemberTime (text, {}).has_value())
                        problems.push_back (here + ": \"at\" is \"" + text
                                              + "\", which is neither a timecode label, HH:MM:SS:FF, nor a time"
                                                " of day, HH:MM:SS");
                }

                for (const auto& child : node)
                {
                    const auto childName = child.getType().toString().toStdString();

                    if (! element->mayContain (childName))
                        problems.push_back (here + ": <" + elementName + "> may not contain <"
                                            + childName + ">");

                    visit (child, here);
                }
            }
        };

        if (showNode.getType().toString() != juce::String (std::string (Schema::rootElement)))
        {
            problems.push_back ("the root element is <" + showNode.getType().toString().toStdString()
                                + ">, expected <" + std::string (Schema::rootElement) + ">");
            return problems;
        }

        Walk { schema, problems, seenIds }.visit (showNode, "");

        /*  AN OSC TRIGGER MAY NOT LISTEN WHERE THE ENGINE ANSWERS.

            §3.7's triggers arrive on Go.dot's own OSC port, which is the same
            port `/godot/...` is written on and the same port a mounted
            namespace is proxied through. An address under either is a message
            that would both write a value and fire a cue, and nobody reading the
            log afterwards could say which had been meant - nor which the sender
            intended, because the sender wrote one message.

            REFUSED WHEN THE SHOW IS READ rather than discovered during it,
            which is the rule the whole document layer follows for things that
            cannot be honoured at all. A dangling reference is a warning, and
            this is not one: there is no reading of the file under which such a
            trigger does what it says.

            A SECOND PASS, because it needs the mounts and the walk above meets
            them in document order - mounts are written after the lists. */
        std::vector<std::string> prefixes;

        for (const auto& mounts : showNode)
        {
            if (mounts.getType().toString() != "Mounts")
                continue;

            for (const auto& mount : mounts)
            {
                if (! mount.hasProperty (juce::Identifier ("prefix")))
                    continue;

                const auto prefix = mount[juce::Identifier ("prefix")].toString().toStdString();
                prefixes.push_back (prefix);
            }
        }

        struct Triggers
        {
            std::vector<std::string>& problems;
            const std::vector<std::string>& prefixes;

            static bool under (const std::string& address, const std::string& prefix)
            {
                return addressUnderRow (address, prefix);
            }

            void visit (const juce::ValueTree& node)
            {
                if (node.getType().toString() == "Trigger")
                {
                    const auto kind = node[juce::Identifier ("kind")].toString().toStdString();
                    const auto address = node[juce::Identifier ("address")]
                                           .toString().toStdString();

                    if ((kind.empty() || kind == "osc") && ! address.empty())
                    {
                        const auto here = "/Show/.../Trigger[" + node[juce::Identifier ("id")]
                                            .toString().toStdString() + "]";

                        if (under (address, "/godot"))
                            problems.push_back (here + ": an OSC trigger may not listen at \""
                                                + address + "\", which is inside the engine's own"
                                                " namespace");

                        for (const auto& prefix : prefixes)
                            if (! prefix.empty() && under (address, prefix))
                                problems.push_back (here + ": an OSC trigger may not listen at \""
                                                    + address + "\", which is inside the mount"
                                                    " prefix \"" + prefix + "\"");
                    }
                }

                for (const auto& child : node)
                    visit (child);
            }
        };

        Triggers { problems, prefixes }.visit (showNode);

        /*  A START OFFSET AND A LIST OF RANGES ARE TWO ANSWERS TO ONE QUESTION.

            `startOffset` says where in the file playback begins. A range says
            the same thing and says where it ends and how many times, and a cue
            with ranges plays the list rather than the file (§3.24). Honouring
            both would mean choosing between them - offsetting the first range,
            or ignoring the offset - and either choice is a rule nobody wrote
            down that somebody would find out about during a show.

            REFUSED WHEN THE SHOW IS READ, like the trigger address above and
            for the same reason: there is no reading of the file under which the
            cue does what both attributes say. Zero is the resting value and
            says nothing, so it is only a non-zero offset that collides. */
        struct Offsets
        {
            std::vector<std::string>& problems;

            void visit (const juce::ValueTree& node)
            {
                if (node.getType().toString() == "Media" || node.getType().toString() == "Video")
                {
                    const auto offset = static_cast<double> (
                        node[juce::Identifier ("startOffset")]);

                    bool hasRange = false;

                    for (const auto& child : node)
                        if (child.getType().toString() == "Range")
                            hasRange = true;

                    /*  `> 0` rather than `!= 0`: the row's range is 0.. so a
                        negative offset is the Walk pass's problem, and an
                        equality on a double is a warning in the strict build. */
                    if (hasRange && offset > 0.0)
                        problems.push_back ("/Show/.../Media["
                                             + node[juce::Identifier ("id")].toString().toStdString()
                                             + "]: a cue with ranges plays its ranges, so it cannot"
                                               " also have a startOffset - the offset belongs in the"
                                               " first range's `in`");
                }

                for (const auto& child : node)
                    visit (child);
            }
        };

        Offsets { problems }.visit (showNode);

        /*  A SECTION IS A PIECE OF THE FILE (namespace draft §55), so one
            that ends before it begins is no piece at all; and a sound locked to a movie carries the movie's sections,
            copied (55.5) - ones of its own that do not match are a show
            somebody edited by hand, refused as a range that ends before it
            begins is refused at its door.

            A CUE WHOSE SOURCE IS NO LONGER A MOVIE KEEPS ITS CUTS (BXR; audit
            2026-12-26, B15): nothing reads them while it is a picture or a
            text, and they are there again when it is a movie again. It was
            refused here, so changing a cut movie's Source saved a show that
            did not open. */
        struct Sections
        {
            std::vector<std::string>& problems;
            const ShowDocument& document;

            static std::vector<juce::ValueTree> sectionsUnder (const juce::ValueTree& node)
            {
                std::vector<juce::ValueTree> out;

                for (const auto& child : node)
                    if (child.getType().toString() == "Section")
                        out.push_back (child);

                return out;
            }

            void visit (const juce::ValueTree& node)
            {
                const auto type = node.getType().toString();

                if (type == "Media" || type == "Video")
                {
                    const auto cueId = node[juce::Identifier ("id")].toString().toStdString();
                    const auto movie = type == "Media"
                                         ? document.findById (node[juce::Identifier ("lockedTo")].toString().toStdString())
                                         : juce::ValueTree();
                    const auto followsAMovie = movie.isValid() && movie.hasType (juce::Identifier ("Video"));
                    const auto theirs = followsAMovie ? sectionsUnder (movie) : std::vector<juce::ValueTree> {};
                    const auto mine = sectionsUnder (node);

                    for (std::size_t n = 0; n < mine.size(); ++n)
                    {
                        const auto& child = mine[n];
                        const auto here = "/Show/.../" + type.toStdString() + "[" + cueId + "]/Section["
                                            + child[juce::Identifier ("id")].toString().toStdString() + "]";
                        const auto in = static_cast<double> (child[juce::Identifier ("in")]);
                        const auto out = static_cast<double> (child[juce::Identifier ("out")]);

                        if (! (out > in))
                            problems.push_back (here + ": a section that ends before it begins is no piece"
                                                       " of the file - its out must be after its in");

                        if (followsAMovie)
                        {
                            const auto matches = n < theirs.size()
                                && std::abs (static_cast<double> (theirs[n][juce::Identifier ("in")]) - in) < sameInstant
                                && std::abs (static_cast<double> (theirs[n][juce::Identifier ("out")]) - out) < sameInstant;

                            if (! matches)
                                problems.push_back (here + ": a sound locked to a movie carries the movie's sections,"
                                                           " copied - this one is not the movie's section "
                                                           + std::to_string (n + 1) + " (/Show/.../Video["
                                                           + movie[juce::Identifier ("id")].toString().toStdString()
                                                           + "]); detach the sound, or let the movie's edit copy again");
                        }
                    }

                    if (followsAMovie && mine.size() < theirs.size())
                        problems.push_back ("/Show/.../Media[" + cueId + "]: a sound locked to a movie carries the"
                                              " movie's sections, copied - it has " + std::to_string (mine.size())
                                              + " and its movie " + std::to_string (theirs.size()));
                }

                for (const auto& child : node)
                    visit (child);
            }
        };

        Sections { problems, *this }.visit (showNode);

        /*  A MIDI CUE CANNOT WAIT TO BE VERIFIED, because nothing will ever
            answer.

            §3.11's `verified` asks the target for the value back and compares
            it, which is a thing an OSCQuery node can do and a MIDI cable
            cannot: there is no read-back, no address to ask about, and no
            protocol to ask in. A cue that asked for one would wait for its
            timeout and then fail, every time, at half past seven.

            REFUSED WHEN THE SHOW IS READ, like the trigger address inside
            /godot and the start offset beside a range, and for the same reason:
            there is no reading of the file under which the cue does what it
            says. The row's own enum already excludes it, so this catches the
            hand-edited file rather than the one a client wrote. */
        struct MidiWaits
        {
            std::vector<std::string>& problems;

            void visit (const juce::ValueTree& node)
            {
                if (node.getType().toString() == "Midi"
                      && node[juce::Identifier ("wait")].toString() == "verified")
                    problems.push_back ("/Show/.../Midi["
                                         + node[juce::Identifier ("id")].toString().toStdString()
                                         + "]: a MIDI cue cannot wait to be verified - there is"
                                           " no read-back on a MIDI cable, so nothing would ever"
                                           " answer");

                for (const auto& child : node)
                    visit (child);
            }
        };

        MidiWaits { problems }.visit (showNode);

        /*  A CUE THAT WAITS TO BE VERIFIED BY NOBODY is no refusal any more: it
            is said by `warnings()`, on the cue (namespace draft §202). */

        //----------------------------------------------------------------------
        /*  PHASE 4'S SLOTS, and the destinations that name them (PRD §3.9b,
            §3.9e). Four rules, all of them about numbers the document can
            check itself.

            The widths first, so the walks below are lookups rather than a
            traversal per destination. */
        std::map<std::string, int> busWidth;
        std::map<std::string, int> slotWidth;

        const auto intAttribute = [] (const juce::ValueTree& node, const char* name, int fallback)
        {
            const juce::Identifier key { name };
            return node.hasProperty (key) ? static_cast<int> (node[key]) : fallback;
        };

        for (const auto& audio : showNode)
        {
            if (audio.getType().toString() != "Audio")
                continue;

            for (const auto& bus : audio)
                if (bus.getType().toString() == "Bus")
                    busWidth[bus[idProperty].toString().toStdString()]
                        = intAttribute (bus, "width", 1);
        }

        for (const auto& mounts : showNode)
        {
            if (mounts.getType().toString() != "Mounts")
                continue;

            for (const auto& mount : mounts)
            {
                const auto prefix = mount[juce::Identifier ("prefix")].toString().toStdString();

                for (const auto& slot : mount)
                {
                    if (slot.getType().toString() != "Slot")
                        continue;

                    const auto slotId = slot[idProperty].toString().toStdString();
                    const auto width = intAttribute (slot, "width", 1);
                    const auto firstChannel = intAttribute (slot, "firstChannel", 0);
                    const auto address = slot[juce::Identifier ("address")].toString().toStdString();
                    const auto busId = slot[juce::Identifier ("bus")].toString().toStdString();

                    slotWidth[slotId] = width;

                    const auto where = "/Show/.../Slot[" + slotId + "]: ";

                    /*  AN INPUT OF THAT PROCESSOR, and not of some other one. A
                        slot whose address falls outside its own mount's prefix
                        would claim exclusivity over parameters the mount does
                        not carry - and the osc cues that write those parameters
                        would go somewhere else entirely. */
                    if (! prefix.empty() && tree::prefixMatchLength (address, prefix) == 0)
                        problems.push_back (where + "\"" + address + "\" is not under \"" + prefix
                                              + "\", which is the prefix of the mount that"
                                                " declares it");

                    /*  AND IT HAS TO FIT IN ITS BUS. `firstChannel` is an offset
                        into the bus, exactly as a bus's own is an offset into
                        the hardware outputs, so a slot that ran off the end
                        would send part of a source into channels nobody
                        declared. A bus that is not there at all is the `refers`
                        column's warning rather than this refusal - deleting a
                        bus must not stop yesterday's show opening. */
                    if (const auto bus = busWidth.find (busId); bus != busWidth.end())
                        if (firstChannel + width > bus->second)
                            problems.push_back (where + "channels " + std::to_string (firstChannel)
                                                  + " to " + std::to_string (firstChannel + width - 1)
                                                  + " do not fit in a bus " + std::to_string (bus->second)
                                                  + " channels wide");
                }
            }
        }

        /*  AND THE COEFFICIENTS, which the parameter table has said were
            refused when the show loads since Phase 2 and which nothing has ever
            checked: the only check was at arm, where it failed the run.

            WHAT IS CHECKABLE HERE is that the list is a whole number of input
            channels wide. How many channels the cue HAS is the file's, and the
            file arrives on a different machine from the one the show was
            written on - so `gains.size() % width` is the question the document
            can answer, and "eight gains into a bus three wide" is a matrix that
            is not a matrix whoever plays it. */
        struct Destinations
        {
            std::vector<std::string>& problems;
            const std::map<std::string, int>& busWidth;
            const std::map<std::string, int>& slotWidth;

            void check (const juce::ValueTree& node, const char* element, const char* target,
                        const std::map<std::string, int>& widths)
            {
                const auto id = node[idProperty].toString().toStdString();
                const auto targetId = node[juce::Identifier (target)].toString().toStdString();
                const auto found = widths.find (targetId);

                if (found == widths.end())
                    return;                 // dangling: the `refers` column's warning

                const auto width = std::max (1, found->second);
                const auto gains = countTokens (node[juce::Identifier ("gains")]
                                                  .toString().toStdString());

                /*  The rule itself is `coefficientsFit`, which the write door
                    asks too - an empty list included, which fits. */
                if (! coefficientsFit (gains, width))
                    problems.push_back (std::string ("/Show/.../") + element + "[" + id + "]: "
                                          + std::to_string (gains) + " coefficients do not divide"
                                            " into a destination " + std::to_string (width)
                                          + " channels wide - a routing matrix is one row per"
                                            " channel the cue has");
            }

            void visit (const juce::ValueTree& node)
            {
                const auto element = node.getType().toString();

                if (element == "Route")       check (node, "Route", "bus", busWidth);
                else if (element == "Feed")   check (node, "Feed", "slot", slotWidth);

                for (const auto& child : node)
                    visit (child);
            }
        };

        Destinations { problems, busWidth, slotWidth }.visit (showNode);

        /*  A DCA INSIDE ITSELF (PRD §3.28). The write door refuses to make one,
            so a file carrying one was edited by hand - and no reading of it
            says what the cues marked with those DCAs should play at, because
            the sum has no end. Refused at load for the reason an OSC trigger
            under /godot is: there is no reading of the file under which it
            does what it says. */
        if (const auto dcas = showNode.getChildWithName ("Dcas"); dcas.isValid())
            for (const auto& dca : dcas)
            {
                const auto id = dca[idProperty].toString().toStdString();
                const auto parent = dca[juce::Identifier ("dca")].toString().toStdString();

                if (! id.empty() && dcaChainReaches (parent, id))
                    problems.push_back ("/Show/Dcas/Dca[" + id + "]: sits inside itself - a DCA"
                                        " may sit inside another, never in a circle, or the level"
                                        " of every cue marked with it would be a sum with no end");
            }

        return problems;
    }

    std::vector<std::string> ShowDocument::warnings() const
    {
        std::vector<std::string> problems;

        /*  A CUE THAT WAITS FOR AN ANSWER NOBODY CAN GIVE (question K). §3.11's
            `verified` writes a value and asks the target what it holds, which
            needs a device at that address that can be asked. Until 2026-12-27
            the reader refused the show: the door refuses such a cue as it is
            written, but a device retyped, deleted or told not to answer
            afterwards leaves one behind, and the show saved and did not open
            again (audit 2026-12-27, document-6; and 2026-12-24, A9). The author,
            the same day: "preserving the possibility to open and fix is best".
            The cue is marked, and one fired fails at once instead of holding the
            list for its timeout. */
        const std::function<void (const juce::ValueTree&)> verified = [&] (const juce::ValueTree& node)
        {
            for (const auto& child : node)
                verified (child);

            if (! node.hasType ("Osc") || node[juce::Identifier ("wait")].toString() != "verified")
                return;

            const auto address = node[juce::Identifier ("address")].toString().toStdString();

            if (canBeVerified (showNode, address))
                return;

            problems.push_back ("/Show/.../Osc[" + node[idProperty].toString().toStdString() + "]: it waits to be verified at "
                                  + (address.empty() ? std::string ("no address") : address)
                                  + (deviceAt (showNode, address).isValid() ? ", and the device there cannot be asked"
                                                                            : ", and no device of this show has that address"));
        };

        verified (showNode);

        /*  EVERY REFERENCE THE TABLE DECLARES, checked in one place.

            An identifier in a document is a pointer at another object, and
            until the `refers` column there was no one place that knew it: the
            standby pointer had a function of its own, `fade/@target` and
            `stop/@target` had nothing at all, and this file carried a note
            saying the generalisation would be worth writing when there was a
            second case. Phase 3 brought four more - a range's cue, a MIDI
            cue's port, a run's parent, a trigger's cue - and this is it.

            A WARNING AND NEVER A LOAD REFUSAL, which is the whole shape of it.
            §3.8 makes a stop aimed at a cue that is not there a silent no-op
            during tech; `object.delete` repairs nothing referential, by
            design, because repairing it would mean deciding what somebody
            meant; and yesterday's saved show has to open tomorrow. So the file
            loads, `wfg validate` says which pointer is dangling, and a cue
            that is actually fired fails its run.

            THE TARGET IS LOOKED UP BY IDENTIFIER AND THEN BY KIND, both,
            because half a check is worse than none: a fade whose target is a
            BUS would otherwise pass, and would fail at half past seven with a
            message about a run rather than about a show. */
        struct References
        {
            std::vector<std::string>& problems;
            const ShowDocument& document;

            void visit (const juce::ValueTree& node)
            {
                const auto element = node.getType().toString().toStdString();

                if (const auto* described = Schema::instance().element (element))
                {
                    for (const auto& attribute : described->attributes)
                    {
                        const auto refers = attribute.refers();

                        if (refers.empty())
                            continue;

                        const juce::Identifier name { juce::String (std::string (attribute.name())) };

                        if (! node.hasProperty (name))
                            continue;

                        const auto whole = node[name].toString().toStdString();

                        /*  Empty is a pointer at nothing on purpose - a list
                            with no standby, a cue with no target yet - and is a
                            resting state rather than a dangling reference. */
                        if (whole.empty())
                            continue;

                        const auto here = "/Show/.../" + element + "["
                                            + node[idProperty].toString().toStdString() + "]/@"
                                            + std::string (attribute.name());

                        /*  SEVERAL IDENTIFIERS, SPACE-SEPARATED, ARE SEVERAL
                            REFERENCES (2026-09-23). A surface names its ports
                            in bank order, one per bank, in one row - and an
                            identifier is eight characters of Crockford base32
                            with no space in it, so a value with spaces was
                            never one identifier and splitting it loses nothing
                            a single-valued row could have said. */
                        std::vector<std::string> values;

                        for (std::size_t at = 0; at < whole.size();)
                        {
                            const auto start = whole.find_first_not_of (' ', at);

                            if (start == std::string::npos)
                                break;

                            const auto end = whole.find (' ', start);
                            values.push_back (whole.substr (start, end == std::string::npos
                                                                     ? std::string::npos
                                                                     : end - start));
                            at = end == std::string::npos ? whole.size() : end;
                        }

                        for (const auto& value : values)
                        {
                            /*  A SURFACE'S LINE WITH NO PORT YET points at
                                nothing on purpose, as an empty value does
                                (namespace draft §172, BTC). */
                            if (element == "Surface" && value == wfg::surface::unsetPort)
                                continue;

                            const auto target = document.findById (value);

                            if (! target.isValid())
                            {
                                problems.push_back (here + ": names \"" + value
                                                     + "\", which is not in this show");
                                continue;
                            }

                            const auto found = ownerForElement (
                                target.getType().toString().toStdString());

                            /*  A SEND MAY NAME AN AUX as well as a mix channel
                                (namespace draft §93): a shared rack channel. */
                            const auto sendIntoAux = refers == "bus" && element == "Send" && found == "rackChannel"
                                                       && target["access"].toString() == "shared";

                            if (found != refers && ! sendIntoAux)
                                problems.push_back (here + ": names \"" + value + "\", which is a "
                                                     + (found.empty() ? std::string ("thing of no kind")
                                                                      : std::string (found))
                                                     + " and not a " + std::string (refers));
                        }
                    }
                }

                for (const auto& child : node)
                    visit (child);
            }
        };

        References { problems, *this }.visit (showNode);

        /*  AN INSERT'S KEY THAT NAMES NOTHING IT COULD HEAR (namespace draft
            §141, BHV). `fx/key` is one word of four kinds - `self`, an aux's
            id, a named input's id, an output's (BIB) - so the `refers` column,
            which holds one kind, cannot say it; this does. A warning, as every reference above
            is: the key is silence until it names something again, and the
            show opens. */
        struct Keys
        {
            std::vector<std::string>& problems;
            const ShowDocument& document;

            void check (const juce::ValueTree& node, const char* attribute)
            {
                const auto key = node[attribute].toString().toStdString();

                if (key.empty() || key == "self")
                    return;

                const auto target = document.findById (key);
                const auto here = "/Show/.../" + node.getType().toString().toStdString() + "["
                                + node[idProperty].toString().toStdString() + "]/@" + attribute;

                if (! target.isValid())
                    problems.push_back (here + ": names \"" + key + "\", which is not in this show");
                else if (! target.hasType ("Input") && ! target.hasType ("Bus")
                          && ! (target.hasType ("Channel") && target["access"].toString() == "shared"))
                    problems.push_back (here + ": names \"" + key + "\", which is not an aux, an input or an output");
            }

            void visit (const juce::ValueTree& node)
            {
                if (node.hasType ("Fx"))
                    check (node, "key");

                //  And the key of a sound's own dynamics stage (§141), the same word.
                if (node.hasProperty ("dynKey"))
                    check (node, "dynKey");

                for (const auto& child : node)
                    visit (child);
            }
        };

        Keys { problems, *this }.visit (showNode);

        /*  A POOL OF ONE CLIP, OR NONE (namespace draft §168, BRB): no door
            leaves one - a pool left with one member is dissolved - so it was
            written by hand. A warning and not a refusal: it plays its one clip
            as a member would, or nothing, and `cue.unpool` puts it right. */
        {
            const std::function<void (const juce::ValueTree&)> visit = [&] (const juce::ValueTree& node)
            {
                for (const auto& child : node)
                {
                    //  Lists, groups and their sections hold cues; a cue of any other kind holds none.
                    if (! child.hasType ("Group") && ! child.hasType ("List") && ! child.hasType ("Header")
                          && ! child.hasType ("Footer") && ! child.hasType ("Persistent"))
                        continue;

                    if (isPool (child))
                    {
                        auto clips = 0;

                        for (const auto& member : child)
                            if (ownerForElement (member.getType().toString().toStdString()) == "cue")
                                ++clips;

                        if (clips < 2)
                            problems.push_back ("/Show/.../Group[" + child[idProperty].toString().toStdString() + "]: a pool of "
                                                + (clips == 0 ? std::string ("no clip - its strip plays nothing")
                                                              : std::string ("one clip - it plays as that clip would alone"))
                                                + "; a pool holds two or more");
                    }

                    visit (child);
                }
            };

            visit (showNode.getChildWithName ("Lists"));
        }

        /*  A SOUND TRIGGER THAT CANNOT DO WHAT IT SAYS (namespace draft §168).
            Its source names nothing it could hear - empty, gone, or not an
            input, an aux or an output (BRN, BRF) - and it listens to silence;
            its reset is above its start, and is read as the start (BRF); its
            cue is no member or pool of a sampler group, where nothing presses
            it (BRG); or it is past the thirty-two the host hears, in document
            order among those switched on, and listens to nothing (BRJ). A
            warning each, as a key's are: the show opens, and the trigger is
            silence until somebody puts it right. */
        {
            auto heard = 0;

            //  Held for the loop: a range over a temporary's member outlives the temporary.
            const auto index = cue::TriggerIndex::build (*this);

            for (const auto& trigger : index->triggers)
            {
                if (trigger.kind != cue::triggerKind::sound)
                    continue;

                const auto here = "/Show/.../Trigger[" + trigger.id + "]";

                if (trigger.source.empty() || trigger.source == "self")
                    problems.push_back (here + "/@source: listens to nothing - a sound trigger needs an input,"
                                               " an aux or an output");
                else if (const auto target = findById (trigger.source); ! target.isValid())
                    problems.push_back (here + "/@source: names \"" + trigger.source + "\", which is not in this show");
                else if (! target.hasType ("Input") && ! target.hasType ("Bus")
                          && ! (target.hasType ("Channel") && target["access"].toString() == "shared"))
                    problems.push_back (here + "/@source: names \"" + trigger.source
                                        + "\", which is not an aux, an input or an output");

                if (trigger.resetLevel > trigger.startLevel)
                    problems.push_back (here + "/@resetLevel: " + osc::formatDouble (trigger.resetLevel)
                                        + " dB is above the start level, " + osc::formatDouble (trigger.startLevel)
                                        + " dB, and is read as the start level");

                const auto modeOf = [this] (const juce::ValueTree& node)
                {
                    return cue::GroupMode { getAttribute ("/godot/cue/" + node[idProperty].toString().toStdString() + "/mode")
                                              .value_or (std::string {}), {} };
                };

                auto bank = findById (trigger.cue).getParent();

                if (bank.isValid() && bank.hasType ("Group") && cue::isPool (modeOf (bank)))
                    bank = bank.getParent();

                if (! bank.isValid() || ! bank.hasType ("Group") || ! cue::isSampler (modeOf (bank)))
                    problems.push_back (here + ": its cue is no member or pool of a sampler group,"
                                               " and a sound presses nothing there");

                if (trigger.enabled && ++heard > cue::soundTriggerSlots)
                    problems.push_back (here + ": sound trigger " + std::to_string (heard) + " of the show, past the "
                                        + std::to_string (cue::soundTriggerSlots) + " Go.dot hears - it listens to nothing");
            }
        }

        /*  A PRESET THAT NAMES A GROUP THE CUE IS NOT INSIDE.

            §13.7: `preset` names the ANCESTOR group whose header prepares this
            cue, and naming an ancestor is what the gesture means - dragging a
            cue onto the header of one of the groups it is in. A value naming
            anything else is a mark nothing can act on: the horizon prepares a
            block by walking its own subtree, so a cue outside that subtree is
            never reached however early the pointer arrives.

            A WARNING AND NOT A REFUSAL, for the reason every referential
            mistake in this file is one: the repair is somebody dragging it
            somewhere sensible, and yesterday's saved show has to open tomorrow.
            The `refers` column above has already said whether the identifier
            names a cue at all; this says whether it names one that could ever
            do the preparing. */
        struct Persistents
        {
            std::vector<std::string>& problems;

            void visit (const juce::ValueTree& node)
            {
                if (node.getType().toString() == "Persistent")
                {
                    /*  MEDIA, MIC, OSC AND MIDI ARE WHAT A SECTION CAN ASSERT (§13.11; mic
                        since Phase 9b; a video cue since §151, BKK).
                        A fade asserts nothing, a stop is the thing that
                        SUSPENDS an assertion, and a group is a lifetime rather
                        than a state. Each is left where it is and ignored, and
                        this is where somebody finds out why nothing happens. */
                    for (const auto& child : node)
                    {
                        const auto element = child.getType().toString().toStdString();

                        /*  NOR TIMECODE (namespace draft §59, AHT): re-asserted at
                            every step, a code would take its own output over
                            (AHC) and jump back to its start each time - a locate
                            nobody asked for. */
                        if (element == "Timecode")
                        {
                            problems.push_back ("/Show/.../Persistent/Timecode["
                                                  + child[idProperty].toString().toStdString()
                                                  + "]: a persistent section does not run timecode - put"
                                                    " back at every step it would jump to its start each time -"
                                                    " so this one is ignored; fire it from the list instead");
                            continue;
                        }

                        /*  A TIME GROUP IS ASSERTED (namespace draft §60, AIW):
                            armed at the first step and re-armed when it is
                            stopped, so its members are ready whenever the code
                            reaches them all show. A lifetime the section keeps,
                            the one group it does. */
                        if (isTimeGroup (child))
                            continue;

                        if (element != "Fade" && element != "Transport" && element != "Group"
                             && element != "Start")
                            continue;

                        problems.push_back (
                            "/Show/.../Persistent/" + element + "["
                              + child[idProperty].toString().toStdString()
                              + "]: a persistent section asserts media, mic, osc, midi, process and video cues and"
                                " time groups and nothing else - a fade asserts nothing, a stop is what"
                                " suspends an assertion, any other group is a lifetime rather than a state - so"
                                " this one is ignored");
                    }
                }

                for (const auto& child : node)
                    visit (child);
            }
        };

        Persistents { problems }.visit (showNode);

        /*  A DESTINATION THAT NAMES THE WRONG KIND OF OUTPUT.

            The `refers` column above has already said whether the identifier
            names a bus at all; this says whether it names one that could be
            what it is being used as. A direct out is where ONE cue's own
            channels land and a mix channel is where MANY cues arrive at a
            level, and the word on the bus is what puts it in one menu or the
            other - so a cue aimed at a mix channel, or a send into a direct
            out, is a routing somebody will not find in the window they go
            looking in.

            A WARNING AND NOT A REFUSAL, and here the reason is sharper than
            usual: BOTH STILL SOUND. `resolveRouting` reads a bus's channels
            and its width and neither depends on the word, so the cue plays out
            of exactly the channels the designer pointed it at. What is wrong
            is the bookkeeping, not the sound, and refusing to open a show over
            bookkeeping would be refusing to open a show that works. */
        struct Kinds
        {
            std::vector<std::string>& problems;
            const std::map<std::string, std::string>& busKind;

            void say (const std::string& where, const std::string& busId,
                      const char* used, const char* is)
            {
                const auto found = busKind.find (busId);

                //  An identifier naming no bus is the References visitor's.
                if (found == busKind.end() || found->second != is)
                    return;

                problems.push_back (where + ": names \"" + busId + "\", which is a " + is
                                      + " channel and not a " + used + " - it will sound out of"
                                        " that output all the same, but it is not what either"
                                        " menu offers");
            }

            void visit (const juce::ValueTree& node)
            {
                const auto element = node.getType().toString().toStdString();
                const auto id = node[idProperty].toString().toStdString();

                if (element == "Media" || element == "Mic")
                {
                    const auto out = node[juce::Identifier ("directOut")].toString().toStdString();

                    if (! out.empty())
                    {
                        say ("/Show/.../" + element + "[" + id + "]/@directOut", out, "direct out", "mix");
                        say ("/Show/.../" + element + "[" + id + "]/@directOut", out, "direct out", "matrix");
                    }
                }
                else if (element == "Send")
                {
                    const auto bus = node[juce::Identifier ("bus")].toString().toStdString();

                    if (! bus.empty())
                    {
                        say ("/Show/.../Send[" + id + "]/@bus", bus, "mix channel", "direct");
                        say ("/Show/.../Send[" + id + "]/@bus", bus, "mix channel", "matrix");
                    }
                }

                for (const auto& child : node)
                    visit (child);
            }
        };

        /*  THE WORD EACH BUS CARRIES, gathered once. `Rack` holds channels and
            not buses, so it is skipped the way every other walk of `<Audio>`
            skips it. */
        std::map<std::string, std::string> busKind;

        if (const auto audioNode = showNode.getChildWithName (juce::Identifier ("Audio"));
            audioNode.isValid())
            for (const auto& bus : audioNode)
                if (bus.hasType ("Bus"))
                {
                    const auto word = bus[juce::Identifier ("kind")].toString().toStdString();

                    busKind[bus[idProperty].toString().toStdString()]
                        = word.empty() ? std::string ("direct") : word;
                }

        Kinds { problems, busKind }.visit (showNode);

        /*  AND MORE THAN ONE MATRIX, OR ONE THAT IS NOT LAST (namespace draft
            156, BMJ), which only a file written by hand can hold. A warning:
            a cue sent to the matrix lands on the last of them, and every one
            of them still carries what a Route puts on it. */
        if (const auto audioNode = showNode.getChildWithName (juce::Identifier ("Audio")); audioNode.isValid())
        {
            auto matrices = 0;
            auto afterMatrix = false;

            for (const auto& bus : audioNode)
                if (bus.hasType ("Bus"))
                {
                    const auto isMatrix = bus[juce::Identifier ("kind")].toString() == "matrix";

                    if (matrices > 0 && ! isMatrix)
                        afterMatrix = true;

                    if (isMatrix)
                        ++matrices;
                }

            if (matrices > 1)
                problems.push_back ("/Show/Audio: " + std::to_string (matrices) + " matrices, where a show has one -"
                                    " a cue sent to the matrix lands on the last");

            if (afterMatrix)
                problems.push_back ("/Show/Audio: an output after the matrix, which is meant to be the last -"
                                    " it sounds as written, and the next output made goes before the matrix");
        }

        /*  AND A CUE THAT ARRIVES AT ONE OUTPUT TWICE.

            A cue's destinations are a list and not a choice (PRD 3.9b), so
            holding a direct out AND a route is ordinary - a source into the
            processor plus a feed to foldback is the example the section gives.
            Holding both onto the SAME bus is not: the coefficients are summed,
            so the cue arrives there at roughly double, and the designer who
            set a level on one of them will hear something else. Said rather
            than refused, because which of the two to drop is theirs to pick. */
        struct Doubles
        {
            std::vector<std::string>& problems;

            void visit (const juce::ValueTree& node)
            {
                if (isSoundingCue (node))
                {
                    const auto out = node[juce::Identifier ("directOut")].toString().toStdString();

                    if (! out.empty())
                        for (const auto& child : node)
                            if ((child.hasType ("Route") || child.hasType ("Send"))
                                  && child[juce::Identifier ("bus")].toString().toStdString() == out)
                                problems.push_back (
                                    "/Show/.../" + node.getType().toString().toStdString() + "["
                                      + node[idProperty].toString().toStdString()
                                      + "]: its direct out and its "
                                      + child.getType().toString().toStdString()
                                      + " both name \"" + out + "\", so the cue arrives there"
                                        " twice and sums with itself");
                }

                for (const auto& child : node)
                    visit (child);
            }
        };

        Doubles { problems }.visit (showNode);

        struct Presets
        {
            std::vector<std::string>& problems;
            std::vector<std::string> ancestors;

            void visit (const juce::ValueTree& node)
            {
                const auto element = node.getType().toString().toStdString();
                const auto isGroup = element == "Group";

                if (ownerForElement (element) == "cue")
                {
                    const auto preset = node[juce::Identifier ("preset")]
                                            .toString().toStdString();

                    if (! preset.empty()
                         && std::find (ancestors.begin(), ancestors.end(), preset)
                              == ancestors.end())
                        problems.push_back (
                            "/Show/.../" + element + "["
                              + node[idProperty].toString().toStdString()
                              + "]/@preset: names \"" + preset + "\", which is not a group this"
                                " cue is inside - so no header will prepare it, and it will run"
                                " at its own moment as if the mark were not there");
                }

                if (isGroup)
                    ancestors.push_back (node[idProperty].toString().toStdString());

                for (const auto& child : node)
                    visit (child);

                if (isGroup)
                    ancestors.pop_back();
            }
        };

        Presets { problems, {} }.visit (showNode);

        /*  A MIC CUE THAT CANNOT PLAY (Phase 9b, namespace draft 18.5), said
            before the show rather than at GO: one that takes no input, one
            that plays through no rack channel, one whose channel is shared - a
            mic cue holds its channel alone - and one whose input is not as
            wide as its channel takes. An input or a channel that is not in the
            show, or is the wrong kind of thing, is the `refers` check's above.

            WARNINGS AND NEVER A REFUSAL, as every mistake here is: the repair
            is somebody picking something from a menu, and the show has to
            open to be repaired. A run fired all the same fails with the same
            words (`no-input`, `bad-channel`, `bad-width`). */
        struct Mics
        {
            std::vector<std::string>& problems;
            const ShowDocument& document;

            static std::string calledOf (const juce::ValueTree& node, const std::string& id)
            {
                const auto name = node["name"].toString().toStdString();
                return name.empty() ? id : name;
            }

            static std::string widthWords (int width)
            {
                return width == 1 ? std::string ("mono")
                     : width == 2 ? std::string ("stereo")
                                  : std::to_string (width) + " channels wide";
            }

            void visit (const juce::ValueTree& node)
            {
                if (node.hasType ("Mic"))
                    check (node);

                for (const auto& child : node)
                    visit (child);
            }

            void check (const juce::ValueTree& mic) const
            {
                const auto here = "/Show/.../Mic[" + mic[idProperty].toString().toStdString() + "]";
                const auto inputId = mic["input"].toString().toStdString();
                const auto channelId = mic["channel"].toString().toStdString();

                if (inputId.empty())
                    problems.push_back (here + ": takes no input - pick one of the show's named inputs,"
                                               " or it plays nothing");

                if (channelId.empty())
                    problems.push_back (here + ": plays through no FX rack - pick one, or it plays"
                                               " nothing");

                const auto channel = channelId.empty() ? juce::ValueTree() : document.findById (channelId);

                if (! channel.isValid() || ! channel.hasType ("Channel"))
                    return;

                const auto called = calledOf (channel, channelId);

                if (channel.getProperty ("access", "exclusive").toString() == "shared")
                    problems.push_back (here + ": plays through " + called + ", a shared channel - a mic"
                                               " cue holds its channel alone, so it fails when it is"
                                               " fired (bad-channel)");

                const auto input = inputId.empty() ? juce::ValueTree() : document.findById (inputId);

                if (! input.isValid() || ! input.hasType ("Input"))
                    return;

                /*  WHAT A CLASS TAKES IN, which is the first half of its name:
                    mono and mono-to-stereo take one channel, stereo takes two
                    (PRD §3.9e). */
                const auto width = static_cast<int> (input.getProperty ("width", 1));
                const auto channelClass = channel.getProperty ("class", "mono").toString().toStdString();
                const auto takes = channelClass == "stereo" ? 2 : 1;

                if (width != takes)
                    problems.push_back (here + ": takes " + calledOf (input, inputId) + ", "
                                          + widthWords (width) + ", through " + called + ", which"
                                            " takes " + widthWords (takes) + " - so it fails when it"
                                            " is fired (bad-width)");
            }
        };

        Mics { problems, *this }.visit (showNode);

        /*  A VIDEO CUE ON NO CANVAS (Phase 8a, namespace draft 35): it runs and
            shows nothing, which is what an empty canvas row means and not what
            anybody wrote it for. A canvas that is not in the show, or is not a
            canvas, is the `refers` check's above. A warning, as every one here
            is: the repair is picking a canvas from a menu. */
        struct Videos
        {
            std::vector<std::string>& problems;
            const ShowDocument& document;

            void visit (const juce::ValueTree& node) const
            {
                /*  A SOUND HELD BACK THAT IS NOT THERE (namespace draft 70, AOS):
                    a still, a fill, a capture, or a movie with no sound locked to
                    it. Not refused, since the source may change under it. */
                if (node.hasType ("Video") && node["delay"].toString() == "sound"
                      && (node["source"].toString() != "movie" || document.soundsLockedTo (node).empty()))
                    problems.push_back ("/Show/.../Video[" + node[idProperty].toString().toStdString()
                                          + "]/@delay: sound, and no sound is locked to it - nothing to delay");

                if (node.hasType ("Video") && node["canvas"].toString().isEmpty())
                    problems.push_back ("/Show/.../Video[" + node[idProperty].toString().toStdString()
                                          + "]: is laid onto no canvas - pick one, or it shows nothing");

                /*  A TEXT CUE WITH NO WORDS, or more than a slide's worth
                    (namespace draft 61, AKM): the first shows nothing, the
                    second is cut at 4096 bytes. */
                if (node.hasType ("Video") && node["source"].toString() == "text")
                {
                    const auto words = node["words"].toString().toStdString();
                    const auto here = "/Show/.../Video[" + node[idProperty].toString().toStdString() + "]";

                    if (words.find_first_not_of (" \t\r\n") == std::string::npos)
                        problems.push_back (here + ": a text cue with no words shows nothing");
                    else if (words.size() >= video::wordsBytes)
                        problems.push_back (here + ": its words are longer than a slide's worth, 4096 bytes"
                                                   " - the rest is not shown");

                    /*  A `{` THAT BEGINS NO BLANK (61, AKM): shown as written,
                        which is seldom what was meant. */
                    if (video::hasLooseBrace (words))
                        problems.push_back (here + ": a { in its words begins no field - it is shown as written;"
                                                   " a field is {name}, letters, digits, - and _, and {{ is a brace");
                }

                /*  A BLUR CUE THROUGH AN INSERT (61, AKN): it shows no picture of
                    its own, so there is nothing to send. */
                if (node.hasType ("Video") && node["source"].toString() == "blur"
                      && node["videoInsert"].toString().isNotEmpty())
                    problems.push_back ("/Show/.../Video[" + node[idProperty].toString().toStdString()
                                          + "]: a blur cue has no picture of its own to send through an insert"
                                            " - the insert is passed over");

                for (const auto& child : node)
                    visit (child);
            }
        };

        Videos { problems, *this }.visit (showNode);

        /*  A FADE ON A SPEED THAT HAS NO SPEED TO MOVE (namespace draft §22.6,
            EC), and a fade that moves nothing at all.

            Only a media cue plays a file at a speed. A group's level is a trim
            its members add, and a speed trim would be a factor each of them
            multiplied by - a proposal, not a rule to read into §4.12; a mic cue
            has no file, and a DCA no sound of its own. So `rateOn` on a fade
            aimed at any of them moves nothing when it runs, and this is where
            somebody finds out why. A fade with both switches off is the same
            surprise from the other side: its run ends the moment it starts.

            WARNINGS AND NOT REFUSALS, as every one here is: the show plays,
            and the fade does what it says. */
        struct SpeedFades
        {
            std::vector<std::string>& problems;
            const ShowDocument& document;

            void visit (const juce::ValueTree& node)
            {
                if (node.getType().toString() == "Fade")
                {
                    const auto id = node[idProperty].toString().toStdString();
                    const auto read = [this, &id] (const char* name)
                    {
                        return document.getAttribute ("/godot/cue/" + id + "/" + name)
                                 .value_or (std::string {});
                    };

                    const auto here = "/Show/.../Fade[" + id + "]";
                    const auto levelOn = read ("levelOn") != "false";
                    const auto rateOn = read ("rateOn") == "true";
                    const std::string what = levelOn ? "only the level moves" : "the fade moves nothing";

                    /*  NOR ANYTHING ELSE OF ITS TARGET'S (proofread 2026-12-28): its
                        sends and their places, its EQ and dynamics, its plugins'
                        numbers (§26), a picture's (§94). Asked of the level and the
                        speed alone, a fade that moves a send was said to do nothing.
                        A DCA has none of them. */
                    const auto movesMore = read ("dca").empty()
                                             && (! read ("sends").empty() || ! read ("places").empty() || ! read ("eq").empty()
                                                   || ! read ("dyn").empty() || ! read ("fx").empty() || ! read ("video").empty());

                    if (! levelOn && ! rateOn && ! movesMore)
                        problems.push_back (here + "/@levelOn: off, and so is @rateOn - the fade moves"
                                                   " neither the level nor the speed, and ends the moment"
                                                   " it starts");
                    else if (rateOn && ! read ("dca").empty())
                        problems.push_back (here + "/@rateOn: on, and the fade moves a DCA - a DCA has"
                                                   " no speed, so " + what);
                    else if (rateOn)
                    {
                        const auto targetId = read ("target");
                        const auto target = document.findById (targetId);
                        const auto kind = target.isValid() ? target.getType().toString().toLowerCase().toStdString()
                                                           : std::string {};

                        //  A target this show does not contain is the References visitor's.
                        if (! kind.empty() && kind != "media")
                            problems.push_back (here + "/@rateOn: on, and \"" + targetId + "\" is "
                                                  + (std::string ("aeiou").find (kind.front()) != std::string::npos
                                                       ? "an " : "a ")
                                                  + kind + " cue - only a media cue plays at a speed, so "
                                                  + what);
                    }
                }

                /*  AND TIMESTRETCH ON A CUE WITH MORE THAN ONE RANGE (§22.12). The
                    passes of a range are seamless since its loop sits below the
                    stretcher; but each range is a slot of its own, and the next
                    one's stretcher is primed as it begins, on the audio thread -
                    a long block, which a small block or a busy machine may not
                    absorb - and away from speed one the two stretchers meet out
                    of phase, a click. Varispeed ranges are seamless. */
                if (node.getType().toString() == "Media"
                      && document.getAttribute ("/godot/cue/" + node[idProperty].toString().toStdString()
                                                  + "/rateMode").value_or (std::string {}) == "timestretch")
                {
                    auto ranges = 0;

                    for (const auto& child : node)
                        if (child.hasType (juce::Identifier ("Range")))
                            ++ranges;

                    if (ranges > 1)
                        problems.push_back ("/Show/.../Media[" + node[idProperty].toString().toStdString()
                                              + "]/@rateMode: timestretch, and the cue plays " + std::to_string (ranges)
                                              + " ranges - each range after the first starts a stretcher of its own,"
                                                " which on a small block or a busy machine can be heard as a short gap"
                                                " at the boundary, and away from speed one as a click; the passes of a"
                                                " range are seamless, and in varispeed so are its boundaries");
                }

                /*  AN EDIT SOURCE WITH NO SECTIONS (namespace draft §55): a
                    frozen edit is its sections, kept for Unfreeze, and a
                    bounce somebody pointed a cue at by hand has nothing to
                    unfreeze to. The cue plays; Unfreeze would be a swap of
                    names and nothing else, which is worth saying. */
                if ((node.getType().toString() == "Media" || node.getType().toString() == "Video")
                      && ! node[juce::Identifier ("editSource")].toString().isEmpty()
                      && ! node.getChildWithName (juce::Identifier ("Section")).isValid())
                    problems.push_back ("/Show/.../" + node.getType().toString().toStdString() + "[" + node[idProperty].toString().toStdString()
                                          + "]/@editSource: names \"" + node[juce::Identifier ("editSource")].toString().toStdString()
                                          + "\" and the cue has no sections - nothing is frozen, so Unfreeze"
                                            " would only point the cue back at that file");

                for (const auto& child : node)
                    visit (child);
            }
        };

        SpeedFades { problems, *this }.visit (showNode);

        /*  AND A MOUNT THAT SAYS ITS NODES MAY BE WRITTEN EARLY BUT CANNOT BE
            ASKED WHAT THEY HELD.

            §13.1 makes anticipation conditional on being able to take it back,
            and taking a write back means putting the old value there - which
            needs the old value, which needs a read. A mount marked
            `anticipatable` with `readback` of `none` has told Go.dot that an
            early write is safe and given it no way to undo one, so nothing on
            it is ever pre-sent and every cue aimed at it runs at entry.

            A WARNING AND NOT A REFUSAL, because the show is complete and
            correct: what it loses is a saved moment, not a sound. It is worth
            saying out loud because the two attributes are set in different
            places and one of them is doing nothing. */
        const auto mounts = showNode.getChildWithName (juce::Identifier ("Mounts"));

        for (const auto& mount : mounts)
        {
            if (mount.getType().toString() != "Mount")
                continue;

            const auto anticipatable =
                mount.hasProperty (juce::Identifier ("anticipatable"))
                  && static_cast<bool> (mount[juce::Identifier ("anticipatable")]);

            if (! anticipatable)
                continue;

            const auto readback = mount.hasProperty (juce::Identifier ("readback"))
                                    ? mount[juce::Identifier ("readback")].toString().toStdString()
                                    : std::string ("none");

            if (readback == "oscquery")
                continue;

            problems.push_back ("/Show/.../Mount["
                                  + mount[idProperty].toString().toStdString()
                                  + "]/@anticipatable: says its nodes may be written ahead of a"
                                    " GO, but @readback is \"" + readback
                                  + "\" - so nothing can be read back to restore, and nothing"
                                    " will be pre-sent");
        }

        /*  AND TWO OUTPUTS SHARING AN INTERFACE CHANNEL.

            The four layout commands keep `Bus/@firstChannel` packed, so a show
            written through them never reaches this. A show written by hand
            can, and an overlap is the one that matters: the same interface
            channel summing two different mixes, which nobody hears until the
            night and nothing else in the file would ever mention.

            A GAP IS NOT REPORTED, deliberately. Outputs that start above where
            the ones before them end are a RIG, not a fault -
            `tests/fixtures/bundles/slots` feeds a processor from channel 9
            upward and a foldback from 1, because that is how the box is wired
            - and the layout commands preserve exactly that by moving the
            channels into the interface patch before anything is repacked
            (`document/OutputLayout.h`). Warning about it would put a line in
            front of every designer who ever left room on their interface.

            A WARNING AND NOT A REFUSAL, for the reason every other one here is
            one: yesterday's saved show has to open tomorrow, and an overlap
            still plays - loudly. */
        {
            /*  IN CHANNEL ORDER, not document order - `busNodes` sorts, and
                asking this of the file's own order would report an overlap
                wherever somebody had simply written the outputs out of
                sequence, which is not a fault at all. */
            const auto outputs = busNodes();

            const auto startOf = [this] (const std::string& busId)
            {
                const auto text = getAttribute ("/godot/bus/" + busId + "/firstChannel");
                return text.has_value() ? juce::String (*text).getIntValue() : 0;
            };

            const auto widthOf = [this] (const std::string& busId)
            {
                const auto text = getAttribute ("/godot/bus/" + busId + "/width");
                return text.has_value() ? juce::String (*text).getIntValue() : 1;
            };

            /*  AGAINST THE FURTHEST ANY EARLIER OUTPUT REACHES, not only the
                one before (audit 2026-12-02): two narrow outputs inside one
                wide one were both inside it, and only the first was said. */
            std::string widestId;
            auto ends = 0;

            for (std::size_t at = 0; at < outputs.size(); ++at)
            {
                const auto id = outputs[at][idProperty].toString().toStdString();

                if (at > 0 && startOf (id) < ends)
                    problems.push_back (
                        "/Show/Audio/Bus[" + id + "]/@firstChannel: starts at "
                          + std::to_string (startOf (id)) + ", inside \"" + widestId
                          + "\", which runs to " + std::to_string (ends - 1)
                          + " - so both are summed onto the same interface channels. The output"
                            " list keeps outputs packed; this one was written by hand");

                if (at == 0 || startOf (id) + widthOf (id) > ends)
                {
                    ends = startOf (id) + widthOf (id);
                    widestId = id;
                }
            }
        }

        /*  ONE DEVICE PER CUE (namespace draft 45, YV, the author's pick): a
            further message of an OSC cue under another device than the cue's
            own address. A WARNING, never a load refusal, for the reason a
            dangling pointer is one: retargeting a cue moves its messages in one
            set of writes taken one at a time, so the door cannot hold the rule,
            and a show the door let through must open again. The run fails at
            GO with `several-devices`; this says so before then. */
        {
            std::vector<std::string> prefixRows;

            for (const auto& container : showNode)
                if (container.hasType ("Mounts"))
                    for (const auto& mount : container)
                        prefixRows.push_back (mount[juce::Identifier ("prefix")].toString().toStdString());

            const auto deviceOf = [&prefixRows] (const std::string& address)
            {
                std::size_t best = 0;
                int owner = -1;

                for (std::size_t n = 0; n < prefixRows.size(); ++n)
                    if (const auto length = tree::prefixMatchLength (address, prefixRows[n]); length > best)
                    {
                        best = length;
                        owner = static_cast<int> (n);
                    }

                return owner;
            };

            const std::function<void (const juce::ValueTree&)> visit = [&] (const juce::ValueTree& node)
            {
                if (node.hasType ("Osc"))
                {
                    const auto device = deviceOf (node[juce::Identifier ("address")].toString().toStdString());

                    for (const auto& child : node)
                    {
                        if (! child.hasType ("Message"))
                            continue;

                        const auto address = child[juce::Identifier ("address")].toString().toStdString();

                        if (deviceOf (address) != device)
                            problems.push_back ("/Show/.../Osc[" + node[idProperty].toString().toStdString()
                                                  + "]/Message[" + child[idProperty].toString().toStdString()
                                                  + "]: \"" + address + "\" is under another device than the"
                                                    " cue's own address - a cue talks to one device, and this"
                                                    " one fails at GO");
                    }

                    return;
                }

                for (const auto& child : node)
                    visit (child);
            };

            visit (showNode);
        }

        /*  TIMECODE THAT WILL NOT GO WHERE IT SHOULD (namespace draft §59), each
            said before the show rather than heard during it, and each a WARNING:
            the show plays, and the repair is a choice in a menu.

            An LTC output wider than one channel - the code replaces one
            channel's content, and an LTC cue fired onto a wider output fails
            as `bad-route` (AHI, AHR). A cue's sound routed onto the LTC output
            - the code replaces it there, so the sound is never heard where it
            was sent (AHI). An MTC port a control surface uses - a surface's
            port is never held, so a backup would send its MTC twice (AHX). An
            MTC port MIDI cues send SysEx on - a quarter frame waits behind a
            whole SysEx message (AHQ). And a start the show's rate lacks - read
            as the next label there is when the cue runs (AHF), which is worth
            knowing before a desk is programmed against the one written. */
        {
            const auto read = [this] (const char* row)
            {
                return getAttribute (std::string ("/godot/sync/") + row).value_or (std::string {});
            };

            const auto ltcOut = read ("ltcOut");
            const auto mtcOut = read ("mtcOut");
            const auto rate = timecode::rateFromWord (read ("frameRate")).value_or (timecode::Rate::fps25);

            if (! ltcOut.empty())
                if (const auto bus = findById (ltcOut); bus.isValid() && bus.hasType ("Bus"))
                {
                    const auto width = juce::String (getAttribute ("/godot/bus/" + ltcOut + "/width")
                                                       .value_or (std::string ("1"))).getIntValue();

                    if (width > 1)
                        problems.push_back ("/Show/Sync/@ltcOut: names \"" + ltcOut + "\", which is "
                                              + std::to_string (width) + " channels wide - LTC plays on one"
                                                " channel, so an LTC cue fails when it is fired (bad-route)");
                }

            /*  The ports each surface is reached through, space-separated. */
            std::vector<std::string> surfacePorts;

            for (const auto& surface : showNode.getChildWithName ("Surfaces"))
            {
                std::istringstream words (surface["ports"].toString().toStdString());

                for (std::string word; words >> word;)
                    surfacePorts.push_back (word);
            }

            if (! mtcOut.empty()
                  && std::find (surfacePorts.begin(), surfacePorts.end(), mtcOut) != surfacePorts.end())
                problems.push_back ("/Show/Sync/@mtcOut: names \"" + mtcOut + "\", a port a control surface"
                                      " uses - a surface's port is never held, so a backup following this"
                                      " machine would send its MTC as well; give MTC a port of its own");

            bool sysexOnMtc = false;

            const std::function<void (const juce::ValueTree&)> visit = [&] (const juce::ValueTree& node)
            {
                const auto here = [&node]
                {
                    return "/Show/.../" + node.getType().toString().toStdString() + "["
                             + node[idProperty].toString().toStdString() + "]";
                };

                if (! ltcOut.empty())
                {
                    if (node.hasProperty ("directOut") && node["directOut"].toString().toStdString() == ltcOut)
                        problems.push_back (here() + "/@directOut: names \"" + ltcOut + "\", the output LTC"
                                                     " plays on - the code replaces what is sent there, so this"
                                                     " sound is never heard on it");

                    if ((node.hasType ("Route") || node.hasType ("Send"))
                          && node["bus"].toString().toStdString() == ltcOut)
                        problems.push_back (here() + "/@bus: names \"" + ltcOut + "\", the output LTC plays"
                                                     " on - the code replaces what is sent there, so this sound"
                                                     " is never heard on it");
                }

                if (! mtcOut.empty() && node.hasType ("Midi")
                      && node["port"].toString().toStdString() == mtcOut
                      && getAttribute ("/godot/cue/" + node[idProperty].toString().toStdString() + "/type")
                           .value_or (std::string {}) == "sysex")
                    sysexOnMtc = true;

                /*  A FADE ON A MESSAGE WHOSE SECOND BYTE IS NO VALUE (namespace
                    draft §100): a note, a program, a sysex is sent once, and
                    its fade does nothing. */
                if (node.hasType ("Midi") && node.hasProperty ("fadeTo") && node["fadeTo"].toString().getIntValue() >= 0)
                {
                    const auto type = getAttribute ("/godot/cue/" + node[idProperty].toString().toStdString() + "/type")
                                        .value_or (std::string ("noteOn"));

                    if (type != "controlChange" && type != "aftertouch" && type != "channelPressure" && type != "pitchBend")
                        problems.push_back (here() + "/@fadeTo: a " + type + " has no value to fade - it is sent once, "
                                                     "and the fade does nothing");
                }

                if (node.hasType ("Timecode"))
                    if (const auto label = timecode::parseLabel (node["from"].toString().toStdString());
                        label.has_value() && timecode::normalise (*label, rate) != *label)
                        problems.push_back (here() + "/@from: " + timecode::formatLabel (*label, rate)
                                              + " is not a label at " + std::string (timecode::wordOf (rate))
                                              + " frames a second, so the code starts at the next one there is, "
                                              + timecode::formatLabel (timecode::normalise (*label, rate), rate, true));

                for (const auto& child : node)
                    visit (child);
            };

            //  The cues, and what they carry: a route and a send are a cue's children.
            visit (showNode.getChildWithName ("Lists"));

            if (sysexOnMtc)
                problems.push_back ("/Show/Sync/@mtcOut: names \"" + mtcOut + "\", a port MIDI cues send"
                                      " SysEx on - a quarter frame waits behind a whole SysEx message, which"
                                      " a reader sees as the code stumbling; give MTC a port of its own");

            /*  TIME GROUPS THAT WILL NOT HEAR THEIR CODE, OR MEMBERS IT WILL NOT
                START (namespace draft §60), each a WARNING for the reason the
                ones above are: the show plays, and the repair is a choice.

                An input or a port the incoming code is not on: none named for
                a group that reads it (never for the wall clock, which is
                always there); an LTC input wider than one channel - the code
                is read on one (AIM); an MTC port a control surface uses - what
                arrives there is the surface's - or the port MTC leaves on,
                where Go.dot would chase its own code. A member with no time,
                which never starts, or with one that does not read under its
                group's source - the source changed after it was written, which
                the door lets stand (AIL). And a member whose chase decides how
                its voice changes speed against what its own speed mode says
                (AIU): the chase wins, and the designer should know. */
            const auto ltcIn = read ("ltcIn");
            const auto mtcIn = read ("mtcIn");

            if (! ltcIn.empty())
                if (const auto input = findById (ltcIn); input.isValid() && input.hasType ("Input"))
                {
                    const auto width = juce::String (getAttribute ("/godot/input/" + ltcIn + "/width")
                                                       .value_or (std::string ("1"))).getIntValue();

                    if (width > 1)
                        problems.push_back ("/Show/Sync/@ltcIn: names \"" + ltcIn + "\", which is "
                                              + std::to_string (width) + " channels wide - LTC is read on one"
                                                " channel; give it an input of its own, one channel wide");
                }

            if (! mtcIn.empty()
                  && std::find (surfacePorts.begin(), surfacePorts.end(), mtcIn) != surfacePorts.end())
                problems.push_back ("/Show/Sync/@mtcIn: names \"" + mtcIn + "\", a port a control surface"
                                      " uses - what arrives there is the surface's; give MTC a port of its own");

            if (! mtcIn.empty() && mtcIn == mtcOut)
                problems.push_back ("/Show/Sync/@mtcIn: names \"" + mtcIn + "\", the port MTC leaves on"
                                      " (mtcOut) - a time group reading it would chase Go.dot's own code;"
                                      " give the incoming code a port of its own");

            const std::function<void (const juce::ValueTree&)> timed = [&] (const juce::ValueTree& node)
            {
                if (isTimeGroup (node))
                {
                    const auto groupId = node[idProperty].toString().toStdString();
                    const auto source = timeSourceOf (node);

                    if ((source == "ltc" && ltcIn.empty()) || (source == "mtc" && mtcIn.empty()))
                        problems.push_back ("/Show/.../Group[" + groupId + "]/@timeSource: " + source
                                              + ", and sync/" + source + "In names "
                                              + (source == "ltc" ? "no input" : "no port")
                                              + " it comes in on - the group arms and none of its members"
                                                " starts");

                    for (const auto& member : node)
                    {
                        const auto element = member.getType().toString().toStdString();

                        if (ShowDocument::ownerForElement (element) != "cue")
                            continue;

                        const auto memberId = member[idProperty].toString().toStdString();
                        const auto here = "/Show/.../" + element + "[" + memberId + "]";
                        const auto at = member["at"].toString().toStdString();

                        if (at.empty())
                            problems.push_back (here + "/@at: empty - a member of a time group with no time"
                                                       " to start at never starts");
                        else if (! readMemberTime (at, source).has_value())
                            problems.push_back (here + "/@at: \"" + at + "\" is not "
                                                  + (source == "clock" ? "a time of day, HH:MM:SS, which"
                                                                       : "a timecode label, HH:MM:SS:FF, which")
                                                  + " its group reads "
                                                  + (source == "clock" ? std::string ("the wall clock")
                                                                       : (source == "ltc" ? std::string ("LTC")
                                                                                          : std::string ("MTC")))
                                                  + " in - it never starts until its time is written again");

                        /*  NO WARNING FOR A CHASE AGAINST THE CUE'S SPEED MODE (AIU):
                            the chase decides how the sound changes speed, and a
                            speed mode left at its default reads varispeed, so a
                            warning here would be said of every timestretch chaser
                            nobody gave a speed mode. The window shows which one
                            governs (TG.10). */
                    }
                }

                for (const auto& child : node)
                    timed (child);
            };

            timed (showNode.getChildWithName ("Lists"));
        }

        return problems;
    }

    bool ShowDocument::holdsTimeGroupOn (std::string_view source) const
    {
        /*  EVERY GROUP, AT ANY DEPTH: a time group may stand in a manual
            sequence, in a Persistent section, or deep in either - wherever GO
            or the section can arm it - and one is enough. */
        const std::function<bool (const juce::ValueTree&)> holds = [&] (const juce::ValueTree& node)
        {
            if (isTimeGroup (node) && timeSourceOf (node) == source)
                return true;

            for (const auto& child : node)
                if (holds (child))
                    return true;

            return false;
        };

        return holds (showNode.getChildWithName ("Lists"));
    }
}

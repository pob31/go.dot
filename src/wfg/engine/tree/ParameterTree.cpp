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

#include <wfg/engine/tree/ParameterTree.h>

#include <wfg/engine/net/SscV2.h>

#include <wfg/engine/cue/TextFields.h>
#include <wfg/engine/video/Blanks.h>

#include <wfg/engine/serial/SerialTable.h>
#include <wfg/engine/tree/PresetTable.h>

#include <cstdlib>

namespace wfg::tree
{
    namespace
    {
        /*  THE NEWER VERSION OF A DEVICE'S PRESET, when one is installed
            (namespace draft §57, AFO): `<slug>@<version>` against the table,
            or nothing - for a device made by hand, a preset gone from the
            folder, or the same version. */
        std::string newerPresetFor (const PresetTable* presets, const std::string& fromPreset)
        {
            const auto at = fromPreset.find ('@');

            if (presets == nullptr || at == std::string::npos)
                return {};

            const auto slug = fromPreset.substr (0, at);
            const auto version = std::atoi (fromPreset.c_str() + at + 1);
            const auto* installed = presets->find (slug);

            if (installed == nullptr || ! installed->usable() || installed->version <= version)
                return {};

            return slug + "@" + std::to_string (installed->version);
        }
    }
}

#include <wfg/engine/cue/TakeTable.h>
#include <wfg/engine/cue/CurveTable.h>
#include <wfg/engine/cue/LaneTable.h>
#include <wfg/engine/cue/LaneCommands.h>
#include <wfg/engine/cue/SendRides.h>
#include <wfg/engine/cue/ParamLanes.h>
#include <wfg/engine/cue/InsertChain.h>
#include <wfg/engine/cue/SendPlacement.h>
#include <wfg/engine/cue/FxRows.h>
#include <wfg/engine/cue/ShowWalk.h>
#include <wfg/engine/cue/Override.h>
#include <wfg/engine/cue/AutoName.h>
#include <wfg/engine/cue/PlayedMedia.h>
#include <wfg/engine/cue/Preparedness.h>
#include <wfg/engine/cue/TriggerIndex.h>

#include <wfg/engine/midi/MidiService.h>
#include <wfg/engine/midi/PortTable.h>
#include <wfg/engine/cue/LiveEdits.h>
#include <wfg/engine/surface/SurfaceTable.h>
#include <wfg/engine/cue/DcaTable.h>

#include <wfg/engine/cue/Solver.h>

#include <cctype>

#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/Schema.h>
#include <wfg/engine/document/Sequence.h>

#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/video/Movie.h>
#include <wfg/engine/clock/TickClock.h>
#include <wfg/engine/audio/Timbre.h>
#include <wfg/engine/video/Conversion.h>
#include <wfg/engine/video/FfmpegInstall.h>
#include <wfg/engine/video/DcaOpacity.h>
#include <wfg/engine/video/VideoHost.h>

#include <algorithm>
#include <cmath>
#include <initializer_list>
#include <numeric>
#include <set>
#include <sstream>
#include <string_view>
#include <utility>

namespace wfg::tree
{
    namespace
    {
        const juce::Identifier idProperty { "id" };

        constexpr std::string_view rootAddress = "/";
        constexpr std::string_view godot = "/godot";

        /*  The rows a surface's page publishes (2026-09-25), which the runtime
            half carries and the document half must therefore skip: two halves
            publishing one address is a duplicate `find` answers arbitrarily.
            And a Stream Deck's keys (namespace draft §95), which move with no
            command for the same reason a page does. */
        bool isPageRow (const std::string& name) noexcept
        {
            return name == "page" || name == "pageIndex" || name == "pageCount" || name == "edited"
                || name == "moves" || name == "keys";
        }

        Access accessFor (doc::Access access) noexcept
        {
            switch (access)
            {
                case doc::Access::read:      return Access::read;
                case doc::Access::write:     return Access::write;
                case doc::Access::readWrite: return Access::readWrite;
            }

            return Access::read;
        }

        Kind kindFor (doc::Kind kind) noexcept
        {
            switch (kind)
            {
                case doc::Kind::state: return Kind::state;
                case doc::Kind::event: return Kind::event;
            }

            return Kind::state;
        }

        /*  A document value as the wire carries it.

            Through the schema's own parser rather than reading the property
            directly, so the tree and the file agree about what a value IS by
            construction: the canonical text is the one representation both go
            through. The type tag decides f from d, since the table says which
            width a number travels at and OSC has no single "number". */
        std::optional<osc::Value> toOscValue (const doc::Attribute& attribute,
                                              const std::string& text)
        {
            doc::Value parsed;

            if (! doc::Schema::parseValue (attribute, text, parsed).ok)
                return std::nullopt;

            /*  Switched on the TABLE'S TYPE TAG, not on the parsed value's
                type, and the difference is not cosmetic. doc::Value has one
                integer, so a row declared `h` and a row declared `i` both parse
                to the same thing - and the tick index, which is `h` because it
                counts to more than two billion, would go on the wire as an
                int32 and wrap after about five hundred days of running.

                The table says how wide a value travels. This is the only place
                that has to know it, and it reads the declaration rather than
                guessing from the value. */
            switch (attribute.oscTypeTag())
            {
                case 's': return osc::Value::string (parsed.getString());
                case 'i': return osc::Value::int32 (static_cast<std::int32_t> (parsed.getInteger()));
                case 'h': return osc::Value::int64 (parsed.getInteger());
                case 'f': return osc::Value::float32 (static_cast<float> (parsed.getNumber()));
                case 'd': return osc::Value::float64 (parsed.getNumber());
                case 'T': return osc::Value::boolean (parsed.getBoolean());

                default:
                    /*  A blob, or a tag nothing declares. Returning nothing
                        keeps the node valueless, which is at least honest about
                        what the tree knows. */
                    return std::nullopt;
            }
        }

        /*  The tokens of a list attribute, which is XSD's list lexical form:
            values separated by whitespace, leading and trailing ignored, and an
            empty string is zero values rather than one empty one. */
        std::vector<std::string> splitList (const std::string& text)
        {
            std::vector<std::string> out;
            std::size_t i = 0;

            while (i < text.size())
            {
                while (i < text.size() && std::isspace (static_cast<unsigned char> (text[i])) != 0)
                    ++i;

                const auto start = i;

                while (i < text.size() && std::isspace (static_cast<unsigned char> (text[i])) == 0)
                    ++i;

                if (i > start)
                    out.push_back (text.substr (start, i - start));
            }

            return out;
        }

        /*  Every value the attribute holds: one for a scalar, one per element
            for a list, and none at all when the text does not parse.

            A LIST THAT FAILS ANYWHERE PUBLISHES NOTHING, rather than the
            elements that happened to parse. Half a routing matrix is not a
            smaller routing matrix, it is a different one, and a client given
            three of four gains has been told something untrue about where a cue
            goes. The document validator refuses such a file at load; this is
            the same answer one layer up. */
        std::vector<osc::Value> toOscValues (const doc::Attribute& attribute,
                                             const std::string& text)
        {
            if (! attribute.isList())
            {
                if (auto single = toOscValue (attribute, text))
                    return { *single };

                return {};
            }

            std::vector<osc::Value> out;

            for (const auto& token : splitList (text))
            {
                auto element = toOscValue (attribute, token);

                if (! element.has_value())
                    return {};

                out.push_back (*element);
            }

            return out;
        }

        Node makeContainer (std::string address)
        {
            Node node;
            node.address = std::move (address);
            node.kind = Kind::container;
            node.access = Access::none;
            return node;
        }

        /*  THE SHAPE OF A NODE NO ROW DESCRIBES - a command, a plugin's
            parameter, a scan's reading - which says one sentence and leaves
            everything else as a container's. Made per call: the callers that
            run every tick keep theirs in a function-local static. */
        std::shared_ptr<const NodeShape> describedAs (std::string description)
        {
            auto shape = std::make_shared<NodeShape>();
            shape->description = std::move (description);
            return shape;
        }

        /*  AN ADDRESS MADE FROM ITS PIECES IN ONE ALLOCATION, where a chain of
            `+` makes a string a piece (§31.5): what the rows published for every
            cue on every tick are addressed with. */
        std::string pathOf (std::initializer_list<std::string_view> pieces)
        {
            std::size_t length = 0;

            for (const auto piece : pieces)
                length += piece.size();

            std::string path;
            path.reserve (length);

            for (const auto piece : pieces)
                path.append (piece);

            return path;
        }

        /*  WHAT A NODE MADE FROM ONE ROW SAYS ABOUT ITSELF: the description,
            the range, the unit, the enumeration and all four GODOT
            declarations, from the row and nowhere else - so there is no
            second place for any of it to be wrong. */
        std::shared_ptr<NodeShape> makeShape (const doc::AttributeRow& row)
        {
            auto shape = std::make_shared<NodeShape>();
            shape->description = std::string (row.description);
            shape->plain = std::string (row.plain);
            shape->refers = std::string (row.refers);

            shape->hasMinimum = row.hasMin;
            shape->minimum = row.minimum;
            shape->hasMaximum = row.hasMax;
            shape->maximum = row.maximum;
            shape->unit = std::string (row.unit);

            for (std::size_t i = 0; i < row.numEnumValues; ++i)
                shape->enumValues.push_back (std::string (row.enumValues[i]));

            shape->rateCap = row.rateCap;
            shape->anticipatable = row.anticipatable;
            shape->panic = std::string (row.panic);

            /*  A ROW THAT RESTS AT A VALUE says it in its own type's spelling,
                which the generator has already checked parses (only a single,
                state row may: lists and events take park or snap). Read here as
                the value it is, so the tree publishes a number as a number and
                never the word for one. Every row says `park` today. */
            if (shape->panic != "park" && shape->panic != "snap" && ! row.isList
                  && kindFor (row.kind) == Kind::state)
            {
                /*  The element label is the row's own owner word, as in
                    `makeLeaf`, and for the same reason. */
                shape->panicValues = toOscValues (doc::Attribute { row.owner, &row }, shape->panic);

                if (shape->panicValues.empty())
                {
                    /*  CANNOT HAPPEN, AND LOUD IF IT DOES. `generate-schema.py`
                        refuses a literal the row's own type cannot read, and
                        `DocumentTests` reads every one back - so this is a
                        header edited by hand, or the two readers disagreeing.
                        It asserts, and publishes `park` - the policy that
                        claims least - rather than a value nobody declared. */
                    jassertfalse;
                    shape->panic = "park";
                }
                else
                {
                    shape->panic = "value";
                }
            }

            return shape;
        }

        /*  The values a row's text reads as, one per element of a list: what
            `makeLeaf` publishes. The element label is the row's own owner word.
            Nothing in the value path reads it - parseValue works entirely off
            the row - and passing a document element name here would only
            invite someone to believe otherwise. */
        std::vector<osc::Value> valuesOf (const doc::AttributeRow& row, const std::string& text)
        {
            return toOscValues (doc::Attribute { row.owner, &row }, text);
        }

        /*  WHAT A ROW MAKES OF EVERY NODE OF IT: its shape, and the value its
            default text reads as - most of a show's rows sit at their default,
            and so do most of what the runtime half publishes on a quiet tick,
            so the text is read once rather than on every node of it. */
        struct RowLeaf
        {
            std::shared_ptr<const NodeShape> shape;
            std::vector<osc::Value> defaultValues;
        };

        RowLeaf makeRowLeaf (const doc::AttributeRow& row)
        {
            RowLeaf made;
            auto shape = makeShape (row);

            if (kindFor (row.kind) != Kind::event)
            {
                made.defaultValues = valuesOf (row, std::string (row.defaultText));

                //  And on the shape, so a reader can tell a value left as it came (Node::atDefault).
                shape->defaultValues = made.defaultValues;
                shape->hasDefault = true;
            }

            made.shape = std::move (shape);
            return made;
        }

        /*  EVERY ROW'S SHAPE, MADE ONCE FOR THE PROCESS (2026-10-11, §31.5) and
            shared by every node made from the row from then on. A run's
            forty-odd rows used to copy their descriptions, units, enumerations
            and panic words into fresh strings for every run on every tick, and
            the copying was most of an idle publish in the Debug build. All of
            them at once, on first use, in a function-local static - so two
            trees on two threads (a main and a backup in one test process) may
            both ask, and nothing is written after it is made. */
        const std::vector<RowLeaf>& rowLeaves()
        {
            static const auto made = []
            {
                std::vector<RowLeaf> leaves;
                leaves.reserve (doc::Schema::rowCount());

                for (std::size_t at = 0; at < doc::Schema::rowCount(); ++at)
                    leaves.push_back (makeRowLeaf (doc::Schema::rowAt (at)));

                return leaves;
            }();

            return made;
        }

        /*  A leaf built from one row of the parameter table, plus the text of
            its current value: the address and the value its own, the rest the
            row's shared shape. */
        Node makeLeaf (std::string address, const doc::AttributeRow& row,
                       const std::string& valueText)
        {
            const auto& leaves = rowLeaves();
            const auto at = doc::Schema::rowIndex (row);

            /*  A row that is not the table's - none is, today - is read as it
                comes, with a shape of its own. */
            const auto foreign = at < leaves.size() ? RowLeaf {} : makeRowLeaf (row);
            const auto& leaf = at < leaves.size() ? leaves[at] : foreign;

            Node node;
            node.address = std::move (address);
            node.kind = kindFor (row.kind);
            node.access = accessFor (row.access);
            node.shape = leaf.shape;

            /*  An event has no value at a given time (PRD §3.3), so it is given
                none. A nil or a zero would be an answer to a question that has
                none. */
            /*  A LIST NODE PUBLISHES ONE VALUE PER ELEMENT, and its TYPE
                string grows to match - `ddd` for three gains. That is ordinary
                OSCQuery: TYPE is per node, and a node carrying a run of numbers
                says so the same way a command carrying three arguments does.

                It means the type string of a list node depends on its value,
                which is unusual and worth naming. It is stable in practice:
                `Route/@gains` is C_in x width, and both come from the document,
                so it changes only when the show does. */
            if (node.kind != Kind::event)
            {
                node.values = valueText == row.defaultText ? leaf.defaultValues
                                                           : valuesOf (row, valueText);
                node.typeTags = std::string (node.values.size(), row.oscTypeTag);
            }
            else
            {
                node.typeTags = std::string (1, row.oscTypeTag);
            }

            return node;
        }

        /*  The stored text of an attribute, or its default when the document
            does not carry it - which is the same rule the canonical writer uses
            in the other direction, and the reason a sparse file round-trips. */
        std::string storedText (const doc::Attribute& attribute, const juce::ValueTree& node)
        {
            /*  Through the canonical writer's own formatter, and not through
                juce::var::toString(): that would put a double through JUCE's
                number writer, which loses 46% of them to a round trip
                (measured; the table is in osc/OscValue.cpp). The tree would
                then publish a different number from the one in the file.

                attributeText returns nothing when the node does not carry the
                attribute OR carries exactly its default, which are the same
                thing to a reader - so both fall through to the default here. */
            if (auto text = doc::CanonicalXml::attributeText (attribute, node))
                return *text;

            return std::string (attribute.defaultText());
        }

        /*  The identifiers of a container's members, in order, space-separated.

            `only` narrows it to one element name, which is what a group's
            header and footer need: `order` is the group's MEMBERS and a header
            is not one of them - a client reading `order` is reading the cue
            list, and the two cues that run before and after it are a different
            question with two nodes of their own.

            WHICH CHILD IS A MEMBER IS NO LONGER DECIDED HERE. The predicate
            used to be written out on the line below, and it was the only
            statement of it anywhere - so when the document's `object.move` and
            `cue.create` came to read their index as a position in THIS
            sequence, the choice was to copy it into the door or to lift it out.
            Two copies of one rule is how a publisher and a door come to
            disagree about what a show says, so it lives in
            `document/Sequence.h` and this asks it like anyone else. */
        std::string orderOf (const juce::ValueTree& node, const char* only = nullptr)
        {
            std::string out;

            for (const auto& child : node)
            {
                if (! child.hasProperty (idProperty))
                    continue;

                if (only != nullptr ? child.getType().toString() != only
                                    : ! doc::isSequenceChild (child))
                    continue;

                if (! out.empty())
                    out += ' ';

                out += child[idProperty].toString().toStdString();
            }

            return out;
        }

        /*  The nodes in address order, with every container an address implies
            added once, so nothing has to emit `/godot/cue` by hand and then
            remember to keep it in step with the leaves underneath it.

            `ownedElsewhere` is the small set of containers the OTHER half of
            the snapshot is responsible for. The two halves must not both carry
            an address: `find` searches one and then the other, and a duplicate
            would mean the answer depended on which it happened to look at
            first.

            THE ORDER WORKED OUT ONCE, THEN EACH NODE MOVED ONCE (2026-10-11).
            It runs on every tick over the runtime half and on every applied
            command over the show half, and it was most of a millisecond of an
            idle tick in the Debug build CI runs even once a node was cheap to
            move (§31.5). The positions are sorted, by the addresses they point at
            - a tie keeps the order the nodes were made in, so the answer never
            depends on the sort. The parents are views into the addresses, and
            a node whose parent is the one before it - most of them, sorted -
            adds none, since its ancestors are already wanted; they are looked
            up among the sorted addresses themselves, and the missing ones,
            already in order, are merged into the order. Then one pass moves
            every node into its place and makes every container there.

            AND WHEN THE ADDRESSES ARE THE ONES THE LAST SORT OF THIS HALF WAS
            HANDED, in the order it was handed them, the order is that sort's
            (`memo`): the same addresses made in the same order sort to the same
            place and imply the same containers, so a tick that changed no
            address - most ticks, and every command that left the show's shape
            as it was, a GO among them - pays a comparison of each address with
            its twin rather than a sort. */
        void sortWithContainers (std::vector<Node>& nodes,
                                 const std::vector<std::string>& ownedElsewhere,
                                 bool includeRoot,
                                 TreeSortMemo* memo = nullptr)
        {
            const auto made = nodes.size();

            const auto sameAsBefore = memo != nullptr && memo->valid && memo->root == includeRoot
                                        && memo->made.size() == made && memo->elsewhere == ownedElsewhere
                                        && std::equal (nodes.begin(), nodes.end(), memo->made.begin(),
                                                       [] (const Node& node, const std::string& address)
                                                       {
                                                           return node.address == address;
                                                       });

            std::vector<std::size_t> order;
            std::vector<std::string> missing;

            if (! sameAsBefore)
            {
                order.resize (made);
                std::iota (order.begin(), order.end(), std::size_t { 0 });

                std::sort (order.begin(), order.end(),
                           [&nodes] (std::size_t a, std::size_t b)
                           {
                               const auto compared = nodes[a].address.compare (nodes[b].address);
                               return compared < 0 || (compared == 0 && a < b);
                           });

                std::vector<std::string_view> wanted;
                std::string_view previous;

                for (const auto at : order)
                {
                    std::string_view address { nodes[at].address };
                    auto slash = address.rfind ('/');

                    if (slash == std::string_view::npos || slash == 0)
                        continue;

                    address = address.substr (0, slash);

                    if (address == previous)
                        continue;

                    previous = address;

                    for (;;)
                    {
                        wanted.push_back (address);
                        slash = address.rfind ('/');

                        if (slash == std::string_view::npos || slash == 0)
                            break;

                        address = address.substr (0, slash);
                    }
                }

                if (includeRoot)
                    wanted.push_back (rootAddress);

                std::sort (wanted.begin(), wanted.end());
                wanted.erase (std::unique (wanted.begin(), wanted.end()), wanted.end());

                std::vector<std::string_view> elsewhere (ownedElsewhere.begin(), ownedElsewhere.end());
                std::sort (elsewhere.begin(), elsewhere.end());

                const auto held = [&nodes, &order] (std::string_view address)
                {
                    const auto at = std::lower_bound (order.begin(), order.end(), address,
                                                      [&nodes] (std::size_t position, std::string_view target)
                                                      {
                                                          return std::string_view (nodes[position].address) < target;
                                                      });

                    return at != order.end() && nodes[*at].address == address;
                };

                for (const auto address : wanted)
                    if (! held (address) && ! std::binary_search (elsewhere.begin(), elsewhere.end(), address))
                        missing.emplace_back (address);

                /*  Both in address order, so one pass puts each container -
                    numbered after the nodes made - before the first node that
                    sorts after it. */
                if (! missing.empty())
                {
                    std::vector<std::size_t> merged;
                    merged.reserve (made + missing.size());

                    std::size_t container = 0;

                    for (const auto at : order)
                    {
                        while (container < missing.size() && missing[container] < nodes[at].address)
                            merged.push_back (made + container++);

                        merged.push_back (at);
                    }

                    while (container < missing.size())
                        merged.push_back (made + container++);

                    order = std::move (merged);
                }

                if (memo != nullptr)
                {
                    memo->made.clear();
                    memo->made.reserve (made);

                    for (const auto& node : nodes)
                        memo->made.push_back (node.address);

                    memo->elsewhere = ownedElsewhere;
                    memo->root = includeRoot;
                    memo->order = order;
                    memo->containers = missing;
                    memo->valid = true;
                }
            }

            const auto& placed = sameAsBefore ? memo->order : order;
            const auto& containers = sameAsBefore ? memo->containers : missing;

            std::vector<Node> sorted;
            sorted.reserve (placed.size());

            for (const auto at : placed)
            {
                if (at < made)
                    sorted.push_back (std::move (nodes[at]));
                else
                    sorted.push_back (makeContainer (containers[at - made]));
            }

            nodes = std::move (sorted);
        }

        //======================================================================
        /*  A cue or a group, and everything under it.

            `parentId` and `index` are passed down rather than looked up because
            they are exactly the two derived values the table declares and the
            document refuses to store: the structure already says them. */
        /*  One destination of one media cue, at an address of its own.

            It carries no `parent` or `index` row: a route belongs to exactly
            one cue, which the document says by containment, and it has no
            position anybody can act on. What it needs is a bus and a run of
            coefficients. */
        /*  WHAT THE WALK NEEDS TO SAY HOW WIDE A CUE IS AFTER ITS INSERTS
            (2026-09-26, cue/InsertChain.h): the plugin table and the voice's
            width. Set around a rebuild of the document half, on the one thread
            that rebuilds it - held here rather than passed down every call of
            the walk, which knows nothing else about the machine. */
        struct WalkPlugins
        {
            const plugin::PluginTable* table = nullptr;
            int trackChannels = 2;
        };

        WalkPlugins& walkPlugins()
        {
            static thread_local WalkPlugins held;
            return held;
        }

        /*  WHERE AN OSC CUE'S MESSAGES AND CURVES ARE (namespace draft §88, AUV):
            the half of their own `MessageRows` keeps, set around a rebuild of
            the show's half as the plugins are. Set, the walk leaves a cue's
            Message and Curve children to it and reads the cue's `messages` and
            `curves` rows from it; unset, it makes them itself, as it did. */
        struct WalkBulk
        {
            const MessageRows* rows = nullptr;
        };

        WalkBulk& walkBulk()
        {
            static thread_local WalkBulk held;
            return held;
        }

        const juce::Identifier messageType { "Message" };
        const juce::Identifier curveType { "Curve" };
        const juce::Identifier oscType { "Osc" };

        /*  The set entry a cue's Fx names, and where it sits in the chain: read
            off the document root, which every node can reach. */
        struct SetEntry
        {
            juce::ValueTree element;
            int index = -1;
        };

        /*  THE CHAIN A CUE'S INSERTS NAME: the show's set for a media cue, and
            for a mic cue the rack channel it plays through (Phase 9b, namespace
            draft 18.2) - whose plugins are the same element in its own order.
            Invalid for a mic cue that names no channel, or one the show does
            not have: its inserts then name nothing. */
        juce::ValueTree insertChainOf (const juce::ValueTree& cue)
        {
            const auto audio = cue.getRoot().getChildWithName ("Audio");

            //  An aux's are its own chain (namespace draft §93).
            if (cue.hasType ("Channel"))
                return cue;

            if (! cue.hasType ("Mic"))
                return audio.getChildWithName ("Plugins");

            const auto channelId = cue["channel"].toString();

            if (channelId.isEmpty())
                return {};

            for (const auto rack : audio)
                if (rack.hasType ("Rack"))
                    for (const auto channel : rack)
                        if (channel.hasType ("Channel") && channel[idProperty].toString() == channelId)
                            return channel;

            return {};
        }

        SetEntry setEntryFor (const juce::ValueTree& cue, const std::string& pluginId)
        {
            const auto plugins = insertChainOf (cue);
            auto index = 0;

            for (const auto entry : plugins)
            {
                if (! entry.hasType ("Plugin"))
                    continue;

                if (entry[idProperty].toString().toStdString() == pluginId)
                    return { entry, index };

                ++index;
            }

            return {};
        }

        bool fxIsEnabled (const juce::ValueTree& fx)
        {
            /*  Through the schema: the row's default is true and the canonical
                writer omits a default, and a stored flag is a bool var, not
                the word - both of which the Reader knows. */
            static const cue::Reader schema;
            return schema.flag (fx, "fx", "enabled");
        }

        /*  WHERE AN INSERT STANDS IN ITS CUE'S CHAIN (namespace draft §133,
            stage 4): a media cue's chain is its own, its inserts in the order
            of its Fx children (cue::ownChainOf); a mic cue's and an aux's is
            their channel's, the plugin's place in it. -1 for an insert that
            names nothing of its chain. */
        int chainIndexOf (const juce::ValueTree& cue, const std::string& pluginId)
        {
            if (! cue.hasType ("Media"))
                return setEntryFor (cue, pluginId).index;

            const auto own = cue::ownChainOf (cue);
            const auto at = std::find (own.begin(), own.end(), pluginId);
            return at != own.end() ? static_cast<int> (at - own.begin()) : -1;
        }

        /*  The cue's enabled inserts in CHAIN order, for `media/fx` (pages
            draft §8, item 3). */
        std::string enabledFxInChainOrder (const juce::ValueTree& cue)
        {
            std::vector<std::pair<int, std::string>> found;

            for (const auto child : cue)
            {
                if (! child.hasType ("Fx") || ! fxIsEnabled (child))
                    continue;

                const auto index = chainIndexOf (cue, child["plugin"].toString().toStdString());

                if (index >= 0)
                    found.emplace_back (index, child[idProperty].toString().toStdString());
            }

            std::sort (found.begin(), found.end());
            std::string out;

            for (const auto& [index, fxId] : found)
            {
                if (! out.empty())
                    out += ' ';

                out += fxId;
            }

            return out;
        }

        /*  One insert of one media cue, at an address of its own (Phase 9a). */
        void collectFx (const juce::ValueTree& fx, const std::string& cueId, std::vector<Node>& out,
                        const cue::LiveEdits* live)
        {
            const auto fxId = fx[idProperty].toString().toStdString();

            if (fxId.empty())
                return;

            const auto entry = setEntryFor (fx.getParent(), fx["plugin"].toString().toStdString());
            const auto base = std::string (godot) + "/fx/" + fxId;

            /*  WHAT A LOCKED SHOW IS RIDING on this insert (2026-09-26, the FX
                page): the row publishes the values heard, as a cue's EQ rows
                do, so the plugin's own window and the panel follow a turn. */
            const auto* riding = live != nullptr ? live->fxValuesOf (fxId) : nullptr;

            for (const auto* row : doc::Schema::rowsForOwner ("fx"))
            {
                const doc::Attribute attribute { "Fx", row };
                const auto name = std::string (row->name);
                std::string text;

                if (name == "cue")        text = cueId;
                else if (name == "name")  text = entry.element.isValid() ? entry.element["name"].toString().toStdString() : std::string {};
                else if (name == "index") text = std::to_string (std::max (0, chainIndexOf (fx.getParent(), fx["plugin"].toString().toStdString())));
                else if (name == "problem" && fx.getParent().hasType ("Media"))
                {
                    /*  Why this insert plays its cue dry, off the chain. A mic
                        cue's chain is its channel's, worked out when it sounds
                        (Phase 9b); until then it says nothing here. */
                    const auto cue = fx.getParent();
                    const auto slots = cue::ownChainOf (cue);
                    const auto chain = cue::chainOfCue (cue, walkPlugins().table, walkPlugins().trackChannels);
                    const auto at = std::find (slots.begin(), slots.end(), fx["plugin"].toString().toStdString());

                    if (at != slots.end())
                        text = chain.steps[static_cast<std::size_t> (at - slots.begin())].dryWhy;
                }
                else if (name == "live")
                {
                    if (riding != nullptr)
                        for (const auto& [index, value] : *riding)
                            text += (text.empty() ? "" : " ") + std::to_string (index);
                }
                else if (name == "values" && riding != nullptr)
                {
                    auto values = cue::parseFxValues (storedText (attribute, fx));

                    for (const auto& [index, value] : *riding)
                        values[index] = value;

                    text = cue::formatFxValues (values);
                }
                else                      text = storedText (attribute, fx);

                out.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        void collectRoute (const juce::ValueTree& node, std::vector<Node>& out)
        {
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/route/" + id;

            for (const auto* row : doc::Schema::rowsForOwner ("route"))
            {
                const doc::Attribute attribute { "Route", row };

                out.push_back (makeLeaf (base + "/" + std::string (row->name),
                                         *row, storedText (attribute, node)));
            }
        }

        /*  AN AUX'S OWN SOUND (namespace draft §93): the `sound` rows at its slot
            address - its level, direct out, DCA and EQ as the show holds them,
            and the ids of its sends and inserts - and those sends, inserts and
            routes at their own addresses, as a cue's are. */
        /*  WHICH OF A SEND'S PLACEMENT ROWS ARE HEARD (namespace draft §113):
            the shape of the send, from the cue's channel count and the bus's
            width - a mix bus's `width`, an aux's class - read as the Runner
            reads them. Derived here so a surface page or a mixer strip need
            not work it out again; a bus that has gone is a width of nought,
            and the word is `none`. */
        std::string placementWordFor (const juce::ValueTree& send)
        {
            return cue::placementWordForSend (send);
        }

        void collectAux (const juce::ValueTree& channel, std::vector<Node>& out, const cue::LiveEdits* live)
        {
            const auto id = channel[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/slot/" + id + "/";
            std::string sendIds, fxIds;

            for (const auto& child : channel)
            {
                const auto childId = child[idProperty].toString().toStdString();

                if (child.hasType ("Send"))
                    sendIds += (sendIds.empty() ? "" : " ") + childId;
                else if (child.hasType ("Fx"))
                    fxIds += (fxIds.empty() ? "" : " ") + childId;
            }

            for (const auto* row : doc::Schema::rowsForOwner ("sound"))
            {
                const doc::Attribute attribute { "Channel", row };
                const auto name = std::string (row->name);
                std::string text;

                if (name == "sends")                                   text = sendIds;
                else if (name == "fx")                                 text = fxIds;
                else if (row->persist == doc::Persist::none)           text = std::string (row->defaultText);
                else                                                   text = storedText (attribute, channel);

                out.push_back (makeLeaf (base + name, *row, text));
            }

            for (const auto& child : channel)
            {
                if (child.hasType ("Route"))
                    collectRoute (child, out);
                else if (child.hasType ("Fx"))
                    collectFx (child, id, out, live);
                else if (child.hasType ("Send"))
                {
                    const auto childId = child[idProperty].toString().toStdString();

                    if (childId.empty())
                        continue;

                    for (const auto* row : doc::Schema::rowsForOwner ("send"))
                    {
                        const doc::Attribute attribute { "Send", row };
                        const auto name = std::string (row->name);
                        const auto text = name == "cue"       ? id
                                        : name == "live"      ? std::string ("false")
                                        : name == "placement" ? placementWordFor (child)
                                                              : storedText (attribute, child);

                        out.push_back (makeLeaf (std::string (godot) + "/send/" + childId + "/" + name, *row, text));
                    }
                }
            }
        }

        /*  A RANGE, at a top level address of its own.

            The Route and Trigger precedent again, with one difference that
            matters: a range HAS a position and the position is the playlist.
            So `index` is published beside `cue`, and both are derived - the
            containment says which cue, the sibling order says which pass. A
            stored copy of either could come to disagree with the document, and
            the strip's "3 of 8" would then be a number about nothing. */
        void collectRange (const juce::ValueTree& node, const std::string& cueId,
                           int index, std::vector<Node>& out)
        {
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/range/" + id;

            for (const auto* row : doc::Schema::rowsForOwner ("range"))
            {
                const doc::Attribute attribute { "Range", row };
                const auto name = std::string (row->name);

                const auto text = name == "cue"   ? cueId
                                : name == "index" ? std::to_string (index)
                                                  : storedText (attribute, node);

                out.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        /*  A SECTION OF A SOUND'S EDIT (namespace draft §55), flat at
            /godot/section/<id> as a range is, and like a range positional:
            its index is its place in the edited timeline, counted among
            sections alone, so a Route or a Range between two sections moves
            neither. */
        void collectSection (const juce::ValueTree& node, const std::string& cueId,
                             int index, std::vector<Node>& out)
        {
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/section/" + id;

            for (const auto* row : doc::Schema::rowsForOwner ("section"))
            {
                const doc::Attribute attribute { "Section", row };
                const auto name = std::string (row->name);

                const auto text = name == "cue"   ? cueId
                                : name == "index" ? std::to_string (index)
                                                  : storedText (attribute, node);

                out.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        /*  A MARKER ON A SOUND OR A MOVIE (namespace draft §81), flat at
            /godot/marker/<id> as a range is; its index counted among markers
            alone, in the order they were made. */
        void collectMarker (const juce::ValueTree& node, const std::string& cueId,
                            int index, std::vector<Node>& out)
        {
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/marker/" + id;

            for (const auto* row : doc::Schema::rowsForOwner ("marker"))
            {
                const doc::Attribute attribute { "Marker", row };
                const auto name = std::string (row->name);

                const auto text = name == "cue"   ? cueId
                                : name == "index" ? std::to_string (index)
                                                  : storedText (attribute, node);

                out.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        /*  The identifiers of a sound's sections, in the order of its edited
            timeline (namespace draft §55): the containment read back. */
        std::string sectionsOf (const juce::ValueTree& cue)
        {
            std::string out;

            for (const auto& child : cue)
                if (child.hasType ("Section") && child.hasProperty (idProperty))
                    out += (out.empty() ? "" : " ") + child[idProperty].toString().toStdString();

            return out;
        }

        /*  AN OSC CUE'S FURTHER MESSAGE (namespace draft 45, YP), flat at
            /godot/message/<id> for the Route argument: a client editing one
            message's value writes one node. `cue` and `index` are the
            containment read back - the index counted among messages alone, the
            cue's own address and value being its first. */
        /*  The identifiers of a cue's or a message's curves, space-separated. */
        std::string curvesOf (const juce::ValueTree& node)
        {
            std::string text;

            for (const auto& child : node)
                if (child.hasType ("Curve") && child.hasProperty (idProperty))
                    text += (text.empty() ? "" : " ") + child[idProperty].toString().toStdString();

            return text;
        }

        /*  A CURVE (namespace draft 45), flat at /godot/curve/<id>: its cue and
            its message read back from where it sits - the message empty for a
            curve on the cue's own. Its ride is the runtime half's. */
        void collectCurve (const juce::ValueTree& node, const std::string& cueId,
                           const std::string& messageId, std::vector<Node>& out)
        {
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/curve/" + id;

            for (const auto* row : doc::Schema::rowsForOwner ("curve"))
            {
                if (row->persist == doc::Persist::none && row->name != "cue" && row->name != "message")
                    continue;

                const doc::Attribute attribute { "Curve", row };
                const auto name = std::string (row->name);

                const auto text = name == "cue"     ? cueId
                                : name == "message" ? messageId
                                                    : storedText (attribute, node);

                out.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        void collectMessage (const juce::ValueTree& node, const std::string& cueId,
                             int index, std::vector<Node>& out)
        {
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/message/" + id;

            for (const auto* row : doc::Schema::rowsForOwner ("message"))
            {
                const doc::Attribute attribute { "Message", row };
                const auto name = std::string (row->name);

                const auto text = name == "cue"    ? cueId
                                : name == "index"  ? std::to_string (index)
                                : name == "curves" ? curvesOf (node)
                                                   : storedText (attribute, node);

                out.push_back (makeLeaf (base + "/" + name, *row, text));
            }

            for (const auto& child : node)
                if (child.hasType ("Curve"))
                    collectCurve (child, cueId, id, out);
        }

        /*  A TRIGGER, at a top level address of its own.

            Flat rather than nested under the cue, which is the Route precedent
            and the same argument: a client watching one trigger is watching one
            node, and a trigger belongs to exactly one cue - so `cue` is derived
            from where it sits rather than stored, and the containment cannot
            come to disagree with a copy of itself. */
        void collectTrigger (const juce::ValueTree& node, const std::string& cueId,
                             std::vector<Node>& out)
        {
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/trigger/" + id;

            for (const auto* row : doc::Schema::rowsForOwner ("trigger"))
            {
                const doc::Attribute attribute { "Trigger", row };
                const auto name = std::string (row->name);

                //  A sound trigger's meter moves every tick: the runtime half's (§168, BRJ).
                if (row->persist == doc::Persist::none && name != "cue")
                    continue;

                const auto text = name == "cue" ? cueId : storedText (attribute, node);
                out.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        /*  `role` is where this cue sits in the thing that contains it, and it
            is a parameter rather than something read off the node because the
            node cannot know: a Media element is the same element whether it is
            a member, a header cue or a footer cue, and what differs is only
            which branch below recursed into it. */
        /*  ONE DECLARED SLOT, wherever the document keeps it.

            §1's first rule applies to a slot as it does to a cue: objects are
            identity-addressed, so a `Slot` under a mount and a `Channel` under
            the rack both live at `/godot/slot/<id>` and a client holding an
            identifier never has to know which container it came out of. What
            differs is the rows, and that is what the second owner is for - the
            `Media` shape exactly, where a media cue is a cue first.

            A VOICE IS NOT HERE. A track is not an object anybody declared: no
            identifier, and `@tracks` is a count rather than a list. Inventing
            `/godot/slot/voice3` would force one address to be `persist=show`
            for a declared slot and `none` for a track, which no row can be.
            Where a voice is held has been readable at `/godot/run/<id>/track`
            since Phase 2. */
        /** One row of one owner, or nullptr. */
        const doc::AttributeRow* rowNamed (std::string_view owner, std::string_view name)
        {
            for (const auto* row : doc::Schema::rowsForOwner (owner))
                if (row->name == name)
                    return row;

            return nullptr;
        }

        void collectSlot (const juce::ValueTree& node, const char* element,
                          const char* extraOwner, const char* kindText,
                          const cue::SlotAnalysis& analysis,
                          std::vector<Node>& out,
                          const std::map<std::string, std::string>* derived = nullptr)
        {
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/slot/" + id;

            auto rows = doc::Schema::rowsForOwner ("slot");

            for (auto* row : doc::Schema::rowsForOwner (extraOwner))
                rows.push_back (row);

            for (const auto* row : rows)
            {
                const doc::Attribute attribute { element, row };
                const auto name = std::string (row->name);

                /*  Derived from the element that holds it, never stored - the
                    `cue/kind` rule, and for the same reason: a client that
                    could write it could turn a processor input into a rack
                    channel by writing a word, and the two are released and
                    refused by different policies. */
                /*  `holder` and `pending` are NOT emitted here. They change
                    with every run while nothing about the show does, and this
                    half is a cache - published from here they would freeze at
                    whatever they were when a cue was last edited. The runtime
                    half emits them, against the roster this walk leaves behind. */
                if (name == "holder" || name == "pending")
                    continue;

                /*  A TAKE'S PLAYHEAD (Phase 9c), the same way: it moves every
                    block while the loop plays and nothing about the show
                    does. The runtime half emits it. */
                if (name == "playhead")
                    continue;

                /*  AN AUX'S FLIPPED FADER'S RIDES (§177) are the runtime
                    half's too, as a mix's are: they move every tick. */
                if (name == "laneRide" || name == "panRide")
                    continue;

                /*  A STRIP'S LIVE ROWS, for the same reason (Phase 6): what it
                    is riding, the word its display shows and the cue on it
                    change with every press and every handover while nothing
                    about the show does. The runtime half emits them. */
                if (name == "target" || name == "word" || name == "cue")
                    continue;

                /*  And what the caller computed from the structure - a
                    strip's surface, its place on it and what kind of hand
                    control it is - which the element does not store. */
                if (derived != nullptr)
                    if (const auto found = derived->find (name); found != derived->end())
                    {
                        out.push_back (makeLeaf (base + "/" + name, *row, found->second));
                        continue;
                    }

                /*  `usage` and `overlaps` ARE from here, and the difference is
                    what they are about. They change when somebody edits the
                    show and at no other time - they are a reading of the
                    document, exactly as `name` and `width` are - so the cached
                    half is where they belong. What they are read out of is a
                    cache of their own, because the walk behind them is the
                    whole show and this half rebuilds on a cue rename. */
                const auto text = name == "kind"     ? std::string (kindText)
                                : name == "usage"    ? analysis.usageOf (id)
                                : name == "overlaps" ? analysis.overlapsOf (id)
                                                     : storedText (attribute, node);

                out.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        /*  THE CUES WHOSE `preset` NAMES THIS GROUP, in document order.

            §13.7's derived header line, and it is a walk of the group's own
            subtree rather than of the show: a `preset` names an ANCESTOR, so
            every cue that could name this group is somewhere underneath it.
            A value naming a group that is not an ancestor is a `wfg validate`
            warning and is ignored, which is what makes that true here.

            Derived the way `order` and `headerOrder` are - nothing is copied
            into the `Header` element, so editing the line is editing the member
            and the two can never come to disagree. */
        void collectPresets (const juce::ValueTree& node, const std::string& groupId,
                             std::vector<std::string>& out)
        {
            for (const auto& child : node)
            {
                if (! child.hasProperty (idProperty))
                    continue;

                const auto element = child.getType().toString().toStdString();

                if (element == "Header" || element == "Footer")
                {
                    collectPresets (child, groupId, out);
                    continue;
                }

                if (doc::ShowDocument::ownerForElement (element) != "cue")
                    continue;

                if (child[juce::Identifier ("preset")].toString().toStdString() == groupId)
                    out.push_back (child[idProperty].toString().toStdString());

                collectPresets (child, groupId, out);
            }
        }

        /*  `analysis` is here for the two media rows that say which outputs
            are busy where this cue plays. Handed down rather than looked up,
            because this walk is already the one place that knows which cue it
            is at, and a second lookup would be a second thing to keep in step
            with the first. */
        /*  THE SHOW'S MIX CHANNELS, by identifier, in the order the outputs
            list them - by first channel, then identifier, as the window's
            send mixer draws its strips - so the rotaries of a Send page and
            the faders on the screen stand in the same order. */
        std::string mixesOf (const juce::ValueTree& audio)
        {
            std::vector<std::pair<int, std::string>> mixes;

            for (const auto& bus : audio)
            {
                if (! bus.hasType ("Bus") || ! bus.hasProperty (idProperty))
                    continue;

                //  An absent kind is the row's default, a direct out.
                if (bus.getProperty ("kind").toString() != "mix")
                    continue;

                mixes.emplace_back (static_cast<int> (bus.getProperty ("firstChannel", 0)),
                                    bus[idProperty].toString().toStdString());
            }

            std::sort (mixes.begin(), mixes.end());

            std::string out;

            for (const auto& [first, id] : mixes)
            {
                if (! out.empty())
                    out.push_back (' ');

                out += id;
            }

            return out;
        }

        /*  A MEDIA CUE'S SENDS, by identifier: its Send children in document
            order, then the ones a locked show made live, in identifier order
            (2026-09-25) - the index a page or a surface walks rather than
            scanning every send in the tree. */
        std::string sendsOf (const juce::ValueTree& cue, const std::string& cueId, const cue::LiveEdits* live)
        {
            std::string out;

            const auto add = [&out] (const std::string& sendId)
            {
                if (! out.empty())
                    out.push_back (' ');

                out += sendId;
            };

            for (const auto& child : cue)
                if (child.hasType ("Send") && child.hasProperty (idProperty))
                    add (child[idProperty].toString().toStdString());

            if (live != nullptr)
                for (const auto& sendId : live->createdSendsOf (cueId))
                    add (sendId);

            return out;
        }

        /*  WHAT A CUE'S ROW READS ITS TEXT FROM, decided once from the row's
            name rather than asked of it again and again (2026-10-11, §31.5): the
            walk below went through thirty comparisons for each of the eighty
            or so rows of every cue, on every rebuild of the show half - which
            every applied command brings, a GO among them. `stored` is the
            row's own attribute; the rest are derived, or skipped (`prepare`,
            and `hash`, `frameRate` and `codec` on the owners whose rows the
            runtime half publishes), each named for the row it reads. */
        enum class CueRow
        {
            stored, prepare, hash, frameRateOrCodec, kind, parent, autoName, index, role, fx,
            chainChannels, insertLatency, duration, outsBusy, outsMaybe, stripNow, stripsBefore,
            live, overrideWord, sends, sections, messages, curves, eq, dcaMark, headerDerived,
            order, headerOrder, footerOrder, section, missing, joinNote
        };

        CueRow classifyCueRow (std::string_view name)
        {
            static constexpr std::pair<std::string_view, CueRow> names[] =
            {
                { "prepare", CueRow::prepare }, { "prepareError", CueRow::prepare },
                { "hash", CueRow::hash }, { "frameRate", CueRow::frameRateOrCodec },
                { "codec", CueRow::frameRateOrCodec }, { "kind", CueRow::kind },
                { "parent", CueRow::parent }, { "autoName", CueRow::autoName },
                { "index", CueRow::index }, { "role", CueRow::role }, { "fx", CueRow::fx },
                { "chainChannels", CueRow::chainChannels }, { "insertLatency", CueRow::insertLatency },
                { "duration", CueRow::duration }, { "outsBusy", CueRow::outsBusy },
                { "outsMaybe", CueRow::outsMaybe }, { "stripNow", CueRow::stripNow },
                { "stripsBefore", CueRow::stripsBefore }, { "live", CueRow::live },
                { "override", CueRow::overrideWord }, { "sends", CueRow::sends },
                { "sections", CueRow::sections }, { "messages", CueRow::messages },
                { "curves", CueRow::curves }, { "dcaCurve", CueRow::dcaMark },
                { "dcaOffset", CueRow::dcaMark }, { "headerDerived", CueRow::headerDerived },
                { "order", CueRow::order }, { "headerOrder", CueRow::headerOrder },
                { "footerOrder", CueRow::footerOrder }, { "header", CueRow::section },
                { "footer", CueRow::section }, { "missing", CueRow::missing }, { "joinNote", CueRow::joinNote }
            };

            for (const auto& [word, which] : names)
                if (name == word)
                    return which;

            //  An EQ row, or its dynamics' (§141, BIE): what a locked show rides, where it rides one.
            if (name.substr (0, 2) == "eq" || name.substr (0, 3) == "dyn")
                return CueRow::eq;

            return CueRow::stored;
        }

        /*  Every row of the table classified once, on first use - a
            function-local static, never written after it is made. */
        CueRow cueRowOf (const doc::AttributeRow& row)
        {
            static const auto classified = []
            {
                std::vector<CueRow> made;
                made.reserve (doc::Schema::rowCount());

                for (std::size_t at = 0; at < doc::Schema::rowCount(); ++at)
                    made.push_back (classifyCueRow (doc::Schema::rowAt (at).name));

                return made;
            }();

            const auto at = doc::Schema::rowIndex (row);
            return at < classified.size() ? classified[at] : classifyCueRow (row.name);
        }

        /*  WHY A MEMBER'S BOUNDARY INTO THE NEXT IS LET PLAY (namespace draft
            §69, AOE, GJ.8): the rule `Runner::joinTick` places by, read from the
            show - only an automatic sequence asking for Gapless or Crossfade,
            and only where it cannot be placed. The words are the implementer's,
            for the author. */
        std::string joinNoteOf (const juce::ValueTree& node, const char* role)
        {
            const auto group = node.getParent();

            if (std::string_view (role) != "member" || ! group.isValid() || ! group.hasType ("Group"))
                return {};

            const auto word = [] (const juce::ValueTree& tree, const char* name, const char* otherwise)
            {
                return tree.getProperty (juce::Identifier (name), otherwise).toString().toStdString();
            };

            if (! cue::isAutoSequence (cue::GroupMode { word (group, "mode", "sequence"), word (group, "advance", "manual") })
                  || word (group, "join", "letPlay") == "letPlay")
                return {};

            const auto enabled = [&word] (const juce::ValueTree& cue)
            {
                return word (cue, "enabled", "true") != "false" && word (cue, "enabled", "1") != "0";
            };

            if (! enabled (node))
                return {};

            //  The member after this one that plays - at the round's end, a looping group's first.
            juce::ValueTree next;
            auto passed = false;

            for (const auto& child : group)
            {
                if (child == node)
                {
                    passed = true;
                    continue;
                }

                if (passed && cue::isCueElement (child.getType().toString()) && enabled (child))
                {
                    next = child;
                    break;
                }
            }

            const auto loops = word (group, "loops", "1");

            if (! next.isValid() && loops != "1" && word (group, "selection", "sequential") == "sequential")
                for (const auto& child : group)
                    if (cue::isCueElement (child.getType().toString()) && enabled (child))
                    {
                        next = child;
                        break;
                    }

            if (! next.isValid())
                return {};

            const auto element = node.getType().toString();

            if (next == node)
                return "Let play at the round's end: a cue cannot cross into itself - a range crossfade on the cue loops it smoothly";

            if (element == "Group")
                return "Let play into the next: a scene's end is not known ahead";

            if (next.hasType ("Group"))
                return "Let play into the next: a scene is never placed";

            if (element == "Video" && word (node, "source", "fill") != "movie")
                return "Let play into the next: a picture that is not a movie holds until it is stopped";

            if (element != "Media" && element != "Video")
                return "Let play into the next: only a sound or a movie is placed on its end";

            for (const auto& child : node)
                if (child.hasType ("Range"))
                    return "Let play into the next: a cue with ranges is not placed on its end yet";

            return {};
        }

        void collectCue (const juce::ValueTree& node, const std::string& parentId, int index,
                         std::vector<Node>& out,
                         const std::map<std::string, double>* durations,
                         std::vector<std::string>& roster,
                         std::vector<std::pair<std::string, std::string>>& mediaRoster,
                         const cue::SlotAnalysis& analysis,
                         const cue::SamplerLayout& layout,
                         const cue::LiveEdits* live,
                         const cue::AutoNames& names,
                         const char* role = "member")
        {
            const auto element = node.getType().toString().toStdString();
            const auto isGroup = element == "Group";
            const auto isMedia = element == "Media";
            const auto isMic = element == "Mic";
            const auto isVideo = element == "Video";
            const auto isFade = element == "Fade";
            const auto isStop = element == "Transport";
            const auto isOsc = element == "Osc";
            const auto isMidi = element == "Midi";
            const auto isStart = element == "Start";
            const auto isProcess = element == "Process";
            const auto isTimecode = element == "Timecode";
            const auto isScript = element == "Script";
            const auto isRadio = element == "Radio";
            const auto id = node[idProperty].toString().toStdString();

            if (id.empty())
                return;

            const auto base = std::string (godot) + "/cue/" + id;

            /*  KEPT FOR THE RUNTIME HALF, which has no document to walk. See
                `ParameterTree::declaredCues`. */
            roster.push_back (id);

            /*  And a media cue's file beside it, read the way MediaInfo keys
                its records - the raw attribute, as `mediaFilesNamedBy` reads
                it - so the hash the runtime half looks up is the file this cue
                names and not a spelling of it. See
                `ParameterTree::declaredMedia`. */
            if (isMedia || (isVideo && node[juce::Identifier ("source")].toString() == "movie"))
                mediaRoster.emplace_back (id, node[juce::Identifier ("file")].toString().toStdString());

            /*  EVERY KIND IS A CUE FIRST. A media cue has a number, a name and
                a pre-wait like any other and is addressed at /godot/cue/<id>,
                so a client holding an identifier never has to know which kind
                it got. The kind's own rows are appended, which is the same
                thing a Group does with the `group` owner. */
            auto rows = doc::Schema::rowsForOwner ("cue");

            if (isGroup)
                for (auto* row : doc::Schema::rowsForOwner ("group"))
                    rows.push_back (row);

            /*  A MEDIA CUE IS A CUE, THEN A SOUND, THEN A FILE (Phase 9b):
                what a cue that sounds carries whatever its source is the
                `sound` owner's, and what is about its file is `media`'s. */
            if (isMedia)
            {
                for (auto* row : doc::Schema::rowsForOwner ("sound"))
                    rows.push_back (row);

                for (auto* row : doc::Schema::rowsForOwner ("media"))
                    rows.push_back (row);
            }

            /*  A MIC CUE IS A CUE, THEN A SOUND, THEN A LIVE INPUT (Phase 9b):
                the same rows as a media cue's sound, and its own three. */
            if (isMic)
            {
                for (auto* row : doc::Schema::rowsForOwner ("sound"))
                    rows.push_back (row);

                for (auto* row : doc::Schema::rowsForOwner ("mic"))
                    rows.push_back (row);
            }

            /*  A VIDEO CUE IS A CUE, THEN A PICTURE (Phase 8a): its source,
                its canvas and layer, its opacity, colour and fade-in. Not a
                sound - no `sound` rows. */
            if (isVideo)
                for (auto* row : doc::Schema::rowsForOwner ("video"))
                    rows.push_back (row);

            /*  AND A SAMPLER MEMBER'S ROWS, a sound's or a picture's (namespace
                draft §49, ABB): last, as they are on the element. */
            if (isMedia || isVideo)
                for (auto* row : doc::Schema::rowsForOwner ("member"))
                    rows.push_back (row);

            /*  AND WHAT ITS DCA MARK CARRIES (namespace draft §50, ABT): the
                picture's curve and the sound's offset, last, as on the element. */
            if (isMedia || isMic || isVideo || isGroup)
                for (auto* row : doc::Schema::rowsForOwner ("mark"))
                    rows.push_back (row);

            /*  AND WHAT A TIME GROUP'S MEMBER CARRIES (namespace draft §60, AIJ):
                the time it starts at and how it chases, last, as on the element -
                on every sound, picture and group, a member or not, as a sampler
                member's rows are. */
            if (isMedia || isVideo || isGroup)
                for (auto* row : doc::Schema::rowsForOwner ("timed"))
                    rows.push_back (row);

            if (isFade)
                for (auto* row : doc::Schema::rowsForOwner ("fade"))
                    rows.push_back (row);

            if (isStop)
                for (auto* row : doc::Schema::rowsForOwner ("transport"))
                    rows.push_back (row);

            if (isOsc)
                for (auto* row : doc::Schema::rowsForOwner ("osc"))
                    rows.push_back (row);

            if (isMidi)
                for (auto* row : doc::Schema::rowsForOwner ("midi"))
                    rows.push_back (row);

            if (isStart)
                for (auto* row : doc::Schema::rowsForOwner ("start"))
                    rows.push_back (row);

            //  A process cue's patch (namespace draft §51).
            if (isProcess)
                for (auto* row : doc::Schema::rowsForOwner ("process"))
                    rows.push_back (row);

            /*  A timecode cue's format, start and length (namespace draft §59):
                stored rows all three, read through the `stored` case below. */
            if (isTimecode)
                for (auto* row : doc::Schema::rowsForOwner ("timecode"))
                    rows.push_back (row);

            //  A script cue's language, source and ports (namespace draft §66).
            if (isScript)
                for (auto* row : doc::Schema::rowsForOwner ("script"))
                    rows.push_back (row);

            //  A radio cue's receiver and channel (namespace draft §161, BOR).
            if (isRadio)
                for (auto* row : doc::Schema::rowsForOwner ("radio"))
                    rows.push_back (row);

            for (const auto* row : rows)
            {
                const doc::Attribute attribute { element, row };
                const std::string_view name { row->name };
                std::string text;

                const auto which = cueRowOf (*row);

                switch (which)
                {
                    /*  `prepare` is NOT emitted here. How far ahead a cue has
                        been got ready changes as the pointer moves while nothing
                        about the show does, and this half is a cache - published
                        from here it would freeze at whatever it was when a cue
                        was last edited. The runtime half emits it, against the
                        roster this walk leaves behind. Same rule as a slot's
                        `holder`. */
                    case CueRow::prepare:
                        continue;

                    /*  NOR IS A MEDIA CUE'S `hash`, for the same reason with a
                        different clock. It arrives when the analyser has read
                        the file - seconds or minutes after the show opened, on a
                        thread of its own - and nothing about the show moves when
                        it does, so published from here it would read empty until
                        somebody happened to edit a cue. The runtime half emits
                        it against the media roster this walk leaves behind, and
                        only there: both halves carrying the address would make
                        the answer depend on which one `find` reached first
                        (§14.5). */
                    case CueRow::hash:
                        if (row->owner == "media")
                            continue;

                        text = storedText (attribute, node);
                        break;

                    /*  AND A MOVIE'S FRAME RATE AND CODEC (namespace draft §55.5),
                        for the same reason: read off the file by the analyser,
                        after. */
                    case CueRow::frameRateOrCodec:
                        if (row->owner == "video")
                            continue;

                        text = storedText (attribute, node);
                        break;

                    /*  Derived from the element, never stored - which is what
                        makes it read-only in a way a client cannot argue with. */
                    case CueRow::kind:
                        text = isGroup ? "group"
                             : isMedia ? "media"
                             : isMic   ? "mic"
                             : isVideo ? "video"
                             : isFade  ? "fade"
                             : isStop  ? "transport"
                             : isOsc   ? "osc"
                             : isMidi  ? "midi"
                             : isStart ? "start"
                             : isProcess ? "process"
                             : isTimecode ? "timecode"
                             : isScript ? "script"
                             : isRadio ? "radio"
                                         : "memo";
                        break;

                    case CueRow::parent: text = parentId; break;

                    /*  WHAT THE CUE IS CALLED WHILE ITS NAME IS EMPTY (namespace
                        draft §53), from the show and never stored: a fade's
                        follows its target's name, so it is worked out on every
                        rebuild of this half, which any edit of the show brings. */
                    case CueRow::autoName: text = names.of (node); break;
                    case CueRow::joinNote: text = joinNoteOf (node, role); break;
                    case CueRow::index:    text = std::to_string (index); break;
                    case CueRow::role:     text = role; break;

                    case CueRow::fx:
                        text = isMedia || isMic ? enabledFxInChainOrder (node) : storedText (attribute, node);
                        break;

                    case CueRow::chainChannels:
                        text = isMedia || isMic
                                 ? std::to_string (cue::chainOfCue (node, walkPlugins().table,
                                                                    walkPlugins().trackChannels).channels)
                                 : storedText (attribute, node);
                        break;

                    /*  A FILE LOOKED FOR AND NOT FOUND (namespace draft §64):
                        the lengths hold nought for a file that was read and is
                        missing or unreadable, and nothing at all for one not
                        read yet - an import a moment ago - which is not said
                        to be missing. What the cue list marks for any cue,
                        not only the few the read-ahead reaches. */
                    case CueRow::missing:
                    {
                        auto gone = false;

                        if ((isMedia || isVideo) && durations != nullptr)
                        {
                            const auto file = node["file"].toString().toStdString();
                            const auto found = file.empty() ? durations->end() : durations->find (file);
                            gone = found != durations->end() && ! (found->second > 0.0);
                        }

                        text = gone ? "true" : "false";
                        break;
                    }

                    case CueRow::insertLatency:
                        text = isMedia || isMic
                                 ? std::to_string (cue::chainOfCue (node, walkPlugins().table,
                                                                    walkPlugins().trackChannels).latencySamples)
                                 : storedText (attribute, node);
                        break;

                    case CueRow::duration:
                        /*  READ ONCE WHEN THE SHOW WAS OPENED, and nought when
                            nobody read any: a replay, a tree dump of a bundle with
                            no media folder, a test. Nought is the same answer a
                            missing or unreadable file gives, and §3.13's solver
                            reads it as "I do not know how long this is" rather
                            than as "this has ended".

                            A MEDIA CUE'S ONLY, and the guard is a fix (PR 5.8).
                            `fade` and `stop` carry a `duration` row of their own
                            - a length somebody DECIDED, rw and stored - and
                            without it this branch answered theirs from the media
                            table too, keyed by a `file` they do not have: every
                            fade and stop published a duration of nought whatever
                            the show said, since PR 4.1. Theirs is the stored
                            text. */
                        /*  AS LONG AS THE CUE PLAYS (namespace draft §55): its
                            edit's sections put together while the edit is open -
                            a fact of the show, which this cached half may carry -
                            else its file's, from the table. */
                        text = isMedia || isVideo
                                 ? osc::formatDouble (cue::playedLengthOf (node, durations).value_or (0.0))
                                 : storedText (attribute, node);
                        break;

                    /*  WHICH OUTPUTS ARE TAKEN WHERE THIS CUE PLAYS, from the
                        same revision-keyed cache the slot rows come from.

                        PUBLISHED PER CUE AND NOT PER BUS, and the asymmetry is
                        the question rather than a preference. `bus/usage`
                        answers "who is on this output"; a menu asks "what is in
                        the way of THIS cue", and a client cannot work the
                        second out of the first - it would have to reconstruct
                        row order across nested groups, headers and footers, and
                        it could not compute the seconds rule at all. That is
                        re-implementing `ShowWalk` in a client, which is what the
                        boundary check exists to prevent. */
                    case CueRow::outsBusy:
                        text = isMedia ? analysis.busyOutsOf (id) : storedText (attribute, node);
                        break;

                    case CueRow::outsMaybe:
                        text = isMedia ? analysis.maybeOutsOf (id) : storedText (attribute, node);
                        break;

                    /*  AND WHICH STRIP A SAMPLER MEMBER IS PLAYED FROM, with what
                        the list put on each strip before it (author,
                        2026-09-25), from a cache keyed like the analysis above -
                        the menu's words, computed where the placement rule
                        lives. AND A POOL'S (namespace draft §168, BQU): it is
                        one member of its bank, placed by the same rule, so a
                        group asks the same cache - a group that is no pool is
                        placed nowhere and reads empty. */
                    case CueRow::stripNow:
                        text = isMedia || isVideo || isGroup ? layout.stripOf (id) : storedText (attribute, node);
                        break;

                    case CueRow::stripsBefore:
                        text = isMedia || isVideo || isGroup ? layout.stripsBeforeOf (id)
                                                             : storedText (attribute, node);
                        break;

                    /*  WHAT A LOCKED SHOW IS RIDING on this cue (2026-09-25): the
                        rows held live, and the value each is heard at in place
                        of the saved one - at the same address, so a client
                        reading a cue's EQ reads what plays. */
                    case CueRow::live:
                        if (! isMedia)
                        {
                            text = storedText (attribute, node);
                            break;
                        }

                        /*  THE EQ'S ROWS AND THE DYNAMICS' (§141, BIE): what
                            each panel says is riding, each taking its own. A
                            DCA mark held live (namespace draft §50) is the
                            knob's, and the window's bar counts it. */
                        if (live != nullptr)
                        {
                            std::istringstream words (live->rowsOf (id));

                            for (std::string word; words >> word;)
                                if (word.rfind ("eq", 0) == 0 || word.rfind ("dyn", 0) == 0)
                                    text += (text.empty() ? "" : " ") + word;
                        }

                        break;

                    /*  WHAT THIS RUN HAS SWITCHED (namespace draft §27): read off
                        the node, where `setOverride` holds it. Safe in this
                        cached half, because a mark that moves moves
                        `revision()` and the cache with it. */
                    case CueRow::overrideWord: text = cue::overrideWord (node); break;

                    case CueRow::sends:
                        text = isMedia ? sendsOf (node, id, live) : storedText (attribute, node);
                        break;

                    case CueRow::sections:
                        text = isMedia || (isVideo && node["source"].toString() == "movie") ? sectionsOf (node)
                                                                                                        : storedText (attribute, node);
                        break;

                    /*  AN OSC CUE'S FURTHER MESSAGES, in their order (namespace
                        draft 45): the containment read back, as `zones` is. */
                    case CueRow::messages:
                        if (const auto* bulk = walkBulk().rows)
                        {
                            text = bulk->messagesOf (id);
                            break;
                        }

                        for (const auto& child : node)
                            if (child.hasType ("Message") && child.hasProperty (idProperty))
                                text += (text.empty() ? "" : " ") + child[idProperty].toString().toStdString();
                        break;

                    case CueRow::curves:
                        text = walkBulk().rows != nullptr ? walkBulk().rows->curvesOf (id) : curvesOf (node);
                        break;

                    /*  The EQ and the dynamics as a locked show is riding them, where it rides one;
                        and what a DCA mark carries, held live, on every kind that
                        has one (§50, ABQ). */
                    case CueRow::eq:
                    case CueRow::dcaMark:
                    {
                        const auto rides = which == CueRow::eq ? isMedia : (isMedia || isMic || isVideo || isGroup);
                        const auto* riding = rides && live != nullptr ? live->rowOf (id, std::string (name)) : nullptr;
                        text = riding != nullptr ? *riding : storedText (attribute, node);
                        break;
                    }

                    case CueRow::headerDerived:
                    {
                        std::vector<std::string> derived;
                        collectPresets (node, id, derived);

                        for (const auto& derivedId : derived)
                        {
                            if (! text.empty())
                                text += ' ';

                            text += derivedId;
                        }

                        break;
                    }

                    case CueRow::order:       text = orderOf (node); break;
                    case CueRow::headerOrder: text = orderOf (node.getChildWithName ("Header")); break;
                    case CueRow::footerOrder: text = orderOf (node.getChildWithName ("Footer")); break;

                    /*  THE SECTIONS' OWN NAMES, as the list's `persistent` is:
                        what a client hands `object.move` to put a cue in one.
                        Empty until `group.role` has made the section. */
                    case CueRow::section:
                    {
                        const auto found = node.getChildWithName (name == "header" ? "Header" : "Footer");
                        text = found.isValid() ? found[idProperty].toString().toStdString() : std::string {};
                        break;
                    }

                    case CueRow::stored: text = storedText (attribute, node); break;
                }

                out.push_back (makeLeaf (pathOf ({ base, "/", name }), *row, text));
            }

            int childIndex = 0;
            int rangeIndex = 0;
            int sectionIndex = 0;
            int markerIndex = 0;
            int messageIndex = 0;

            for (const auto& child : node)
            {
                /*  AN OSC CUE'S MESSAGES AND CURVES ARE THEIR OWN HALF'S
                    (namespace draft §88, AUV), and five thousand of them are
                    passed over here at the cost of two comparisons each. */
                if (walkBulk().rows != nullptr && (child.hasType (messageType) || child.hasType (curveType)))
                    continue;

                if (! child.hasProperty (idProperty))
                    continue;

                /*  NOT EVERY IDENTIFIED CHILD IS A NESTED CUE, and the
                    recursion below takes any that reaches it - so the element
                    has to be asked what it is.

                    A ROUTE has a top-level address of its own, so that changing
                    one gain is a write to one node rather than a rewrite of the
                    cue's whole routing (author, 2026-09-05).

                    A HEADER OR A FOOTER is an ordinary cue list (§3.6) and
                    carries nothing but an identifier, so it publishes no node of
                    its own - but the cues INSIDE it are cues, published like any
                    other, with `role` saying where in the group they sit. What
                    it must not do is take an index among the members: a header
                    is not the group's first member, and letting it have index 0
                    would have shifted every real member by one.

                    Written as a lookup rather than as a second `if` because the
                    list is now three long and the plan has ranges and triggers
                    joining it - and because the failure mode of forgetting one
                    is silent: it becomes a cue at `/godot/cue/<id>`, with the
                    rows of a kind it is not. */
                const auto childElement = child.getType().toString();

                if (childElement == "Route")
                {
                    collectRoute (child, out);
                    continue;
                }

                /*  A DESTINATION IS NOT A NESTED CUE. The recursion at the foot
                    of this loop takes anything that reaches it, so a `Feed`
                    left unlisted would be published at `/godot/cue/<id>` with
                    the rows of a kind it is not - which is the failure mode the
                    comment above names, and the reason this is a lookup. */
                /*  AN INSERT (Phase 9a, PR 9a.8): its rows at /godot/fx/<id>, the
                    name and the index read off the set. Its parameter nodes are
                    a pass of their own, after the walk, because they need the
                    catalogue and this walk has no reach to it. */
                if (childElement == "Fx")
                {
                    collectFx (child, id, out, live);
                    continue;
                }

                if (childElement == "Feed" || childElement == "Insert"
                      || childElement == "Send")
                {
                    const auto* owner = childElement == "Feed"   ? "feed"
                                      : childElement == "Insert" ? "insert"
                                                                 : "send";

                    /*  A LITERAL, because `Attribute::element` is a view. It was
                        built from `childElement.toStdString()`, a temporary that
                        died at the end of its own line and left the view
                        pointing at freed memory for every row below. Nothing
                        read it yet - attributeText asks the row, not the
                        element - which is why it only showed as a warning
                        (clang's dangling-gsl), and why it is fixed before the
                        first reader of `element` finds it the other way. */
                    const auto* elementName = childElement == "Feed"   ? "Feed"
                                            : childElement == "Insert" ? "Insert"
                                                                       : "Send";
                    const auto childId = child[idProperty].toString().toStdString();

                    if (! childId.empty())
                    {
                        const auto childBase = std::string (godot) + "/"
                                                 + std::string (owner) + "/" + childId;

                        /*  A SEND A LOCKED SHOW IS RIDING (2026-09-25):
                            its level and its switch as they are heard. */
                        const auto* riding = childElement == "Send" && live != nullptr
                                               ? live->sendOf (childId) : nullptr;

                        for (const auto* row : doc::Schema::rowsForOwner (owner))
                        {
                            const doc::Attribute attribute { elementName, row };
                            const auto name = std::string (row->name);
                            auto text = name == "cue" ? id
                                                      : storedText (attribute, child);

                            if (riding != nullptr && name == "level" && riding->level.has_value())
                                text = *riding->level;
                            else if (riding != nullptr && name == "on" && riding->on.has_value())
                                text = *riding->on;
                            else if (riding != nullptr && riding->placement.count (name) > 0)
                                text = riding->placement.at (name);
                            else if (childElement == "Send" && name == "live")
                                text = riding != nullptr ? "true" : "false";
                            else if (childElement == "Send" && name == "placement")
                                text = placementWordFor (child);

                            out.push_back (makeLeaf (childBase + "/" + name, *row, text));
                        }
                    }

                    continue;
                }

                /*  AN OSC CUE'S FURTHER MESSAGE (namespace draft 45), at
                    /godot/message/<id>: its cue and its place among the
                    cue's messages derived, as a range's are. */
                if (childElement == "Message")
                {
                    collectMessage (child, id, messageIndex++, out);
                    continue;
                }

                /*  A CURVE ON THE CUE'S OWN MESSAGE (namespace draft 45). */
                if (childElement == "Curve")
                {
                    collectCurve (child, id, {}, out);
                    continue;
                }

                if (childElement == "Range")
                {
                    /*  Counted separately from the cue index, because a range
                        is not a member of anything: its number is its place in
                        this cue's playlist, and a Route or a Trigger sitting
                        between two ranges must not move it. */
                    collectRange (child, id, rangeIndex++, out);
                    continue;
                }

                if (childElement == "Section")
                {
                    collectSection (child, id, sectionIndex++, out);
                    continue;
                }

                if (childElement == "Marker")
                {
                    collectMarker (child, id, markerIndex++, out);
                    continue;
                }

                if (childElement == "Trigger")
                {
                    /*  A TRIGGER IS IN `order` AND NOT IN THIS COUNT, which is
                        a disagreement worth writing down rather than leaving
                        for whoever meets it.

                        It carries an identifier and is not a header, a footer
                        or a section, so `orderOf` lists it among the parent's
                        members - while the walk here passes over it before
                        `childIndex` is spent, so the `index` every cue beneath
                        it publishes counts cues only. On a group that holds a
                        trigger the two therefore differ by one from the trigger
                        down.

                        Nothing is changed about it here, deliberately. The
                        index in `object.move` and `cue.create` is read against
                        the sequence a CLIENT can see, which is `order`
                        (`document/Sequence.h`), so the door and the publisher
                        agree with each other whatever this count says. Making
                        all three agree means deciding whether a trigger is a
                        member at all - a question about the namespace, not
                        about a walk, and one with its own PR to come. */
                    collectTrigger (child, id, out);
                    continue;
                }

                if (childElement == "Header" || childElement == "Footer")
                {
                    int roleIndex = 0;
                    const auto* childRole = childElement == "Header" ? "header" : "footer";

                    for (const auto& roleChild : child)
                        if (roleChild.hasProperty (idProperty))
                            collectCue (roleChild, id, roleIndex++, out, durations, roster,
                                        mediaRoster, analysis, layout, live, names, childRole);

                    continue;
                }

                collectCue (child, id, childIndex++, out, durations, roster, mediaRoster,
                            analysis, layout, live, names);
            }

            /*  AND THE SENDS A LOCKED SHOW MADE LIVE on this cue, published
                where a real one would be - /godot/send/<id> - so the mixer, the
                page and a surface ride them with the verbs they already have.
                `live` says what they are. */
            if (isMedia && live != nullptr)
            {
                for (const auto& sendId : live->createdSendsOf (id))
                {
                    const auto* send = live->sendOf (sendId);
                    const auto sendBase = std::string (godot) + "/send/" + sendId + "/";

                    for (const auto* row : doc::Schema::rowsForOwner ("send"))
                    {
                        const auto name = std::string (row->name);
                        std::string text;

                        if (name == "bus")          text = send->bus;
                        else if (name == "cue")     text = id;
                        else if (name == "live")    text = "true";
                        else if (name == "level")   text = send->level.value_or (std::string (row->defaultText));
                        else if (name == "on")      text = send->on.value_or (std::string (row->defaultText));
                        else                        text = std::string (row->defaultText);

                        out.push_back (makeLeaf (sendBase + name, *row, text));
                    }
                }
            }
        }
    }

    //==============================================================================
    MessageRows::MessageRows (const doc::ShowDocument& documentToWatch)
        : document (documentToWatch)
    {
    }

    MessageRows::~MessageRows()
    {
        watched.removeListener (this);
    }

    const std::string& MessageRows::messagesOf (const std::string& cueId) const
    {
        static const std::string none;
        const auto found = cues.find (cueId);
        return found == cues.end() ? none : found->second.messagesText;
    }

    const std::string& MessageRows::curvesOf (const std::string& cueId) const
    {
        static const std::string none;
        const auto found = cues.find (cueId);
        return found == cues.end() ? none : found->second.curvesText;
    }

    void MessageRows::touchCuesUnder (const juce::ValueTree& node)
    {
        if (node.hasType (oscType))
        {
            if (const auto id = node[idProperty].toString().toStdString(); ! id.empty())
                touchedCues.insert (id);

            return;
        }

        //  A message or a curve holds no cue: its five thousand siblings are not walked.
        if (node.hasType (messageType) || node.hasType (curveType))
            return;

        for (const auto& child : node)
            touchCuesUnder (child);
    }

    void MessageRows::touchChild (const juce::ValueTree& parent, const juce::ValueTree& child)
    {
        /*  A MESSAGE OR A CURVE ADDED TO A CUE, OR TAKEN FROM IT: the cue is made
            again, since its messages' places may have moved. A curve on a
            further message: that message. Anything else: every OSC cue it
            carries - a cue pasted, a group put back by an undo. */
        if (parent.hasType (oscType) && (child.hasType (messageType) || child.hasType (curveType)))
            touchedCues.insert (parent[idProperty].toString().toStdString());
        else if (parent.hasType (messageType) && child.hasType (curveType))
            touchedRows.insert (parent[idProperty].toString().toStdString());
        else
            touchCuesUnder (child);
    }

    void MessageRows::valueTreePropertyChanged (juce::ValueTree& node, const juce::Identifier&)
    {
        /*  A VALUE: the message it is a value of, or the curve on a cue's own
            message. An OSC cue's own rows are the rest of the show's half. */
        if (node.hasType (messageType))
        {
            touchedRows.insert (node[idProperty].toString().toStdString());
        }
        else if (node.hasType (curveType))
        {
            const auto parent = node.getParent();

            if (parent.hasType (messageType))
                touchedRows.insert (parent[idProperty].toString().toStdString());
            else
                touchedRows.insert (node[idProperty].toString().toStdString());
        }
    }

    void MessageRows::valueTreeChildAdded (juce::ValueTree& parent, juce::ValueTree& child)
    {
        touchChild (parent, child);
    }

    void MessageRows::valueTreeChildRemoved (juce::ValueTree& parent, juce::ValueTree& child, int)
    {
        touchChild (parent, child);
    }

    void MessageRows::valueTreeChildOrderChanged (juce::ValueTree& parent, int, int)
    {
        if (parent.hasType (oscType))
            touchedCues.insert (parent[idProperty].toString().toStdString());
    }

    bool MessageRows::refresh()
    {
        //  A show taken over is a new root: listened to from now, and all of it made again.
        if (watched != document.root())
        {
            watched.removeListener (this);
            watched = document.root();
            watched.addListener (this);
            everything = true;
        }

        auto changed = built == nullptr;

        if (everything)
        {
            everything = false;
            changed = true;

            cues.clear();
            rows.clear();
            touchedCues.clear();
            touchedRows.clear();

            //  Where the walk publishes a cue: the lists, and all they hold.
            touchCuesUnder (watched.getChildWithName ("Lists"));
        }

        //  The cues first: a message they make again needs nothing more.
        for (const auto& cueId : std::exchange (touchedCues, {}))
        {
            remakeCue (cueId);
            changed = true;
        }

        for (const auto& rowId : std::exchange (touchedRows, {}))
            changed = remakeRows (rowId) || changed;

        if (changed)
            assemble();

        return changed;
    }

    void MessageRows::remakeCue (const std::string& cueId)
    {
        const auto cue = document.findById (cueId);
        const auto before = cues.find (cueId);

        CueEntry now;

        /*  ONE IT NO LONGER PUBLISHES - taken away, or never under a list, which
            is where the walk finds a cue - leaves nothing behind. */
        const auto underLists = [] (juce::ValueTree node)
        {
            for (node = node.getParent(); node.isValid(); node = node.getParent())
                if (node.hasType ("Lists"))
                    return true;

            return false;
        };

        const auto published = cue.isValid() && cue.hasType (oscType) && underLists (cue);

        if (published)
        {
            int index = 0;

            for (const auto& child : cue)
            {
                if (! child.hasProperty (idProperty))
                    continue;

                const auto isMessage = child.hasType (messageType);

                if (! isMessage && ! child.hasType (curveType))
                    continue;

                const auto childId = child[idProperty].toString().toStdString();
                const auto place = isMessage ? index++ : -1;
                auto& kept = rows[childId];

                (isMessage ? now.messages : now.curves).push_back (childId);

                /*  MADE AGAIN ONLY WHAT MOVED: a message new to the cue, one
                    whose place changed, or one whose value an edit touched. */
                if (kept.cue == cueId && kept.index == place && ! kept.nodes.empty()
                      && touchedRows.erase (childId) == 0)
                    continue;

                kept.cue = cueId;
                kept.index = place;
                kept.nodes.clear();

                if (isMessage)
                    collectMessage (child, cueId, place, kept.nodes);
                else
                    collectCurve (child, cueId, {}, kept.nodes);

                ++made;
            }
        }

        /*  WHAT IT HELD AND HOLDS NO LONGER, let go - unless another cue has
            taken it since, which made it again as its own. */
        if (before != cues.end())
        {
            std::set<std::string> holds (now.messages.begin(), now.messages.end());
            holds.insert (now.curves.begin(), now.curves.end());

            for (const auto* list : { &before->second.messages, &before->second.curves })
                for (const auto& gone : *list)
                    if (! holds.contains (gone))
                        if (const auto found = rows.find (gone); found != rows.end() && found->second.cue == cueId)
                            rows.erase (found);
        }

        if (! published)
        {
            cues.erase (cueId);
            return;
        }

        const auto join = [] (const std::vector<std::string>& ids)
        {
            std::string text;

            for (const auto& id : ids)
                text += (text.empty() ? "" : " ") + id;

            return text;
        };

        now.messagesText = join (now.messages);
        now.curvesText = join (now.curves);
        cues[cueId] = std::move (now);
    }

    bool MessageRows::remakeRows (const std::string& rowId)
    {
        /*  A VALUE EDITED where the cue around it did not move: that message's
            rows alone, at the place its cue last gave it. One not held - taken
            away since, or under a cue the walk does not publish - is nothing. */
        const auto found = rows.find (rowId);
        const auto node = document.findById (rowId);

        if (found == rows.end() || ! node.isValid())
            return false;

        auto& kept = found->second;
        kept.nodes.clear();

        if (node.hasType (messageType))
            collectMessage (node, kept.cue, kept.index, kept.nodes);
        else if (node.hasType (curveType))
            collectCurve (node, kept.cue, {}, kept.nodes);

        ++made;
        return true;
    }

    void MessageRows::assemble()
    {
        std::size_t count = 0;

        for (const auto& entry : rows)
            count += entry.second.nodes.size();

        std::vector<Node> nodes;
        nodes.reserve (count);

        for (const auto& entry : rows)
            nodes.insert (nodes.end(), entry.second.nodes.begin(), entry.second.nodes.end());

        /*  `/godot/message`, `/godot/curve` and each one's container are this
            half's; the root and `/godot` the show's half's. The same messages
            in the same order - an edit of a value - sort as they did last time
            without a sort (§31.5). */
        sortWithContainers (nodes, { std::string (rootAddress), std::string (godot) }, false, &sort);

        built = std::make_shared<const std::vector<Node>> (std::move (nodes));
        ++builds;
    }

    //==============================================================================
    ParameterTree::ParameterTree (const doc::ShowDocument& documentToProject,
                                  const CommandRegistry& commandsToDescribe,
                                  const MountTable& mountsToPublish,
                                  const cue::RunTable& runsToPublish)
        : document (documentToProject),
          commands (commandsToDescribe),
          mounts (mountsToPublish),
          runs (runsToPublish)
    {
    }

    //==============================================================================
    void ParameterTree::rebuildDocumentPart()
    {
        /*  THE REVISIONS ARE READ FIRST, before a single table row is: a child
            that comes up while this rebuild runs bumps its table between the
            read below and the end, and a revision taken at the end would
            say the half is current when it published `loading`. The Linux
            CI job found it: a slow rebuild, a quick child, and an entry that
            read `loading` for the rest of the session. */
        const auto pluginRevisionSeen = pluginTable != nullptr ? pluginTable->revision() : 0;
        const auto catalogueRevisionSeen = catalogues != nullptr ? catalogues->revision() : 0;
        const auto liveRevisionSeen = liveEdits != nullptr ? liveEdits->revision() : 0;
        const auto knownRevisionSeen = knownList != nullptr ? knownList->revision() : 0;

        //  Every identified node indexed once, for every cue's automatic name.
        const cue::AutoNames autoNames { document.root() };

        //  As many as the last rebuild made: an edit moves a node or two (§31.5).
        std::vector<Node> nodes;
        nodes.reserve (documentNodesSeen);

        const auto showNode = document.root();

        walkPlugins() = { pluginTable,
                          std::max (1, static_cast<int> (showNode.getChildWithName ("Audio").getProperty ("channelsPerTrack", 2))) };

        /*  THE MESSAGES ARE THEIR OWN HALF'S (namespace draft §88, AUV), for the
            length of this walk and no longer. */
        struct BulkScope
        {
            explicit BulkScope (const MessageRows& rows) { walkBulk().rows = &rows; }
            ~BulkScope() { walkBulk().rows = nullptr; }

            BulkScope (const BulkScope&) = delete;
            BulkScope& operator= (const BulkScope&) = delete;
        } bulkScope { messageRows };

        //----------------------------------------------------------------------
        // /godot/document — the rows that persist, read off the root: the
        // show format's own version, and the edit lock, which persists in
        // state.xml rather than show.xml and is published from here all the
        // same. The split is the persist column and not how often a value
        // changes. The rows that persist nowhere are runtime state and live on
        // the other side.
        for (const auto* row : doc::Schema::rowsForOwner ("document"))
        {
            if (row->persist == doc::Persist::none)
                continue;

            const doc::Attribute attribute { doc::Schema::rootElement, row };

            nodes.push_back (makeLeaf (std::string (godot) + "/document/" + std::string (row->name),
                                       *row, storedText (attribute, showNode)));
        }

        //----------------------------------------------------------------------
        /*  Every declared slot, in the order the document keeps them: a mount's
            processor inputs first, because mounts are written before the audio
            section, then the rack's channels. Gathered while the containers are
            walked rather than by a second traversal. */
        std::vector<std::string> slotOrder;
        std::vector<std::string> rackOrder;

        /*  And every cue, for the same reason and out of the same walk: the
            runtime half publishes `prepare` against it. See
            `ParameterTree::declaredCues`. */
        std::vector<std::string> cueOrder;

        /*  And every media cue with the file it names, for `hash`. See
            `ParameterTree::declaredMedia`. */
        std::vector<std::pair<std::string, std::string>> mediaOrder;

        /*  And every list, for `aim`, `solve` and `statePosition` - three more
            answers that are about a session rather than about a show. */
        std::vector<std::string> listOrder;

        /*  And every DCA, for its `trim` - what a fader is doing tonight, which
            the runtime half publishes. */
        std::vector<std::string> dcaOrder;
        std::vector<std::string> canvasOrder;
        std::vector<std::string> videoOutputOrder;
        std::vector<std::string> videoInputOrder;
        std::vector<std::string> videoInsertOrder;
        std::vector<std::string> serialOrder;
        std::vector<std::string> pluginOrder;
        std::vector<DeclaredInput> inputOrder;

        /*  And every strip, for what it is riding and its word. */
        std::vector<DeclaredStrip> stripOrder;

        /*  And every surface, for the page its rotaries show (2026-09-25). */
        std::vector<std::string> surfaceOrder;
        std::vector<std::string> mountOrder;

        for (const auto& container : showNode)
        {
            const auto containerName = container.getType().toString().toStdString();

            if (containerName == "Lists")
            {
                /*  THE COLLECTION'S OWN NODES, which §2.3 of the namespace draft
                    promised in Phase 1 and could not have then: they need a
                    parameter-table owner for the container itself, and there was
                    one list, so there was nothing for a focus to be exclusive
                    about. Parallel lists give it something.

                    `/godot/list/order` is the roster and `/godot/list/focus` is
                    which of them GO acts on - both at the container address,
                    beside `/godot/list/<id>/standby`, because they are one thing
                    read two ways. */
                for (const auto* row : doc::Schema::rowsForOwner ("lists"))
                {
                    const doc::Attribute attribute { "Lists", row };
                    const auto name = std::string (row->name);

                    /*  WHAT DOH! WOULD TAKE BACK (2026-10-01) is what the
                        machine is doing, not the show: the runtime half
                        publishes it, every tick. */
                    if (name == "doh" || name == "dohForget" || name == "dohReport")
                        continue;

                    const auto text = name == "order" ? orderOf (container)
                                                      : storedText (attribute, container);

                    nodes.push_back (makeLeaf (std::string (godot) + "/list/" + name,
                                               *row, text));
                }

                for (const auto& list : container)
                {
                    const auto id = list[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/list/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner ("list"))
                    {
                        const doc::Attribute attribute { "List", row };
                        const auto name = std::string (row->name);

                        /*  `aim`, `solve` and `statePosition` are NOT emitted
                            here. None of them is about the show: an aim is
                            where somebody's finger is, a solve is the answer to
                            that question, and a state position is where a jump
                            landed - so all three change while nothing about the
                            document does, and this half is a cache. The runtime
                            half emits them, against the roster this walk leaves
                            behind. Same rule as a cue's `prepare` and a slot's
                            `holder`. */
                        if (name == "aim" || name == "solve" || name == "statePosition" || name == "loaded"
                             || name == "history" || name == "resume")
                            continue;

                        const auto section = list.getChildWithName ("Persistent");

                        const auto text
                            = name == "order"           ? orderOf (list)
                            : name == "persistentOrder" ? orderOf (section)
                            : name == "persistent"      ? (section.isValid()
                                                             ? section[idProperty].toString()
                                                                                  .toStdString()
                                                             : std::string {})
                                                        : storedText (attribute, list);

                        nodes.push_back (makeLeaf (base + "/" + name, *row, text));
                    }

                    listOrder.push_back (id);

                    int index = 0;

                    for (const auto& cue : list)
                    {
                        /*  THE SECTION IS NOT A CUE, though it carries an
                            identifier so that `cue.create` can name it as a
                            parent. Its cues are collected after the members,
                            with the role that says where they sit. */
                        if (cue.getType().toString() == "Persistent")
                            continue;

                        if (cue.hasProperty (idProperty))
                            collectCue (cue, id, index++, nodes, durations, cueOrder, mediaOrder,
                                        analysis, samplerLayout, liveEdits, autoNames);
                    }

                    if (const auto section = list.getChildWithName ("Persistent");
                        section.isValid())
                    {
                        int persistentIndex = 0;

                        for (const auto& cue : section)
                            if (cue.hasProperty (idProperty))
                                collectCue (cue, id, persistentIndex++, nodes, durations,
                                            cueOrder, mediaOrder, analysis, samplerLayout,
                                            liveEdits, autoNames, "persistent");
                    }
                }
            }
            else if (containerName == "Mounts")
            {
                for (const auto& mount : container)
                {
                    const auto id = mount[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/mount/" + id;
                    mountOrder.push_back (id);

                    for (const auto* row : doc::Schema::rowsForOwner ("mount"))
                    {
                        const doc::Attribute attribute { "Mount", row };
                        const auto name = std::string (row->name);

                        /*  LISTEN moves with no command: the runtime half's.
                            So does the link (DP.6), on its own thread. */
                        if (name == "listen" || name == "link" || name == "linkProblem" || name == "certificate")
                            continue;

                        /*  `loaded` and `nodeCount` describe what the engine did
                            with the mount rather than what the file says, so
                            they come from the mount table and not from the
                            document. They are the honest answer to "did that
                            actually work", which is the question somebody asks
                            when a target is not responding. */
                        std::string text;

                        if (name == "loaded")
                            text = mounts.isLoaded (id) ? "true" : "false";
                        else if (name == "nodeCount")
                            text = std::to_string (mounts.nodeCount (id));
                        else if (name == "sent")
                            text = std::to_string (sender != nullptr ? sender->sentFor (id) : 0u);
                        else if (name == "heard")
                            text = std::to_string (mounts.heardOf (id));
                        else if (name == "leader")
                            text = mounts.leaderOf (id);
                        else if (name == "problem")
                            text = mounts.problemOf (id);
                        else if (name == "presetUpdate")
                            text = newerPresetFor (presets, mount.getProperty ("preset").toString().toStdString());
                        else if (name == "lastReply")
                            text = mounts.lastReplyOf (id);
                        else
                            text = storedText (attribute, mount);

                        nodes.push_back (makeLeaf (base + "/" + name, *row, text));
                    }

                    /*  AND THE INPUTS THE SHOW USES OF IT (decision P). The
                        processor could describe its own - §3.9b marks that
                        *(proposed)* - and the author's decision is that the SHOW
                        declares them and the mounted namespace is what a
                        validate pass checks against. How many inputs of a
                        processor a show is using is something somebody decided
                        (§4.10), and a pool that changed when a processor was
                        reconfigured would change a show nobody had edited. */
                    for (const auto& slot : mount)
                    {
                        if (slot.getType().toString() != "Slot")
                            continue;

                        collectSlot (slot, "Slot", "processorInput", "processorInput",
                                     analysis, nodes);

                        if (const auto slotId = slot[idProperty].toString().toStdString();
                            ! slotId.empty())
                            slotOrder.push_back (slotId);
                    }
                }
            }
            else if (containerName == "MidiPorts")
            {
                /*  THE PORTS THE SHOW DECLARES, and which cable each one
                    turned out to be.

                    The NAME of the device is the show's, because it is what
                    somebody decided and what reads sensibly at another venue
                    (§4.10) - `audio/outputDevice` is the same shape. Whether
                    anything is behind it TONIGHT is not: `bound` and `problem`
                    are what the machine found, so they come from the port
                    table and are never stored, exactly as a mount's `loaded`
                    does two branches up. */
                /*  AND THEIR ORDER, as every other list publishes it (the
                    author, 2026-11-23: an added port landed at the top of the
                    MIDI tab, where its identifier happened to sort). */
                for (const auto* row : doc::Schema::rowsForOwner ("ports"))
                    if (row->name == "order")
                        nodes.push_back (makeLeaf (std::string (godot) + "/port/order", *row,
                                                   orderOf (container, "Port")));

                /*  WINDOWS' MIDI SERVICE STUCK (midi/MidiService.h, 2026-12-01):
                    a port with no device whose device Windows says is plugged
                    in and working. Its sentence says so in place of "no MIDI
                    device", and `ports/stuck` names the devices, which is what
                    Show settings > MIDI offers its restart by. */
                const auto stuckFor = [this] (const juce::ValueTree& port)
                {
                    if (ports == nullptr || ports->plugged().empty()
                          || ports->isBound (port[idProperty].toString().toStdString()))
                        return std::vector<std::string> {};

                    /*  BUT NOT A SIDE WHOSE NAME THIS MACHINE LISTS (second reading
                        2026-12-28): the service gave it a port. Two interfaces of
                        a make have one name, and with one of them out the other is
                        what is plugged in: its port was told to restart the
                        service, which cuts every MIDI device, in place of being
                        told that another is here. By the whole name, and not by a
                        part of it: an extender that is listed says nothing of the
                        X-Touch beside it. */
                    std::vector<std::string> missing;

                    const auto side = [&missing] (const std::string& wanted, const auto& devices)
                    {
                        if (std::none_of (devices.begin(), devices.end(),
                                          [&wanted] (const auto& device) { return midi::sameMake (device.name, wanted); }))
                            missing.push_back (wanted);
                    };

                    side (port["inputDevice"].toString().toStdString(), ports->inputs());
                    side (port["outputDevice"].toString().toStdString(), ports->outputs());
                    return midi::stuckAmong (missing, ports->plugged());
                };

                {
                    std::vector<std::string> stuck;

                    for (const auto& port : container)
                        for (const auto& device : stuckFor (port))
                            if (std::find (stuck.begin(), stuck.end(), device) == stuck.end())
                                stuck.push_back (device);

                    std::string text;

                    for (const auto& device : stuck)
                        text += (text.empty() ? "" : "\n") + device;

                    for (const auto* row : doc::Schema::rowsForOwner ("ports"))
                        if (row->name == "stuck")
                            nodes.push_back (makeLeaf (std::string (godot) + "/port/stuck", *row, text));
                }

                for (const auto& port : container)
                {
                    const auto id = port[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/port/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner ("port"))
                    {
                        const doc::Attribute attribute { "Port", row };
                        const auto name = std::string (row->name);

                        std::string text;

                        if (name == "bound")
                            text = ports != nullptr && ports->isBound (id) ? "true" : "false";
                        else if (name == "problem")
                        {
                            const auto stuck = stuckFor (port);
                            text = ! stuck.empty() ? midi::stuckSentence (stuck.front())
                                 : ports != nullptr ? ports->problemOf (id) : std::string {};
                        }
                        else
                            text = storedText (attribute, port);

                        nodes.push_back (makeLeaf (base + "/" + name, *row, text));
                    }
                }
            }
            else if (containerName == "Network")
            {
                /*  THE SHOW'S OWN NETWORK SIDE, which today is one decision:
                    whether a message from a sender nobody declared is obeyed.

                    The STORED half only, like Audio below and for the same
                    reason - how many datagrams have been refused is what the
                    machine has been doing, not what anybody decided, and this
                    half is cached against the document. It is published on the
                    runtime side beside the tick. */
                for (const auto* row : doc::Schema::rowsForOwner ("network"))
                {
                    if (row->persist == doc::Persist::none)
                        continue;

                    const doc::Attribute attribute { "Network", row };

                    nodes.push_back (makeLeaf (std::string (godot) + "/network/"
                                                 + std::string (row->name),
                                               *row, storedText (attribute, container)));
                }
            }
            else if (containerName == "Sync")
            {
                /*  THE SHOW'S TIMECODE SETTINGS (namespace draft §59): the
                    STORED half, as Network's - the rate and where the code
                    leaves are what somebody decided; how late MTC has been is
                    what the machine did, and the runtime half publishes it. */
                for (const auto* row : doc::Schema::rowsForOwner ("sync"))
                {
                    if (row->persist == doc::Persist::none)
                        continue;

                    const doc::Attribute attribute { "Sync", row };

                    nodes.push_back (makeLeaf (std::string (godot) + "/sync/" + std::string (row->name),
                                               *row, storedText (attribute, container)));
                }
            }
            else if (containerName == "Surfaces")
            {
                /*  THE CONTROL SURFACES THE SHOW DECLARES (PRD §3.16, Phase 6),
                    and every strip on them as a slot of the fourth kind.

                    WHAT A SURFACE IS belongs to the show - its name, its
                    profile, the ports it is on - and WHETHER ANYTHING ANSWERS
                    TONIGHT does not: `connected`, `problem` and `serial` come
                    from the surface table the bridge fills, exactly as a port's
                    `bound` comes from the port table two branches up. A virtual
                    surface is the client's own panel and always connected. */
                for (const auto* row : doc::Schema::rowsForOwner ("surfaces"))
                {
                    const auto name = std::string (row->name);
                    std::string text;

                    if (name == "order")
                        text = orderOf (container, "Surface");

                    /*  THE AIM, from the table `surface.aim` writes - cached
                        here safely because every applied command rebuilds
                        this half, and that includes the aim's own. A cue
                        deleted since is no aim: empty, and an Undo of the
                        delete brings it back, since the table still names it. */
                    if (name == "aim" && surfaces != nullptr && ! surfaces->aim().empty()
                          && document.findById (surfaces->aim()).isValid())
                        text = surfaces->aim();

                    /*  THE MASTER DIAL'S NUMBER, the same way: an address that
                        names nothing any more - its cue deleted, its send
                        removed - is no dial, and an Undo brings it back. */
                    if (name == "dial" && surfaces != nullptr && ! surfaces->dial().address.empty()
                          && document.resolve (surfaces->dial().address).isValid())
                        text = surfaces->dial().address;

                    /*  THE CUE THE FADERS ARE FLIPPED TO (namespace draft §34),
                        from the table the `lane.*` commands move - every one of
                        them a command, so this half is rebuilt when they apply.
                        The RIDES are the runtime half's: they move every tick. */
                    if (name == "laneRide" || ! cue::paramOfRideRow (name).empty())
                        continue;

                    if (name == "lane" && lanes != nullptr && ! lanes->cue().empty()
                          && document.findById (lanes->cue()).isValid())
                        text = lanes->cue();

                    /*  ITS ARMED LANES, in strip order, as the REC lights show
                        them. */
                    if (name == "laneRec" && lanes != nullptr)
                    {
                        for (const auto& key : cue::flippedLanes (document))
                            if (lanes->isArmed (key))
                                text += (text.empty() ? "" : " ") + key;

                        //  And the EQ's and the dynamics' RECs after them (153).
                        for (const auto family : { cue::eqLaneKey, cue::dynLaneKey })
                            if (lanes->isArmed (std::string (family)))
                                text += (text.empty() ? "" : " ") + std::string (family);
                    }

                    if (name == "laneRecording")
                        text = lanes != nullptr && lanes->recording ? "true" : "false";

                    //  And the lane looked at (169, BSS): a command's, as the others here.
                    if (name == "laneShown" && lanes != nullptr && lanes->flipped())
                        text = lanes->shown;

                    /*  AND WHAT THE LAST PASS ENDED IN (namespace draft §30.4):
                        written by `lane.stop`'s handler, a command, so this
                        half is rebuilt when it changes. */
                    if (name == "lanePass" && lanes != nullptr)
                        text = lanes->lastPass;

                    nodes.push_back (makeLeaf (std::string (godot) + "/surface/" + name,
                                               *row, text));
                }

                for (const auto& declared : container)
                {
                    const auto id = declared[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/surface/" + id;
                    const auto profile = declared[juce::Identifier ("profile")].toString().toStdString();
                    const auto isVirtual = profile.empty() || profile == "virtual";
                    const auto status = surfaces != nullptr ? surfaces->statusOf (id)
                                                            : surface::SurfaceTable::Status {};

                    int stripCount = 0;

                    for (const auto& strip : declared)
                        if (strip.getType().toString() == "Strip")
                            ++stripCount;

                    surfaceOrder.push_back (id);

                    for (const auto* row : doc::Schema::rowsForOwner ("surface"))
                    {
                        const doc::Attribute attribute { "Surface", row };
                        const auto name = std::string (row->name);

                        /*  THE PAGE ROWS ARE THE RUNTIME HALF'S: a page moves
                            with no command, so a cached copy would freeze. */
                        if (isPageRow (name))
                            continue;

                        std::string text;

                        if (name == "strips")
                            text = std::to_string (stripCount);
                        else if (name == "connected")
                            text = isVirtual || status.connected ? "true" : "false";
                        else if (name == "problem")
                            text = isVirtual ? std::string {} : status.problem;
                        else if (name == "serial")
                            text = status.serial;
                        else if (name == "model")
                            text = status.model;
                        else
                            text = storedText (attribute, declared);

                        nodes.push_back (makeLeaf (base + "/" + name, *row, text));
                    }

                    /*  AND ITS STRIPS, published at /godot/slot/<id> beside the
                        processor inputs and the rack's channels: a run holds
                        one and waits for one the way a Feed holds a slot, so
                        a client reading who holds what reads one table. */
                    int position = 0;

                    for (const auto& strip : declared)
                    {
                        if (strip.getType().toString() != "Strip")
                            continue;

                        const std::map<std::string, std::string> derivedRows {
                            { "surface",  id },
                            { "index",    std::to_string (position++) },
                            { "endpoint", profile == "midiPads" ? "gate" : "absolute" } };

                        collectSlot (strip, "Strip", "strip", "strip", analysis, nodes,
                                     &derivedRows);

                        if (const auto stripId = strip[idProperty].toString().toStdString();
                            ! stripId.empty())
                        {
                            slotOrder.push_back (stripId);

                            const auto stripBase = std::string (godot) + "/slot/" + stripId + "/";
                            stripOrder.push_back ({ stripId,
                                                    document.getAttribute (stripBase + "role")
                                                        .value_or (std::string {}),
                                                    document.getAttribute (stripBase + "dca")
                                                        .value_or (std::string {}),
                                                    document.getAttribute (stripBase + "binding")
                                                        .value_or (std::string {}),
                                                    position - 1,
                                                    profile == "midiPads" });
                        }
                    }
                }
            }
            else if (containerName == "Dcas")
            {
                /*  THE DCAS (PRD §3.28): a name, a short name, the DCA each sits
                    inside. The TRIM is not here - it is what a fader is doing
                    tonight, not a decision, and this half is a cache rebuilt
                    when the show changes; the runtime half publishes it. */
                for (const auto* row : doc::Schema::rowsForOwner ("dcas"))
                {
                    const auto name = std::string (row->name);
                    const auto text = name == "order" ? orderOf (container, "Dca") : std::string {};

                    nodes.push_back (makeLeaf (std::string (godot) + "/dca/" + name, *row, text));
                }

                for (const auto& dca : container)
                {
                    const auto id = dca[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/dca/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner ("dca"))
                    {
                        const auto name = std::string (row->name);

                        if (name == "trim")
                            continue;

                        const doc::Attribute attribute { "Dca", row };
                        nodes.push_back (makeLeaf (base + "/" + name, *row,
                                                   storedText (attribute, dca)));
                    }

                    dcaOrder.push_back (id);
                }
            }
            else if (containerName == "Bindings")
            {
                /*  THE SHOW'S BINDINGS (namespace draft §74): every row of each,
                    as the show holds it, and their order. Whether one is armed
                    now is the runtime's, not this half's. */
                for (const auto* row : doc::Schema::rowsForOwner ("bindings"))
                {
                    const auto name = std::string (row->name);
                    const auto text = name == "order" ? orderOf (container, "Binding") : std::string {};

                    nodes.push_back (makeLeaf (std::string (godot) + "/binding/" + name, *row, text));
                }

                for (const auto& binding : container)
                {
                    const auto id = binding[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/binding/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner ("binding"))
                    {
                        const doc::Attribute attribute { "Binding", row };
                        nodes.push_back (makeLeaf (base + "/" + std::string (row->name), *row,
                                                   storedText (attribute, binding)));
                    }
                }
            }
            else if (containerName == "CueTemplates")
            {
                /*  THE SHOW'S CUE TEMPLATES (namespace draft §38): each one's
                    name, kind and parts, and their order - what the Add menu
                    offers and Apply template names. */
                for (const auto* row : doc::Schema::rowsForOwner ("cueTemplates"))
                    if (row->name == "order")
                        nodes.push_back (makeLeaf (std::string (godot) + "/cueTemplate/order", *row,
                                                   orderOf (container, "CueTemplate")));

                for (const auto& object : container)
                {
                    const auto id = object[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/cueTemplate/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner ("cueTemplate"))
                    {
                        if (row->persist == doc::Persist::none)
                            continue;

                        const doc::Attribute attribute { "CueTemplate", row };
                        nodes.push_back (makeLeaf (base + "/" + std::string (row->name), *row,
                                                   storedText (attribute, object)));
                    }
                }
            }
            else if (containerName == "SerialPorts")
            {
                /*  THE SHOW'S SERIAL PORTS (namespace draft §51, ACR): what the
                    show decided - name, path, speed, framing, rx and tx. How a
                    port is tonight is the runtime half's. */
                for (const auto& object : container)
                {
                    const auto id = object[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/serial/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner ("serial"))
                    {
                        if (row->persist == doc::Persist::none)
                            continue;

                        const doc::Attribute attribute { "Serial", row };
                        nodes.push_back (makeLeaf (base + "/" + std::string (row->name), *row,
                                                   storedText (attribute, object)));
                    }

                    serialOrder.push_back (id);
                }
            }
            else if (containerName == "VideoInputs" || containerName == "VideoInserts")
            {
                /*  THE SHOW'S VIDEO INPUTS AND INSERTS (namespace draft §44, YB,
                    YE): what the show decided - each one's name, kind and the
                    names it takes in and sends under. Whether pictures arrive
                    tonight, and what other programs offer, is the runtime
                    half's, as an output's frames are. */
                const auto isInputs = containerName == "VideoInputs";
                const auto segment = std::string (isInputs ? "videoInput" : "videoInsert");
                const char* const element = isInputs ? "VideoInput" : "VideoInsert";

                for (const auto* row : doc::Schema::rowsForOwner (isInputs ? "videoInputs" : "videoInserts"))
                    if (row->name == "order")
                        nodes.push_back (makeLeaf (std::string (godot) + "/" + segment + "/order", *row,
                                                   orderOf (container, element)));

                for (const auto& object : container)
                {
                    const auto id = object[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/" + segment + "/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner (segment))
                    {
                        if (row->persist == doc::Persist::none)
                            continue;

                        const doc::Attribute attribute { element, row };
                        nodes.push_back (makeLeaf (base + "/" + std::string (row->name), *row,
                                                   storedText (attribute, object)));
                    }

                    (isInputs ? videoInputOrder : videoInsertOrder).push_back (id);
                }
            }
            else if (containerName == "Canvases" || containerName == "VideoOutputs")
            {
                /*  PHASE 8a'S CANVASES AND OUTPUTS (namespace draft 35): what
                    the show decided - names, sizes, which canvas an output
                    shows and on which display. What the machine found tonight -
                    the displays it has, the renderer, whether an output is
                    bound and how its frames are going - is the runtime half's,
                    as a DCA's trim is: this half is a cache. */
                const auto isCanvases = containerName == "Canvases";
                const auto segment = std::string (isCanvases ? "canvas" : "videoOutput");
                const char* const element = isCanvases ? "Canvas" : "VideoOutput";

                for (const auto* row : doc::Schema::rowsForOwner (isCanvases ? "canvases" : "videoOutputs"))
                    if (row->name == "order")
                        nodes.push_back (makeLeaf (std::string (godot) + "/" + segment + "/order", *row,
                                                   orderOf (container, element)));

                for (const auto& object : container)
                {
                    const auto id = object[idProperty].toString().toStdString();

                    if (id.empty())
                        continue;

                    const auto base = std::string (godot) + "/" + segment + "/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner (isCanvases ? "canvas" : "videoOutput"))
                    {
                        if (row->persist == doc::Persist::none)
                            continue;

                        const doc::Attribute attribute { element, row };

                        /*  A CANVAS'S CURVE as a locked show rides it (§109,
                            BBN), at the address a client reads it at. */
                        const auto* ridingCurve = isCanvases && row->name == "dcaCurve" && liveEdits != nullptr
                                                    ? liveEdits->rowOf (id, "dcaCurve")
                                                    : nullptr;

                        nodes.push_back (makeLeaf (base + "/" + std::string (row->name), *row,
                                                   ridingCurve != nullptr ? *ridingCurve : storedText (attribute, object)));
                    }

                    /*  AN OUTPUT'S ZONES (namespace draft 40, WY): its children,
                        bottom first, each at /godot/zone/<id> with the output it
                        is on beside what it stores. */
                    if (! isCanvases)
                    {
                        std::string zoneOrder;

                        for (const auto& zone : object)
                        {
                            if (! zone.hasType ("Zone"))
                                continue;

                            const auto zoneId = zone[idProperty].toString().toStdString();

                            if (zoneId.empty())
                                continue;

                            zoneOrder += (zoneOrder.empty() ? "" : " ") + zoneId;
                            const auto zoneBase = std::string (godot) + "/zone/" + zoneId;

                            for (const auto* row : doc::Schema::rowsForOwner ("zone"))
                            {
                                if (row->name == "output")
                                {
                                    nodes.push_back (makeLeaf (zoneBase + "/output", *row, id));
                                    continue;
                                }

                                if (row->persist == doc::Persist::none)
                                    continue;

                                const doc::Attribute attribute { "Zone", row };
                                nodes.push_back (makeLeaf (zoneBase + "/" + std::string (row->name), *row,
                                                           storedText (attribute, zone)));
                            }
                        }

                        for (const auto* row : doc::Schema::rowsForOwner ("videoOutput"))
                            if (row->name == "zones")
                                nodes.push_back (makeLeaf (base + "/zones", *row, zoneOrder));
                    }

                    (isCanvases ? canvasOrder : videoOutputOrder).push_back (id);
                }
            }
            else if (containerName == "Audio")
            {
                /*  The one container that publishes attributes of its own -
                    but only the STORED one. `tracks` is what the author
                    decided, so it belongs to this half, which is rebuilt when
                    the document changes.

                    `device`, `outputs` and `status` are what the machine
                    happens to be doing (PRD §4.10), and this half is CACHED:
                    published from here they would be frozen at whatever they
                    were when the document last changed, which for a show that
                    is running and not being edited means for ever. They are
                    emitted on the runtime side instead, beside the tick and
                    the lateness, exactly like /godot/document's runtime half. */
                for (const auto* row : doc::Schema::rowsForOwner ("audio"))
                {
                    const auto name = std::string (row->name);

                    /*  THE MIX CHANNELS, IN OUTPUT ORDER (2026-09-25): a
                        reading of the show and nothing the machine is doing,
                        so from this half although nothing stores it - what a
                        surface's Send page walks, one rotary a channel. */
                    if (name == "mixes")
                    {
                        nodes.push_back (makeLeaf (std::string (godot) + "/audio/mixes", *row,
                                                   mixesOf (container)));
                        continue;
                    }

                    if (row->persist == doc::Persist::none)
                        continue;

                    const doc::Attribute attribute { "Audio", row };

                    nodes.push_back (makeLeaf (std::string (godot) + "/audio/" + name,
                                               *row, storedText (attribute, container)));
                }

                for (const auto& bus : container)
                {
                    /*  THE RACK IS PASSED OVER HERE by the guard below rather
                        than by a name test: `Rack` is a container element and
                        carries no identifier, exactly like `Mounts`. Had it
                        carried one, `/godot/bus` would have grown a bus with a
                        default width and stopped being the show's buses.

                        AND BY ITS TYPE AS WELL, since the named inputs (Phase
                        9b): anything identified under <Audio> that is not a
                        bus must never be published as one. */
                    const auto id = bus[idProperty].toString().toStdString();

                    if (id.empty() || ! bus.hasType ("Bus"))
                        continue;

                    const auto base = std::string (godot) + "/bus/" + id;

                    for (const auto* row : doc::Schema::rowsForOwner ("bus"))
                    {
                        const doc::Attribute attribute { "Bus", row };
                        const auto name = std::string (row->name);

                        /*  `usage` and `overlaps` ARE FROM HERE, exactly as a
                            slot's are and for the same reason: they change
                            when somebody edits the show and at no other time,
                            so they are a reading of the document like `name`
                            and `width`, and this is the cached half. Empty for
                            a mix channel, because nothing about a mix is a
                            claim. */
                        /*  A FLIPPED FADER'S RIDE is the runtime half's: it
                            moves every tick (namespace draft §34). */
                        if (name == "laneRide" || name == "panRide")
                            continue;

                        /*  AND ITS TRIM as a locked show rides it (§109, BBN). */
                        const auto* ridingTrim = name == "trim" && liveEdits != nullptr ? liveEdits->rowOf (id, "trim")
                                                                                        : nullptr;

                        const auto text = name == "usage"       ? analysis.usageOf (id)
                                        : name == "overlaps"    ? analysis.overlapsOf (id)
                                        : ridingTrim != nullptr ? *ridingTrim
                                                                : storedText (attribute, bus);

                        nodes.push_back (makeLeaf (base + "/" + name, *row, text));
                    }
                }

                /*  THE NAMED INPUTS (Phase 9b, namespace draft §18.2): the
                    order a menu offers them in - by first logical input, then
                    identifier, as the outputs are read - and each one's rows
                    from the show. `meter` and `problem` are the runtime
                    half's, against the roster kept below. */
                {
                    std::vector<DeclaredInput> found;
                    const auto inputs = container.getChildWithName ("Inputs");

                    if (inputs.isValid())
                        for (const auto& input : inputs)
                        {
                            const auto id = input[idProperty].toString().toStdString();

                            if (id.empty() || ! input.hasType ("Input"))
                                continue;

                            /*  Through the schema's defaults, for the reason a
                                bus's width is: the canonical writer leaves out a
                                width of one and a first channel of nought. */
                            DeclaredInput shape;
                            shape.id = id;
                            shape.firstChannel = static_cast<int> (input.getProperty ("firstChannel", 0));
                            shape.width = std::max (1, static_cast<int> (input.getProperty ("width", 1)));
                            found.push_back (shape);

                            const auto base = std::string (godot) + "/input/" + id;

                            for (const auto* row : doc::Schema::rowsForOwner ("input"))
                            {
                                if (row->persist == doc::Persist::none)
                                    continue;

                                const doc::Attribute attribute { "Input", row };
                                nodes.push_back (makeLeaf (base + "/" + std::string (row->name), *row,
                                                           storedText (attribute, input)));
                            }
                        }

                    std::stable_sort (found.begin(), found.end(),
                                      [] (const DeclaredInput& a, const DeclaredInput& b)
                                      {
                                          if (a.firstChannel != b.firstChannel)
                                              return a.firstChannel < b.firstChannel;

                                          return a.id < b.id;
                                      });

                    std::string order;

                    for (const auto& shape : found)
                        order += (order.empty() ? "" : " ") + shape.id;

                    for (const auto* row : doc::Schema::rowsForOwner ("inputs"))
                        nodes.push_back (makeLeaf (std::string (godot) + "/input/" + std::string (row->name),
                                                   *row, std::string (row->name) == "order" ? order
                                                                                            : std::string {}));

                    inputOrder = std::move (found);
                }

                /*  The rack's channels, which are slots of the second kind
                    (§3.9e). The pool is declared here and Phase 9 puts the
                    tracks, the sends and the plugins inside a channel. */
                for (const auto& rack : container)
                {
                    if (rack.getType().toString() != "Rack")
                        continue;

                    for (const auto& channel : rack)
                    {
                        if (channel.getType().toString() != "Channel")
                            continue;

                        /*  ITS CHAIN, AND WHAT THE CHAIN DECLARES (Phase 9b): the
                            plugins in the order they process, and the worst
                            case of their delays - every plugin in - read off the
                            plugin table as each entry's own `latencySamples`
                            is, so it is shown the moment somebody adds one. */
                        std::map<std::string, std::string> chain;
                        std::string ids;
                        auto worst = 0;

                        for (const auto& entry : channel)
                        {
                            if (! entry.hasType ("Plugin"))
                                continue;

                            const auto entryId = entry[idProperty].toString().toStdString();
                            ids += (ids.empty() ? "" : " ") + entryId;

                            if (pluginTable != nullptr)
                                worst += std::max (0, pluginTable->statusOf (entryId).latencySamples);
                        }

                        chain["plugins"] = ids;
                        chain["latencySamples"] = std::to_string (worst);

                        /*  ITS TAKE AS TONIGHT'S GRAPH HOLDS IT (Phase 9c, §19.2):
                            the memory set aside, which moves at Load now and not
                            when the rows do, and a take a rebuild let go of. */
                        if (pluginTable != nullptr)
                        {
                            const auto built = pluginTable->builtTakeOf (channel[idProperty].toString().toStdString());
                            chain["takeMemory"] = osc::formatDouble (std::round (static_cast<double> (built.bytes) / 1.0e5) / 10.0);
                            chain["takeProblem"] = built.problem;
                        }

                        /*  WHAT THE TAKE IS DOING, off the account the take verbs
                            and the log move (9c.3): a thing it refused or did
                            by itself tonight says more than what a rebuild did. */
                        if (takes != nullptr)
                        {
                            const auto& take = takes->of (channel[idProperty].toString().toStdString());
                            chain["take"] = take.state;
                            chain["takeLength"] = osc::formatDouble (take.length);
                            chain["takeLayers"] = std::to_string (take.layers);
                            chain["loopIn"] = osc::formatDouble (take.loopIn);
                            chain["loopOut"] = osc::formatDouble (take.loopOut);
                            chain["keeping"] = take.keeping ? "true" : "false";
                            chain["kept"] = take.kept;

                            if (! take.problem.empty())
                                chain["takeProblem"] = take.problem;
                        }

                        collectSlot (channel, "Channel", "rackChannel", "rackChannel",
                                     analysis, nodes, &chain);

                        if (channel["access"].toString() == "shared")
                            collectAux (channel, nodes, liveEdits);

                        if (const auto channelId = channel[idProperty].toString().toStdString();
                            ! channelId.empty())
                        {
                            slotOrder.push_back (channelId);
                            rackOrder.push_back (channelId);
                        }
                    }
                }

                /*  THE PLUGIN SET (Phase 9a, decision AE): the processors this
                    show carries on every voice, in document order - which is
                    the order of the chain. The four rows the machine fills are
                    read off the plugin table and published from this half as a
                    surface's `connected` is: the host that fills the table
                    marks the tree stale when they change. The container's own
                    rows are published whether or not the container exists, so
                    a show with no set reads an empty order rather than nothing. */
                {
                    const auto plugins = container.getChildWithName ("Plugins");

                    /*  WHETHER THE SET DIFFERS FROM THE GRAPH (2026-09-26): an
                        entry added, taken out or moved since the graph was
                        built. The graph is fixed when it is built, so this is
                        what Load now is for; with no graph there is nothing to
                        differ from. */
                    const auto order = plugins.isValid() ? orderOf (plugins, "Plugin") : std::string {};
                    auto setChanged = false;

                    if (pluginTable != nullptr && pluginTable->hasGraph())
                    {
                        /*  THE SET IS NOT THE GRAPH'S SHAPE ANY MORE (namespace
                            draft §133, stage 4): a plugin added on a cue is
                            given a child with nothing rebuilt. The PLACES are:
                            a cue with more inserts than a voice was built
                            with places is what Load now is still for. */
                        const auto places = pluginTable->builtPlaces();

                        const auto walk = [&setChanged, places] (const juce::ValueTree& at, auto&& recurse) -> void
                        {
                            for (const auto child : at)
                            {
                                if (child.hasType ("Media")
                                      && static_cast<int> (cue::ownChainOf (child).size()) > places)
                                    setChanged = true;

                                recurse (child, recurse);
                            }
                        };

                        if (places > 0)
                            walk (container.getParent().getChildWithName ("Lists"), walk);

                        /*  AND THE RACK (Phase 9b): a channel added, taken out,
                            or its chain changed since the graph was built is
                            as much a thing Load now is for. */
                        std::map<std::string, std::vector<std::string>> declaredRack;

                        for (const auto& channel : container.getChildWithName ("Rack"))
                        {
                            if (! channel.hasType ("Channel"))
                                continue;

                            const auto channelId = channel[idProperty].toString().toStdString();
                            auto& chainIds = declaredRack[channelId];

                            /*  AND ITS RECORDER (Phase 9c, §19.2): the take's
                                length, its layers and which plugins sit before
                                it are the graph's shape as much as the chain is. */
                            const auto seconds = static_cast<double> (channel.getProperty ("takeSeconds", 0.0));
                            const auto layers = static_cast<int> (channel.getProperty ("layers", 4));
                            std::vector<std::string> before;

                            for (const auto& entry : channel)
                                if (entry.hasType ("Plugin"))
                                {
                                    chainIds.push_back (entry[idProperty].toString().toStdString());

                                    if (seconds > 0.0 && entry.getProperty ("side", "after").toString() == "before")
                                        before.push_back (entry[idProperty].toString().toStdString());
                                }

                            const auto built = pluginTable->builtTakeOf (channelId);

                            setChanged = setChanged || std::abs (seconds - built.seconds) > 1.0e-9
                                           || (seconds > 0.0 && layers != built.layers) || before != built.before;
                        }

                        setChanged = setChanged || declaredRack != pluginTable->builtRackAll();
                    }

                    /*  WHICH OF THE RACK'S PLUGINS THE GRAPH HOLDS, asked once
                        for the loop below. */
                    std::vector<std::string> builtRackIds;

                    if (pluginTable != nullptr)
                        for (const auto& [channelId, chainIds] : pluginTable->builtRackAll())
                            builtRackIds.insert (builtRackIds.end(), chainIds.begin(), chainIds.end());

                    for (const auto* row : doc::Schema::rowsForOwner ("plugins"))
                    {
                        const auto name = std::string (row->name);
                        /*  `chains` is the one the show stores (namespace draft
                            133, stage 4): whose order its cues' inserts sound
                            in, as written, `set` for a container not there. */
                        const auto text = name == "order"   ? order
                                        : name == "changed" ? std::string (setChanged ? "true" : "false")
                                        : name == "chains"  ? (plugins.isValid() ? plugins.getProperty ("chains", "set").toString().toStdString()
                                                                                 : std::string ("set"))
                                                            : std::string {};

                        nodes.push_back (makeLeaf (std::string (godot) + "/plugin/" + name, *row, text));
                    }

                    /*  THE SET'S ENTRIES, AND THE RACK'S (Phase 9b): a rack
                        channel's plugins are the same element with the same
                        rows, published at /godot/plugin/<id> beside the set's so
                        the window, the editor and the FX page take them as they
                        are - while `order` above stays the set's alone, which is
                        the chain on every voice. */
                    std::vector<juce::ValueTree> entries;

                    for (const auto& entry : plugins)
                        entries.push_back (entry);

                    for (const auto& channel : container.getChildWithName ("Rack"))
                        for (const auto& entry : channel)
                            entries.push_back (entry);

                    {
                        for (const auto& entry : entries)
                        {
                            if (entry.getType().toString() != "Plugin")
                                continue;

                            const auto id = entry[idProperty].toString().toStdString();

                            if (id.empty())
                                continue;

                            const auto base = std::string (godot) + "/plugin/" + id;
                            auto status = pluginTable != nullptr ? pluginTable->statusOf (id)
                                                                 : plugin::PluginTable::Status {};

                            /*  AN ENTRY THE GRAPH WAS BUILT WITHOUT (2026-09-26):
                                added since it was built, it has no slot and no
                                child, and says what brings it in. */
                            if (pluginTable != nullptr && pluginTable->hasGraph() && pluginTable->builtSlotOf (id) < 0
                                  && std::find (builtRackIds.begin(), builtRackIds.end(), id) == builtRackIds.end())
                            {
                                /*  OF THE SET: on its way - the audio side is
                                    told of it within a tick and gives it a
                                    child (§133, stage 4). OF THE RACK: a
                                    channel's chain is still the graph's. */
                                const auto ofTheSet = entry.getParent().hasType ("Plugins");

                                status.state = ofTheSet ? "loading" : "unloaded";
                                status.problem = ofTheSet ? std::string {}
                                                          : std::string ("added since the audio graph was built; Load now rebuilds it");
                            }

                            /*  THE CATALOGUE, by the entry's identifier: what this
                                machine knows of the plugin's parameters without an
                                instance (§17.7). It answers `paramCount` when the
                                child has not, and every `param/<n>` node below. */
                            const auto identifier = entry[juce::Identifier ("identifier")].toString().toStdString();
                            const auto catalogue = catalogues != nullptr ? catalogues->find (identifier)
                                                                         : std::shared_ptr<const plugin::Catalogue> {};
                            const auto knownCount = catalogue != nullptr ? static_cast<int> (catalogue->params.size()) : 0;

                            for (const auto* row : doc::Schema::rowsForOwner ("plugin"))
                            {
                                const doc::Attribute attribute { "Plugin", row };
                                const auto name = std::string (row->name);

                                std::string text;

                                if (name == "state")               text = status.state;
                                else if (name == "problem")        text = status.problem;
                                else if (name == "latencySamples") text = std::to_string (status.latencySamples);
                                else if (name == "stateLoadMs")    text = osc::formatDouble (status.stateLoadMs);
                                else if (name == "stateProblem")   text = status.stateProblem;
                                else if (name == "lateBlocks")     text = std::to_string (status.lateBlocks);
                                else if (name == "late")           text = status.late;
                                else if (name == "inputs")         text = std::to_string (status.inputs);
                                else if (name == "outputs")        text = std::to_string (status.outputs);
                                else if (name == "layout")         text = status.layout;
                                else if (name == "keyInputs")      text = std::to_string (status.keyInputs);
                                else if (name == "paramCount")     text = std::to_string (status.paramCount > 0 ? status.paramCount : knownCount);
                                else                               text = storedText (attribute, entry);

                                nodes.push_back (makeLeaf (base + "/" + name, *row, text));
                            }

                            /*  EIGHT NODES A PARAMETER, hand-built as the command
                                nodes are because no table row can name them - the
                                list's length is the plugin's. Read-only: a value
                                is written on a cue's Fx, never here. */
                            if (catalogue != nullptr)
                            {
                                const auto leaf = [&nodes] (std::string address, const char* tags,
                                                            std::string description, osc::Value value)
                                {
                                    Node node;
                                    node.address = std::move (address);
                                    node.kind = Kind::state;
                                    node.access = Access::read;
                                    node.typeTags = tags;
                                    node.shape = describedAs (std::move (description));
                                    node.values.push_back (std::move (value));
                                    nodes.push_back (std::move (node));
                                };

                                for (std::size_t n = 0; n < catalogue->params.size(); ++n)
                                {
                                    const auto& parameter = catalogue->params[n];
                                    const auto at = base + "/param/" + std::to_string (n) + "/";
                                    const auto about = "Parameter " + std::to_string (n) + " of " + catalogue->name + ": ";

                                    leaf (at + "name", "s", about + "its name, as the plugin gives it", osc::Value::string (parameter.name));
                                    leaf (at + "shortName", "s", about + "its name for a seven-character display", osc::Value::string (parameter.shortName));
                                    leaf (at + "unit", "s", about + "its unit, as the plugin labels it", osc::Value::string (parameter.unit));
                                    leaf (at + "default", "d", about + "where it rests, normalised 0..1", osc::Value::float64 (static_cast<double> (parameter.defaultValue)));
                                    leaf (at + "min", "d", about + "the least a cue may write, normalised", osc::Value::float64 (0.0));
                                    leaf (at + "max", "d", about + "the most a cue may write, normalised", osc::Value::float64 (1.0));
                                    leaf (at + "steps", "i", about + "how many steps it has, nought when it is continuous", osc::Value::int32 (parameter.discrete ? parameter.steps : 0));
                                    leaf (at + "bipolar", "T", about + "whether its middle is the rest and its ends are opposite - a ring fills from the centre", osc::Value::boolean (parameter.bipolar));
                                }
                            }

                            pluginOrder.push_back (id);
                        }
                    }

                }
            }
        }

        //----------------------------------------------------------------------
        /*  AND WHAT THIS MACHINE'S SCAN FOUND, so a client can offer them: not
            the show's, and stored nowhere in it - published whatever the show
            holds (2026-09-26), since a show with no audio section yet is the
            one most in need of a plugin list, and whatever the audio is doing,
            since the list is read from known.xml and not off an engine. */
        if (knownList != nullptr)
        {
            const auto known = knownList->all();

            for (std::size_t n = 0; n < known.size(); ++n)
            {
                const auto at = std::string (godot) + "/plugin/known/" + std::to_string (n) + "/";

                const auto leaf = [&nodes, &at] (const char* name, const std::shared_ptr<const NodeShape>& shape,
                                                 const std::string& value)
                {
                    Node node;
                    node.address = at + name;
                    node.kind = Kind::state;
                    node.access = Access::read;
                    node.typeTags = "s";
                    node.shape = shape;
                    node.values.push_back (osc::Value::string (value));
                    nodes.push_back (std::move (node));
                };

                /*  Five sentences for every plugin this machine has, which is
                    hundreds on a studio's machine: made once, and shared. */
                static const auto nameShape = describedAs ("A plugin this machine has, by the name its file gives");
                static const auto identifierShape = describedAs ("The identifier plugin.create takes for it");
                static const auto formatShape = describedAs ("Its format: VST3, AU or LV2 - plugin.create's third word");
                static const auto manufacturerShape = describedAs ("Who made it, as the file says");
                static const auto pathShape = describedAs ("Where its file is on this machine - plugin.create's fourth word");

                leaf ("name", nameShape, known[n].name);
                leaf ("identifier", identifierShape, known[n].identifier);
                leaf ("format", formatShape, known[n].format);
                leaf ("manufacturer", manufacturerShape, known[n].manufacturer);
                leaf ("path", pathShape, known[n].path);
            }

            /*  THE FILES A SCAN GAVE UP ON, which every scan skips until one
                is tried again - plugin.scanRetry's one word. */
            const auto skipped = knownList->skippedFiles();

            for (std::size_t n = 0; n < skipped.size(); ++n)
            {
                Node node;
                node.address = std::string (godot) + "/plugin/skipped/" + std::to_string (n);
                node.kind = Kind::state;
                node.access = Access::read;
                node.typeTags = "s";

                static const auto skippedShape = describedAs ("A file a scan gave up on - it hung past the deadline"
                                                              " or took the scan down - skipped until"
                                                              " plugin.scanRetry names it");
                node.shape = skippedShape;
                node.values.push_back (osc::Value::string (skipped[n]));
                nodes.push_back (std::move (node));
            }
        }

        //----------------------------------------------------------------------
        /*  `/godot/slot/order`, the container's own node, beside
            `/godot/list/order` and `/godot/run/order` and built on the same
            machinery §12.12 put in for them. */
        {
            std::string joined;

            for (const auto& id : slotOrder)
            {
                if (! joined.empty())
                    joined += ' ';

                joined += id;
            }

            for (const auto* row : doc::Schema::rowsForOwner ("slots"))
                nodes.push_back (makeLeaf (std::string (godot) + "/slot/"
                                             + std::string (row->name),
                                           *row, joined));

            /*  KEPT FOR THE RUNTIME HALF, which has no document to walk. Who
                holds a slot changes several times a second while nothing about
                the show does, so `holder` and `pending` cannot be published
                from this cached half - they would freeze at whatever they were
                when somebody last edited a cue, which for a show that is
                running and not being edited means for ever. Same reason
                `/godot/audio/status` is not published here either. */
            declaredSlots = slotOrder;
            declaredRackChannels = rackOrder;
        }

        declaredCues = std::move (cueOrder);
        declaredMedia = std::move (mediaOrder);
        declaredLists = std::move (listOrder);
        declaredDcas = std::move (dcaOrder);
        declaredCanvases = std::move (canvasOrder);
        declaredVideoOutputs = std::move (videoOutputOrder);
        declaredVideoInputs = std::move (videoInputOrder);
        declaredVideoInserts = std::move (videoInsertOrder);
        declaredSerials = std::move (serialOrder);
        declaredPlugins = std::move (pluginOrder);
        declaredInputs = std::move (inputOrder);
        declaredStrips = std::move (stripOrder);
        declaredSurfaces = std::move (surfaceOrder);
        declaredMounts = std::move (mountOrder);
        declaredLaneKeys = cue::flippedLanes (document);
        declaredAuxLaneKeys = cue::auxLanes (document);

        declaredSoundTriggers.clear();

        //  Held for the loop: a range over a temporary's member outlives the temporary.
        if (const auto triggerIndex = cue::TriggerIndex::build (document))
            for (const auto& trigger : triggerIndex->triggers)
                if (trigger.kind == cue::triggerKind::sound)
                    declaredSoundTriggers.push_back (trigger.id);

        /*  THE INSTALLED DEVICE PRESETS (namespace draft §57, AFN): what the
            Network tab's ADD menu offers, read once from the folder beside
            the binary. IN THIS HALF SINCE DP.11, though runtime rows: the
            table never changes after the start, and two hundred and forty
            leaves copied on every publish cost the Windows Debug tick a
            third of its budget - the first-sound driver's clock said so -
            where a copy on each edit of the show costs nothing anyone sees.
            Never stored: a show keeps the preset a device was made from as
            that device's own namespace file. */
        if (presets != nullptr)
        {
            if (presetLeavesOf != presets || presetLeavesStamp != presets->revision())
            {
                presetLeavesOf = presets;
                presetLeavesStamp = presets->revision();
                presetLeaves.clear();

                for (const auto& preset : presets->all())
                {
                    const auto base = std::string (godot) + "/preset/" + preset.slug + "/";

                    for (const auto* row : doc::Schema::rowsForOwner ("preset"))
                    {
                        const auto name = std::string (row->name);
                        std::string text;

                        if (name == "vendor")          text = preset.vendor;
                        else if (name == "model")      text = preset.model;
                        else if (name == "version")    text = std::to_string (preset.version);
                        else if (name == "transport")  text = preset.transport;
                        else if (name == "wire")       text = preset.wire;
                        else if (name == "framing")    text = preset.framing;
                        else if (name == "port")       text = std::to_string (preset.port);
                        else if (name == "roots")      text = preset.rootRow();
                        else if (name == "nodeCount")  text = std::to_string (preset.nodeCount);
                        else if (name == "problem")    text = preset.problem;
                        else if (name == "origin")     text = preset.origin;
                        else
                            continue;

                        presetLeaves.push_back (makeLeaf (base + name, *row, text));
                    }
                }
            }

            nodes.insert (nodes.end(), presetLeaves.begin(), presetLeaves.end());
        }

        //----------------------------------------------------------------------
        /*  Commands, as write-only method nodes. `node.set` is deliberately
            absent: its signature is whatever the target node declares, so it
            has no fixed one to publish, and its address IS the target's. */
        /*  MADE ONCE PER REGISTRY REVISION (2026-10-11, §31.5), as the preset
            rows are: two hundred and more commands, each a sentence, were made
            again on every applied command - a GO included - while the registry
            had not moved since the engine started. Copied in otherwise, the
            sentences shared. */
        if (! commandLeavesMade || commands.revision() != commandLeavesStamp)
        {
            commandLeaves.clear();

            for (const auto& command : commands.all())
            {
                if (command.name == "node.set")
                    continue;

                auto address = std::string (godot) + "/cmd/" + command.name;
                std::replace (address.begin(), address.end(), '.', '/');

                Node node;
                node.address = std::move (address);
                node.kind = Kind::event;
                node.access = Access::write;
                node.shape = describedAs (command.description);

                for (const auto& param : command.params)
                    node.typeTags += param.typeTag;

                commandLeaves.push_back (std::move (node));
            }

            commandLeavesMade = true;
            commandLeavesStamp = commands.revision();
        }

        nodes.insert (nodes.end(), commandLeaves.begin(), commandLeaves.end());

        /*  EVERY INSERT'S PARAMETER NODES (Phase 9a, PR 9a.8): for each Fx of
            each media cue, `p<n>` - a value a hand writes, one node a
            parameter, through the FX door - and `t<n>`, the plugin's own
            text for it, off the catalogue's table with no round trip. Only
            when the catalogue knows the plugin: with nothing known there is
            nothing to name, and the row `values` still holds what was written.
            A value a cue stores rests at the catalogue's default when the cue
            does not set it. */
        {
            std::function<void (const juce::ValueTree&)> walk = [&] (const juce::ValueTree& element)
            {
                if (element.hasType ("Fx"))
                {
                    const auto fxId = element[idProperty].toString().toStdString();
                    const auto entry = setEntryFor (element.getParent(), element["plugin"].toString().toStdString());

                    if (fxId.empty() || ! entry.element.isValid() || catalogues == nullptr)
                        return;

                    const auto catalogue = catalogues->find (entry.element["identifier"].toString().toStdString());

                    if (catalogue == nullptr)
                        return;

                    auto stored = cue::parseFxValues (element["values"].toString().toStdString());
                    const auto base = std::string (godot) + "/fx/" + fxId + "/";

                    /*  WHAT RIDES LIVE OVER THEM, under the lock (2026-09-26): at
                        the address the saved value is published at, as an EQ
                        row's is. */
                    if (liveEdits != nullptr)
                        if (const auto* riding = liveEdits->fxValuesOf (fxId))
                            for (const auto& [index, value] : *riding)
                                stored[index] = value;

                    for (std::size_t n = 0; n < catalogue->params.size(); ++n)
                    {
                        const auto& parameter = catalogue->params[n];
                        const auto found = stored.find (static_cast<int> (n));
                        const auto value = found != stored.end() ? static_cast<float> (found->second)
                                                                 : parameter.defaultValue;

                        Node p;
                        p.address = base + "p" + std::to_string (n);
                        p.kind = Kind::state;
                        p.access = Access::readWrite;
                        p.typeTags = "d";

                        auto shape = std::make_shared<NodeShape>();
                        shape->description = parameter.name.empty() ? "Parameter " + std::to_string (n) : parameter.name;
                        shape->unit = parameter.unit;
                        shape->hasMinimum = true;
                        shape->minimum = 0.0;
                        shape->hasMaximum = true;
                        shape->maximum = 1.0;

                        if (parameter.discrete)
                            shape->enumValues = parameter.stepText;

                        p.shape = std::move (shape);

                        p.values.push_back (osc::Value::float64 (static_cast<double> (value)));
                        nodes.push_back (std::move (p));

                        Node t;
                        t.address = base + "t" + std::to_string (n);
                        t.kind = Kind::state;
                        t.access = Access::read;
                        t.typeTags = "s";
                        t.shape = describedAs ("What the plugin calls the value of p" + std::to_string (n) + ", in its own words");
                        t.values.push_back (osc::Value::string (parameter.textFor (value)));
                        nodes.push_back (std::move (t));
                    }

                    /*  A stored index past the count is published as it is: a
                        show written against another version of the plugin keeps
                        what it wrote, and says so by having a node the catalogue
                        cannot name. */
                    for (const auto& [index, value] : stored)
                    {
                        if (index < static_cast<int> (catalogue->params.size()))
                            continue;

                        Node p;
                        p.address = base + "p" + std::to_string (index);
                        p.kind = Kind::state;
                        p.access = Access::readWrite;
                        p.typeTags = "d";

                        static const auto beyondShape = []
                        {
                            auto shape = std::make_shared<NodeShape>();
                            shape->description = "A value written against a version of the plugin with more"
                                                 " parameters than this one";
                            shape->hasMinimum = true;
                            shape->hasMaximum = true;
                            shape->maximum = 1.0;
                            return std::shared_ptr<const NodeShape> (std::move (shape));
                        }();

                        p.shape = beyondShape;
                        p.values.push_back (osc::Value::float64 (value));
                        nodes.push_back (std::move (p));
                    }

                    return;
                }

                for (const auto child : element)
                    walk (child);
            };

            walk (showNode.getChildWithName ("Lists"));

            //  AND THE AUXES' (audit 2026-12-26, B116): their inserts sit under the rack.
            walk (showNode.getChildWithName ("Audio").getChildWithName ("Rack"));
        }

        sortWithContainers (nodes, {}, true, &documentSort);

        documentNodesSeen = nodes.size();
        documentPart = std::make_shared<const std::vector<Node>> (std::move (nodes));
        pluginRevision = pluginRevisionSeen;
        catalogueRevision = catalogueRevisionSeen;
        liveRevision = liveRevisionSeen;
        knownRevision = knownRevisionSeen;
        stale = false;
    }

    /*  SOMEBODY ELSE'S NAMESPACE, at its own prefix and on its own clock.

        It used to be part of the document half, on the argument that it changes
        only when a mount is loaded or written to - both of which mark the tree
        stale. True, and beside the point: the document half is ALSO rebuilt by
        everything else, and a mounted WFS-DIY capture is 2487 nodes to a show's
        150.

        M9 measured what that cost. One applied mutation with the capture
        mounted: 3.24 ms in Release, of which 3.13 ms was this - twenty-nine
        times the rest of the tree put together, and 16% of a tick, paid every
        time anybody renamed a cue. In Debug it is 78 ms, which is four ticks.

        So it is its own cache now, rebuilt when the mount table says it has
        moved and not otherwise. */
    void ParameterTree::rebuildMountPart()
    {
        auto nodes = mounts.allNodes();

        /*  THE CONTAINERS ALONG EACH MOUNT'S PREFIX come with it, because they
            describe a path that exists only because the mount does: /wfs and
            /wfs/input are nobody's nodes until somebody mounts a processor
            there. Built here rather than in the document half so that
            unloading a mount takes its path with it. */
        sortWithContainers (nodes, {}, false);

        mountPart = std::make_shared<const std::vector<Node>> (std::move (nodes));
        mountRevision = mounts.revision();
        ++mountRebuildCount;

        /*  BUILT FROM THE VALUES THE NODES HOLD NOW, so nothing written is
            left to lay over it. */
        mountWritten.reset();
        mountValueRevision = mounts.valueRevision();
    }

    void ParameterTree::copyMountWritten()
    {
        /*  ONLY THE NODES A WRITE HAS TOUCHED SINCE THE HALF WAS BUILT (ZC):
            an OSC cue's curve writes a handful of addresses a tick, and copying
            those is what a curve costs the tree - not the 2487 nodes of a
            mounted capture. The table's set is in address order, which is the
            snapshot's. */
        auto copies = std::make_shared<std::vector<Node>>();

        for (const auto& address : mounts.writtenSinceShape())
            if (const auto* node = mounts.nodeAt (address))
                copies->push_back (*node);

        mountWritten = std::move (copies);
        mountValueRevision = mounts.valueRevision();
    }

    void ParameterTree::rebuildWatchPart()
    {
        /*  WHAT EACH RADIO MIC WAS LAST HEARD SAYING (namespace draft §161, BOW):
            per device, the tick it last said anything and its thresholds; per
            channel, each role the receiver has told. A role never heard, or
            heard as unknown, is not published at all - never as nought, which
            a window would read as a flat battery. Never saved (§4.10): what the
            machine is hearing, not what anybody decided. */
        std::vector<Node> nodes;

        const auto leaf = [&nodes] (std::string address, const char* tags,
                                    const std::shared_ptr<const NodeShape>& shape, osc::Values values)
        {
            Node node;
            node.address = std::move (address);
            node.kind = Kind::state;
            node.access = Access::read;
            node.typeTags = tags;
            node.shape = shape;
            node.values = std::move (values);
            nodes.push_back (std::move (node));
        };

        static const auto heardShape = describedAs ("The engine tick this was last heard saying anything on; -1 never. "
                                                    "Fifty ticks a second: a receiver quiet past its silent threshold is "
                                                    "out of reach (namespace draft 161)");
        static const auto batteryThreshold = describedAs ("Battery per cent at or above which a pack is well (161, BOT)");
        static const auto minutesThreshold = describedAs ("Battery minutes left at or above which a pack is well, "
                                                          "whatever its per cent");
        static const auto rfThreshold = describedAs ("RF in dBm at the best antenna at or above which a pack is well");
        static const auto silentThreshold = describedAs ("Seconds a receiver may say nothing before it is out of reach");
        static const auto nameShape = describedAs ("The channel's name, as the receiver says it");
        static const auto packShape = describedAs ("on: a pack is heard; off: the receiver says none is (switched off, "
                                                   "battery dead, out of range); absent while the receiver has not said");
        static const auto percentShape = describedAs ("The pack's battery, per cent");
        static const auto minutesShape = describedAs ("The pack's battery, minutes left");
        static const auto barsShape = describedAs ("The pack's battery in bars, of batteryBarsMax");
        static const auto barsMaxShape = describedAs ("How many bars a full battery shows");
        static const auto lowShape = describedAs ("The receiver or the pack says the battery is low");
        static const auto rfShape = describedAs ("The RF level at each antenna in dBm, one value each in the receiver's "
                                                 "order; nil for an antenna not heard");
        static const auto audioShape = describedAs ("The audio level, dBFS");
        static const auto packMuteShape = describedAs ("The pack muted by its own switch: the performer is not heard");
        static const auto rxMuteShape = describedAs ("The receiver's audio output muted for this channel");
        static const auto rxMuteAddressShape = describedAs ("Where the receiver's output mute is, on the device: the"
                                                            " operator's UNMUTE Rx writes F (a bool) there; an agent may"
                                                            " read it, never write it (namespace draft 161)");
        static const auto interferenceShape = describedAs ("The receiver reports interference");

        const auto real = [] (double v) { return osc::Value::float32 (static_cast<float> (v)); };
        const auto whole = [] (double v) { return osc::Value::int32 (static_cast<std::int32_t> (std::lround (v))); };

        for (const auto& id : mounts.watchingMounts())
        {
            const auto* map = mounts.watchOf (id);
            if (map == nullptr)
                continue;

            const auto device = pathOf ({ godot, "/watch/", id });
            leaf (device + "/heardTick", "h", heardShape, { osc::Value::int64 (mounts.lastHeardTickOf (id)) });
            leaf (device + "/battery", "f", batteryThreshold, { real (map->thresholds.batteryPercent) });
            leaf (device + "/minutes", "f", minutesThreshold, { real (map->thresholds.batteryMinutes) });
            leaf (device + "/rf", "f", rfThreshold, { real (map->thresholds.rfDbm) });
            leaf (device + "/silent", "f", silentThreshold, { real (map->thresholds.silentSeconds) });

            for (const auto& [key, r] : mounts.watchReadings (id))
            {
                const auto base = pathOf ({ device, "/channel/", key, "/" });

                leaf (base + "heardTick", "h", heardShape, { osc::Value::int64 (r.heardTick) });
                if (r.name)
                    leaf (base + "name", "s", nameShape, { osc::Value::string (*r.name) });
                if (r.noPack)
                    leaf (base + "pack", "s", packShape, { osc::Value::string (*r.noPack ? "off" : "on") });
                if (r.batteryPercent)
                    leaf (base + "batteryPercent", "f", percentShape, { real (*r.batteryPercent) });
                if (r.batteryMinutes)
                    leaf (base + "batteryMinutes", "i", minutesShape, { whole (*r.batteryMinutes) });
                if (r.batteryBars)
                {
                    leaf (base + "batteryBars", "i", barsShape, { whole (*r.batteryBars) });
                    leaf (base + "batteryBarsMax", "i", barsMaxShape, { whole (r.batteryBarsMax) });
                }
                if (r.batteryLow)
                    leaf (base + "batteryLow", *r.batteryLow ? "T" : "F", lowShape, { osc::Value::boolean (*r.batteryLow) });
                if (r.audio)
                    leaf (base + "audio", "f", audioShape, { real (*r.audio) });
                if (r.packMute)
                    leaf (base + "packMute", *r.packMute ? "T" : "F", packMuteShape, { osc::Value::boolean (*r.packMute) });
                if (r.rxMute)
                    leaf (base + "rxMute", *r.rxMute ? "T" : "F", rxMuteShape, { osc::Value::boolean (*r.rxMute) });
                if (! r.rxMuteAddress.empty())
                    leaf (base + "rxMuteAddress", "s", rxMuteAddressShape, { osc::Value::string (r.rxMuteAddress) });
                if (r.interference)
                    leaf (base + "interference", *r.interference ? "T" : "F", interferenceShape,
                          { osc::Value::boolean (*r.interference) });

                if (std::any_of (r.rf.begin(), r.rf.end(), [] (const auto& v) { return v.has_value(); }))
                {
                    osc::Values antennas;
                    std::string tags;
                    for (const auto& antenna : r.rf)
                    {
                        antennas.push_back (antenna ? real (*antenna) : osc::Value::nil());
                        tags += antenna ? 'f' : 'N';
                    }
                    Node node;
                    node.address = base + "rf";
                    node.kind = Kind::state;
                    node.access = Access::read;
                    node.typeTags = tags;
                    node.shape = rfShape;
                    node.values = std::move (antennas);
                    nodes.push_back (std::move (node));
                }
            }
        }

        sortWithContainers (nodes, { std::string (godot) }, false);
        watchPart = std::make_shared<const std::vector<Node>> (std::move (nodes));
        watchRevisionSeen = mounts.watchRevision();
    }

    namespace
    {
        /** Identifiers as a container's `order` spells them: space-separated. */
        std::string joinIds (const std::vector<std::string>& ids)
        {
            std::string out;

            for (const auto& id : ids)
            {
                if (! out.empty())
                    out += ' ';

                out += id;
            }

            return out;
        }

        /*  `/godot/run/<id>/timbre`: the frame playing at the run's position,
            as three numbers, or nothing - and nothing is "not analysed yet",
            never a colour (§14.5).

            ROUNDED BEFORE IT IS PRINTED: the hue to a tenth of a degree, the
            saturation and the lightness to a thousandth. A frame is four bytes,
            so that is fine enough that every byte still prints differently from
            its neighbours - a hue step is 1.40625 degrees and a unit step
            1/255 - and coarse enough that 52/255 does not reach a client as
            seventeen digits of a byte's worth of information. Printed by the
            formatter the whole tree uses, so a French locale moves no decimal
            point.

            EMPTY for a run that plays no file, for a tree that was handed no
            MediaInfo - a test's - and for a file whose pyramid
            has not arrived. A silent frame is `0 0 0`, and that is a reading:
            lightness nought is below the ramp's darkest, so no client can take
            it for a low sound. */
        /*  HOW MUCH OF THE WAIT IT IS IN IS LEFT, in seconds, and nought
            when it is not in one. `dueTick` is meaningful only while the state
            is `waiting` or `postWait` - Run.h says so - so the state is asked
            first and the deadline second. */
        double remainingOf (const cue::Run& run, std::int64_t tick)
        {
            if (run.state != cue::runState::waiting && run.state != cue::runState::postWait)
                return 0.0;

            const auto left = run.dueTick - tick;

            return left > 0 ? static_cast<double> (left)
                                / static_cast<double> (TickClock::rateHz)
                            : 0.0;
        }

        std::string timbreText (const cue::Run& run, const audio::MediaRecords* records)
        {
            if (records == nullptr || run.media.empty())
                return {};

            const auto found = records->find (run.media);

            if (found == records->end() || found->second.pyramid == nullptr)
                return {};

            const auto* frame = audio::timbre::frameAt (*found->second.pyramid, run.position);

            if (frame == nullptr)
                return {};

            const auto rounded = [] (double value, double steps)
            {
                return osc::formatDouble (std::round (value * steps) / steps);
            };

            return rounded (audio::timbre::hueOf (*frame), 10.0) + " "
                 + rounded (audio::timbre::saturationOf (*frame), 1000.0) + " "
                 + rounded (audio::timbre::lightnessOf (*frame), 1000.0);
        }

        /*  `/godot/run/<id>/envelope`: the frame's peak at the run's position,
            in decibels below full scale, to a tenth - or empty, for every case
            `timbre` is empty. A silent frame is -120.

            BELOW FULL SCALE, NOT BELOW THE FILE'S OWN LOUDEST MOMENT, since
            the author asked for part of a strip's light to be the music's
            level (2026-09-25: "make part of the LED level match the long term
            level of the music"): a quiet recording glows low. How it MOVES is
            taken from the same numbers by the surface. */
        std::string envelopeText (const cue::Run& run, const audio::MediaRecords* records)
        {
            if (records == nullptr || run.media.empty())
                return {};

            const auto found = records->find (run.media);

            if (found == records->end() || found->second.pyramid == nullptr)
                return {};

            const auto* frame = audio::timbre::frameAt (*found->second.pyramid, run.position);

            if (frame == nullptr)
                return {};

            if (frame->peak == 0)
                return osc::formatDouble (-120.0);

            const auto below = 20.0 * std::log10 (audio::timbre::peakOf (*frame));

            return osc::formatDouble (std::max (-120.0, std::round (below * 10.0) / 10.0));
        }

        /*  WHICH ROW OF A RUN, decided once from the row's name rather than
            asked of it again and again (2026-10-11, §31.5): a chain of forty
            string comparisons a row, for every row of every run on every tick,
            was a measurable part of an idle publish in the Debug build. */
        enum class RunRow
        {
            cue, kind, state, track, position, started, remaining, timbre, envelope, tint,
            meter, level, rate, trim, late, parent, children, phase, claims, pending,
            warning, asserted, seekable, roundFrom, roundLength, strip, held, solo, error,
            processState, processLate, processDropped, said, ports, iteration, iterations,
            round, pruned, seed, range, rangeIteration, timecode, chaseError, chaseState,
            launchSample, joinDb, lineUp, reduction, member,

            /*  A row this publish does not know, which reads its default - a
                row added to the table before anybody wrote its reading. */
            other
        };

        /*  A run's row, what it is, and the tail of its address - `/state` -
            made once so a run's forty-odd addresses are one concatenation
            each. */
        struct RunRowEntry
        {
            const doc::AttributeRow* row = nullptr;
            RunRow which = RunRow::other;
            std::string suffix;
        };

        /*  The `run` owner's rows in table order, each read once - a
            function-local static, so made on first use whichever thread asks
            and never written again. */
        const std::vector<RunRowEntry>& runRows()
        {
            static const auto rows = []
            {
                static constexpr std::pair<std::string_view, RunRow> names[] =
                {
                    { "cue", RunRow::cue }, { "kind", RunRow::kind }, { "state", RunRow::state },
                    { "track", RunRow::track }, { "position", RunRow::position },
                    { "started", RunRow::started }, { "remaining", RunRow::remaining },
                    { "timbre", RunRow::timbre }, { "envelope", RunRow::envelope }, { "tint", RunRow::tint },
                    { "meter", RunRow::meter }, { "level", RunRow::level }, { "rate", RunRow::rate },
                    { "trim", RunRow::trim }, { "late", RunRow::late }, { "parent", RunRow::parent },
                    { "children", RunRow::children }, { "phase", RunRow::phase }, { "claims", RunRow::claims },
                    { "pending", RunRow::pending }, { "warning", RunRow::warning },
                    { "asserted", RunRow::asserted }, { "seekable", RunRow::seekable },
                    { "roundFrom", RunRow::roundFrom }, { "roundLength", RunRow::roundLength },
                    { "strip", RunRow::strip }, { "held", RunRow::held }, { "solo", RunRow::solo },
                    { "error", RunRow::error }, { "processState", RunRow::processState },
                    { "processLate", RunRow::processLate }, { "processDropped", RunRow::processDropped },
                    { "said", RunRow::said }, { "ports", RunRow::ports }, { "iteration", RunRow::iteration },
                    { "iterations", RunRow::iterations }, { "round", RunRow::round },
                    { "pruned", RunRow::pruned }, { "seed", RunRow::seed }, { "range", RunRow::range },
                    { "rangeIteration", RunRow::rangeIteration }, { "timecode", RunRow::timecode },
                    { "chaseError", RunRow::chaseError }, { "chaseState", RunRow::chaseState },
                    { "launchSample", RunRow::launchSample }, { "joinDb", RunRow::joinDb },
                    { "lineUp", RunRow::lineUp }, { "reduction", RunRow::reduction },
                    { "member", RunRow::member }
                };

                std::vector<RunRowEntry> entries;

                for (const auto* row : doc::Schema::rowsForOwner ("run"))
                {
                    RunRowEntry entry;
                    entry.row = row;
                    entry.suffix = "/" + std::string (row->name);

                    for (const auto& [name, which] : names)
                        if (row->name == name)
                            entry.which = which;

                    entries.push_back (std::move (entry));
                }

                return entries;
            }();

            return rows;
        }
    }

    //==============================================================================
    std::shared_ptr<const TreeSnapshot> ParameterTree::publish (std::int64_t tick,
                                                                const EngineState& state)
    {
        /*  ASKED, AND ASKED FIRST. Both halves below read it - the document
            half for a slot's `usage` and `overlaps`, the runtime half for
            `/godot/document/warnings` - and it answers out of a cache keyed on
            the document's own revision, so a tick that changed nothing costs a
            comparison of two integers. M18 counts the rebuilds. */
        /*  THE LENGTHS FOR THIS PASS, taken before anything reads them and
            held until the next. One is LEARNED when the analyser reads a file
            imported since the show opened, and learning swaps the map - so the
            address moves, the slot analysis below sees a new one and rebuilds
            exactly once, and a cue whose file arrived this session stops
            reading a length of nought. */
        if (fixedDurations != nullptr)
        {
            durations = fixedDurations;
        }
        else if (mediaInfo != nullptr)
        {
            durationsHeld = mediaInfo->durations();
            durations = durationsHeld.get();
        }

        analysis.ensureBuilt (document, durations);
        samplerLayout.ensureBuilt (document);

        /*  THE MESSAGES FIRST (namespace draft §88, AUV): made again only where an
            edit touched them, and before the show's half is walked, which reads a
            cue's `messages` and `curves` rows from them. When they moved, so has
            the shape of a cue around them. */
        if (messageRows.refresh())
            stale = true;

        messagePart = messageRows.half();

        /*  AND THE PLUGIN TABLE ASKED THE SAME WAY (Phase 9a): the sandbox
            writes it from the message thread, and its `state` rows are on
            this cached half. */
        if (stale || documentPart == nullptr
             || (pluginTable != nullptr && pluginTable->revision() != pluginRevision)
             || (catalogues != nullptr && catalogues->revision() != catalogueRevision)
             || (liveEdits != nullptr && liveEdits->revision() != liveRevision)
             || (knownList != nullptr && knownList->revision() != knownRevision))
            rebuildDocumentPart();

        /*  ASKED RATHER THAN TOLD. The mount table bumps its own revision on
            every load, unload, write and read-back, so this cannot be left
            behind by a mount path somebody adds later - which a second
            `markStale` would have been the first time one was. */
        if (mountPart == nullptr || mounts.revision() != mountRevision)
            rebuildMountPart();
        else if (mounts.valueRevision() != mountValueRevision)
            copyMountWritten();

        //  The radio mics as last heard (§161, BOW): asked, as the mounted half is.
        if (watchPart == nullptr || mounts.watchRevision() != watchRevisionSeen)
            rebuildWatchPart();

        /*  As many as the last publish made, so the half is not moved again
            and again as it grows: a run's rows and a cue's are the same tick
            after tick. */
        std::vector<Node> runtime;
        runtime.reserve (runtimeNodesSeen);

        /*  WHERE THE APP'S PLUGIN SCAN IS (2026-09-26): on this half, because
            it moves file by file while nothing in the show changes. Hand-built,
            as the known list is: machine state about plugins, never stored. */
        if (scans != nullptr)
        {
            const auto scan = scans->reading();

            const auto scanLeaf = [&runtime] (const char* name, const char* tags,
                                              const std::shared_ptr<const NodeShape>& shape, osc::Value value)
            {
                Node node;
                node.address = std::string (godot) + "/plugin/scan/" + name;
                node.kind = Kind::state;
                node.access = Access::read;
                node.typeTags = tags;
                node.shape = shape;
                node.values.push_back (std::move (value));
                runtime.push_back (std::move (node));
            };

            //  Eight sentences on every tick: made once, and shared (§31.5).
            static const auto stateShape = describedAs ("The app's plugin scan: idle, scanning, finished or failed");
            static const auto formatShape = describedAs ("The format asked for - vst3, au, lv2 - or empty for every format");
            static const auto fileShape = describedAs ("The file under scan, empty between scans");
            static const auto doneShape = describedAs ("Files looked at so far, of total");
            static const auto totalShape = describedAs ("Files this scan will look at");
            static const auto foundShape = describedAs ("Plugins this machine knows, so far or once the scan is over");
            static const auto skippedShape = describedAs ("Files this scan gave up on");
            static const auto problemShape = describedAs ("Why the scan failed, in one sentence; empty when it did not");

            scanLeaf ("state", "s", stateShape, osc::Value::string (scan.state));
            scanLeaf ("format", "s", formatShape, osc::Value::string (scan.format));
            scanLeaf ("file", "s", fileShape, osc::Value::string (scan.file));
            scanLeaf ("done", "i", doneShape, osc::Value::int32 (scan.done));
            scanLeaf ("total", "i", totalShape, osc::Value::int32 (scan.total));
            scanLeaf ("found", "i", foundShape, osc::Value::int32 (scan.found));
            scanLeaf ("skipped", "i", skippedShape, osc::Value::int32 (scan.skipped));
            scanLeaf ("problem", "s", problemShape, osc::Value::string (scan.problem));
        }

        /*  The engine's own numbers, and the three that say which bundle is
            open. Both are runtime: PRD §4.10 keeps "what the machine happened
            to be doing" out of the document, and the tree is where it surfaces
            instead. */
        const auto engineValue = [&runtime] (const doc::AttributeRow& row,
                                             std::string_view owner,
                                             const std::string& text)
        {
            runtime.push_back (makeLeaf (pathOf ({ godot, "/", owner, "/", row.name }), row, text));
        };

        for (const auto* row : doc::Schema::rowsForOwner ("engine"))
        {
            const auto name = std::string (row->name);
            std::string text;

            if (name == "product")             text = state.product;
            else if (name == "version")        text = state.version;
            else if (name == "tick")           text = std::to_string (state.tick);
            else if (name == "sampleRate")     text = std::to_string (state.sampleRate);
            else if (name == "blockSize")      text = std::to_string (state.blockSize);
            else if (name == "samplesPerTick") text = std::to_string (state.samplesPerTick);
            else if (name == "lateness")       text = std::to_string (state.lateness);
            else if (name == "latenessMax")    text = std::to_string (state.latenessMax);
            else if (name == "clock")          text = state.clock;
            else if (name == "bindingLearn")   text = state.bindingLearn;
            else if (name == "errorCount")     text = std::to_string (state.errorCount);
            else if (name == "launchLatencyTicks")
                                               text = std::to_string (state.launchLatencyTicks);
            /*  TWO TICKS PLUS THE LAUNCH LATENCY, and the two are the price of
                the scheduler deciding by SUBMITTING rather than by acting: a
                member's `run.ended` is applied during one tick, the scheduler
                sees it on the next and asks for the next member, and the launch
                goes in on the one after. That is what lets a whole show replay,
                and it is published rather than left for somebody to find with a
                stopwatch. Zero when there is no audio side, because there is
                then no launch to be late for. */
            else if (name == "sequenceGapTicks")
                                               text = std::to_string (state.launchLatencyTicks > 0
                                                                        ? state.launchLatencyTicks + 2
                                                                        : 0);
            else if (name == "rtViolations")   text = std::to_string (state.rtViolations);
            else if (name == "rtForeignAllocations")
                                               text = std::to_string (state.rtForeignAllocations);
            else if (name == "lastError")      text = state.lastError;
            /*  THE SHOW HELD (PRD §3.34): the runner's, not serve's - a
                replay or a rig with a runner publishes it too. */
            else if (name == "paused")         text = lists != nullptr && lists->paused() ? "true" : "false";
            //  THE BEAT GRID'S TEMPO (namespace draft §122), the runner's too.
            else if (name == "tempo")          text = osc::formatDouble (lists != nullptr ? lists->tempo() : 120.0);
            else if (name == "gridLive")       text = lists != nullptr && lists->gridLive() ? "true" : "false";
            else if (name == "analysisRebuilds")
                                               text = std::to_string (analysis.rebuilds());
            else if (name == "tickRealtime")   text = state.tickRealtime ? "true" : "false";
            else if (name == "realtimeBy")     text = state.realtimeBy;
            else if (name == "lowPower")       text = state.lowPowerMode ? "true" : "false";
            else if (name == "lowPowerBy")     text = state.lowPowerBy;
            else if (name == "onBattery")      text = state.onBattery ? "true" : "false";
            else if (name == "thermal")        text = state.thermal;
            else if (name == "audioGaps")      text = std::to_string (state.audioGaps);
            else if (name == "audioGapMax")    text = std::to_string (state.audioGapMax);
            else if (name == "audioCallbackMax")
                                               text = std::to_string (state.audioCallbackMax);
            else if (name == "logPending")     text = std::to_string (state.logPending);
            else if (name == "spaceMouse")     text = state.spaceMouse;
            else if (name == "spaceMouseName") text = state.spaceMouseName;
            else if (name == "streamDecks")    text = state.streamDecks;
            else if (name == "streamDeckApp")  text = state.streamDeckApp ? "true" : "false";
            else if (name == "patchEditor")    text = state.patchEditor;
            else if (name == "patchEditorInstall") text = state.patchEditorInstall;
            else if (name == "agent")          text = state.agent;
            else if (name == "agentRun")       text = state.agentRun ? "true" : "false";
            else if (name == "serialPorts")    text = state.serialPorts;
            else if (name == "serialScans")    text = std::to_string (state.serialScans);
            else if (name == "mediaCacheSweep") text = state.mediaCacheSweep;
            else if (name == "fonts")           text = state.fonts;
            else if (name == "fontsJob")        text = state.fontsJob;
            else if (name == "editRender")      text = state.editRender;
            else if (name == "sampleZeroAt")    text = std::to_string (state.sampleZeroAt);
            else                               text = std::string (row->defaultText);

            engineValue (*row, "engine", text);
        }

        /*  REDUNDANCY (namespace draft §58.3): the machine's, published as the
            engine's numbers are and stored in no show (AGC). Whether this
            machine sends to devices, false while it holds (RD.1); its pairing
            as it is in force (RD.4) - the timeout written by the log's own
            formatter, so a French machine publishes 1.5 and not 1,5; what
            the link says about itself (RD.5), the round trip the same way; and
            what following says (RD.6) - and, on the machine followed, what its
            follower said of itself (RD.12). */
        for (const auto* row : doc::Schema::rowsForOwner ("pair"))
        {
            const auto name = std::string (row->name);
            std::string text;

            if (name == "sending")        text = state.pairSending ? "true" : "false";
            else if (name == "role")      text = state.pairSettings.role;
            else if (name == "peers")     text = pair::peersText (state.pairSettings.peers);
            else if (name == "timeout")   text = osc::formatDouble (state.pairSettings.timeout);
            else if (name == "linked")    text = state.pairLink.linked ? "true" : "false";
            else if (name == "peer")      text = state.pairLink.peer;
            else if (name == "roundTrip") text = osc::formatDouble (state.pairLink.roundTrip);
            else if (name == "received")  text = std::to_string (state.pairLink.received);
            else if (name == "gaps")      text = std::to_string (state.pairLink.gaps);
            else if (name == "state")     text = state.pairFollow.state;
            else if (name == "delay")     text = std::to_string (state.pairFollow.delay);
            else if (name == "late")      text = std::to_string (state.pairFollow.late);
            else if (name == "differs")   text = state.pairFollow.differs;
            else if (name == "inStep")    text = state.pairFollow.inStep ? "true" : "false";
            else if (name == "relayed")   text = std::to_string (state.pairFollow.relayed);
            else if (name == "dropped")   text = std::to_string (state.pairFollow.dropped);
            else if (name == "alarm")     text = state.pairFollow.alarm;
            else if (name == "unconfirmed") text = std::to_string (state.pairFollow.unconfirmed);
            else if (name == "showMatch") text = state.pairFollow.showMatch ? "true" : "false";
            else if (name == "showDiffers") text = state.pairFollow.showDiffers;
            else if (name == "mapped")    text = state.pairFollow.mapped ? "true" : "false";
            else if (name == "drift")     text = osc::formatDouble (state.pairFollow.drift);
            else if (name == "clockResidual") text = osc::formatDouble (state.pairFollow.clockResidual);
            else if (name == "outputLatency") text = osc::formatDouble (state.pairFollow.outputLatency);
            else if (name == "peerOutputLatency") text = osc::formatDouble (state.pairFollow.peerOutputLatency);
            else if (name == "peerInStep")      text = state.pairFollow.peerInStep;
            else if (name == "peerDiffers")     text = state.pairFollow.peerDiffers;
            else if (name == "peerShowMatch")   text = state.pairFollow.peerShowMatch;
            else if (name == "peerShowDiffers") text = state.pairFollow.peerShowDiffers;
            else                          text = std::string (row->defaultText);

            engineValue (*row, "pair", text);
        }

        for (const auto* row : doc::Schema::rowsForOwner ("document"))
        {
            if (row->persist != doc::Persist::none)
                continue;

            const auto name = std::string (row->name);
            std::string text;

            if (name == "path")       text = state.documentPath;
            else if (name == "name")  text = state.documentName;
            else if (name == "dirty") text = state.documentDirty ? "true" : "false";

            /*  The show half's change count, as a number a client keys a
                cached picture on - EngineState says what moves it and, more
                to the point, what does not. */
            else if (name == "revision") text = std::to_string (state.documentRevision);

            /*  The undo history, as four readings and not one: what a client
                needs to draw a menu is whether each half is available and what
                each would be called, and a single string carrying all of it
                would be a format somebody has to parse. */
            else if (name == "canUndo")  text = state.documentCanUndo ? "true" : "false";
            else if (name == "canRedo")  text = state.documentCanRedo ? "true" : "false";
            else if (name == "undoName") text = state.documentUndoName;
            else if (name == "redoName") text = state.documentRedoName;
            else if (name == "undoHistory") text = state.documentUndoHistory;
            else if (name == "redoHistory") text = state.documentRedoHistory;
            else if (name == "agentSteps") text = state.documentAgentSteps;

            //  What was last copied, for a client to carry to its clipboard or paste back.
            else if (name == "clipboard") text = state.documentClipboard;
            else if (name == "partClipboard") text = state.documentPartClipboard;

            /*  Whether a previous session left work in `recovery/`. It changes
                at most twice in a session - once when the bundle opens and once
                when the operator answers it - which is why the table caps it at
                1 rather than at the 5 its livelier neighbours carry. */
            else if (name == "recovery") text = state.documentRecovery ? "true" : "false";
            else if (name == "recording") text = lists != nullptr && lists->isRecording() ? "true" : "false";

            /*  HOW MANY CHANGES A LOCKED SHOW IS RIDING LIVE (2026-09-25): what
                the window's Keep / Discard bar counts, and shows while it is
                more than nought and the show is unlocked. */
            else if (name == "live") text = std::to_string (liveEdits != nullptr ? liveEdits->size() : 0);

            /*  And why the last write handed to the writer thread did not land,
                beside it: a sentence, because it is the writer's own - which
                file, and what became of it - and empty when nothing is
                outstanding, so a client shows it by showing it when it is not
                empty. */
            else if (name == "writeError") text = state.documentWriteError;

            /*  FROM THE RUNTIME HALF although it is a reading of the document,
                because it must never be stale: a client asking what is wrong
                with the show is asking about the show as it is now, and the
                cached half rebuilds only when somebody remembered to say so.
                The answer itself costs nothing here - the walk behind it is the
                analysis cache, which the top of `publish` already asked. */
            else if (name == "warnings")
            {
                text = analysis.warningText();

                /*  AND A DEVICE'S FILE, where it is wrong but the device loaded
                    all the same (2026-10-02, K1: a GODOT.PANIC its node could
                    never hold). It is the show's, and it did not stop it
                    opening, which is this node's whole definition; the mount's
                    `problem` row is for a device that cannot be used. */
                for (const auto& warning : mounts.warnings())
                {
                    if (! text.empty())
                        text += '\n';

                    text += warning;
                }
            }
            else                      text = std::string (row->defaultText);

            engineValue (*row, "document", text);
        }

        /*  What the audio actually is. Absent a driver these are the table's
            own defaults - no device, no outputs, stopped - and that is the
            truthful reading of a process that has not opened one, not a
            placeholder standing in for a number nobody took. */
        for (const auto* row : doc::Schema::rowsForOwner ("audio"))
        {
            if (row->persist != doc::Persist::none)
                continue;

            const auto name = std::string (row->name);

            //  The show's own, and so the document half's (2026-09-25).
            if (name == "mixes")
                continue;

            std::string text;

            if (name == "device")        text = state.audioDevice;
            else if (name == "outputs")  text = std::to_string (state.audioOutputs);
            else if (name == "slots")    text = std::to_string (state.audioSlots);
            else if (name == "voiceChannels") text = std::to_string (state.audioVoiceChannels);
            else if (name == "status")   text = state.audioStatus;
            else if (name == "settingsStatus") text = state.audioSettingsStatus;
            else if (name == "settingsRevision") text = std::to_string (state.audioSettingsRevision);
            else if (name == "settingsError") text = state.audioSettingsError;
            else if (name == "actualSampleRate") text = std::to_string (state.audioSampleRate);
            else if (name == "actualBufferSize") text = std::to_string (state.audioBufferSize);
            else if (name == "availableBufferSizes") text = state.audioAvailableBufferSizes;
            else if (name == "testType") text = std::to_string (state.audioTest.type);
            else if (name == "testChannel") text = std::to_string (state.audioTest.channel);
            else if (name == "testFrequency") text = std::to_string (state.audioTest.frequency);
            else if (name == "testLevel") text = juce::String (state.audioTest.level, 1).toStdString();
            else if (name == "testHold") text = state.audioTest.hold ? "true" : "false";
            else if (name == "hardwareInputs") text = std::to_string (state.hardwareInputs);
            else if (name == "hardwareOutputs") text = std::to_string (state.hardwareOutputs);
            else if (name == "inputLatency") text = std::to_string (state.inputLatency);
            else if (name == "outputLatency") text = std::to_string (state.outputLatency);
            else if (name == "rateMoved") text = state.audioRateMoved;
            else if (name == "rateMovedTick") text = std::to_string (state.audioRateMovedTick);
            else                         text = std::string (row->defaultText);

            engineValue (*row, "audio", text);
        }

        /*  EACH NAMED INPUT'S METER AND PROBLEM (Phase 9b): the loudest of its
            channels over the last tick, whether or not anything listens - the
            soundcheck's question - and why it is not arriving, in words. Here
            and not in the cached half, because a meter moves every tick. */
        for (const auto& input : declaredInputs)
        {
            const auto base = std::string (godot) + "/input/" + input.id;

            auto loudest = -120.0;

            for (int channel = input.firstChannel; channel < input.firstChannel + input.width; ++channel)
                if (channel >= 0 && channel < static_cast<int> (state.inputMetersDb.size()))
                    loudest = std::max (loudest, state.inputMetersDb[static_cast<std::size_t> (channel)]);

            std::string problem;

            if (state.logicalInputs <= 0)
                problem = "no input interface is open";
            else if (input.firstChannel + input.width > state.logicalInputs)
                problem = "input " + std::to_string (input.firstChannel + input.width)
                        + " is past the last of the " + std::to_string (state.logicalInputs)
                        + " the interface gives";

            for (const auto* row : doc::Schema::rowsForOwner ("input"))
            {
                if (row->persist != doc::Persist::none)
                    continue;

                const auto name = std::string (row->name);
                const auto text = name == "meter"   ? osc::formatDouble (loudest)
                                : name == "problem" ? problem
                                                    : std::string (row->defaultText);

                runtime.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        /*  EACH SOUND TRIGGER'S METER (namespace draft §168, BRJ): its
            detector's loudest over the last tick, whether or not its bank is
            armed - what somebody setting the two levels watches. -120 for one
            that holds no detector: switched off, past the thirty-second, or no
            audio side. Here and not in the cached half, as an input's is. */
        if (! declaredSoundTriggers.empty())
            if (const auto* meterRow = rowNamed ("trigger", "meter"))
                for (const auto& id : declaredSoundTriggers)
                {
                    auto level = -120.0;

                    for (const auto& [trigger, db] : state.soundMetersDb)
                        if (trigger == id)
                            level = db;

                    runtime.push_back (makeLeaf (std::string (godot) + "/trigger/" + id + "/meter", *meterRow,
                                                 osc::formatDouble (level)));
                }

        /*  WHAT THIS MACHINE HAS TO PLUG A PORT INTO.

            Here rather than in the cached half because it changes when the
            document does not: somebody plugs an interface in during a tech
            rehearsal and asks for a rescan, and the menus have to grow the new
            name without the show being edited. */
        for (const auto* row : doc::Schema::rowsForOwner ("ports"))
        {
            if (row->persist != doc::Persist::none)
                continue;

            const auto name = std::string (row->name);
            std::string text;

            //  The document's half, with the ports themselves (above).
            if (name == "order" || name == "stuck")
                continue;

            if (name == "inputs" && ports != nullptr)
                text = midi::PortTable::namesOf (ports->inputs());
            else if (name == "outputs" && ports != nullptr)
                text = midi::PortTable::namesOf (ports->outputs());
            else if (name == "scans" && ports != nullptr)
                text = std::to_string (ports->scans());
            else if (name == "plugged" && ports != nullptr)
            {
                for (const auto& device : ports->plugged())
                    text += (text.empty() ? "" : "\n") + device;
            }
            else if (name == "restart" && ports != nullptr)
                text = ports->restart();
            else
                text = std::string (row->defaultText);

            engineValue (*row, "port", text);
        }

        /*  AND WHAT THE NETWORK SIDE HAS BEEN DOING. One number today: how
            many datagrams the sender gate has dropped since the show opened.

            Here rather than in the cached half because it climbs while the
            document sits still - which is the whole use of it. Somebody whose
            surface has gone quiet presses a button and watches: a number that
            moves says the message is arriving and being refused, which is a
            different evening from one that never arrives at all. */
        for (const auto* row : doc::Schema::rowsForOwner ("network"))
        {
            if (row->persist != doc::Persist::none)
                continue;

            const auto name = std::string (row->name);
            std::string text;

            if (name == "refused")            text = std::to_string (state.refusedDatagrams);
            else if (name == "brokerState")   text = state.brokerState;
            else if (name == "brokerProblem") text = state.brokerProblem;
            else if (name == "brokerClients") text = std::to_string (state.brokerClients);
            else if (name == "remotes")       text = state.remotes;
            else if (name == "presetsFolder") text = state.presetsFolder;
            else if (name == "presetsProblem") text = state.presetsProblem;
            else if (name == "presetsSaved")  text = state.presetsSaved;
            else if (name == "found")         text = state.found;
            else if (name == "discovery")     text = state.discovery;
            else if (name == "discoveryProblem") text = state.discoveryProblem;
            else                              text = std::string (row->defaultText);

            engineValue (*row, "network", text);
        }

        /*  AND HOW LATE THE SHOW'S TIMECODE HAS BEEN (namespace draft §59):
            MTC's messages and LTC's starts, stops and jumps, counted where they
            leave - the MIDI sender's lane and the audio side's generator - and
            copied into the state each tick (TC.6). Nought wherever nothing has
            sent a code, which is the true answer then. The worst to a
            hundredth of a millisecond: finer is the clock's noise.

            AND WHAT THE CODES COMING IN ARE DOING (namespace draft §60, TG.5),
            from the Runner's maps as serve copied them: `none` and nothing
            else where the show names no source, which is the state's own
            default. */
        for (const auto* row : doc::Schema::rowsForOwner ("sync"))
        {
            if (row->persist != doc::Persist::none)
                continue;

            const auto name = std::string (row->name);
            std::string text;

            const auto incoming = [&name, &text] (const char* prefix, const timecode::CodeReadout& readout)
            {
                const auto size = std::char_traits<char>::length (prefix);

                if (name.compare (0, size, prefix) != 0)
                    return false;

                const auto field = std::string_view (name).substr (size);

                if (field == "State")       text = readout.state;
                else if (field == "Code")   text = readout.code;
                else if (field == "Rate")   text = readout.rate;
                else if (field == "Speed")  text = osc::formatDouble (readout.speed);
                else                        return false;

                return true;
            };

            if (name == "mtcLate")       text = std::to_string (state.mtcLate);
            else if (name == "mtcWorst") text = osc::formatDouble (std::round (state.mtcWorstMs * 100.0) / 100.0);
            else if (name == "ltcLate")  text = std::to_string (state.ltcLate);
            else if (incoming ("ltcIn", state.ltcIn) || incoming ("mtcIn", state.mtcIn)) {}
            else                         text = std::string (row->defaultText);

            engineValue (*row, "sync", text);
        }

        /*  EVERY RUN, EVERY TICK. A run changes several times a second while
            nothing about the show does, which is exactly why it is here and not
            in the cached half: published from there it would have been frozen
            at whatever it read the last time somebody edited a cue.

            A finished run keeps its address for `cue::retentionTicks` and is
            then dropped - five seconds, which is long enough for a client
            polling at the tick rate to see the `done` it was waiting for and
            for a person to read it. Gogo is the pure present tense (§7), and a
            four-hour show would otherwise publish four hours of finished runs
            on every one of its 720 000 ticks.

            IT RETIRES FROM THE TREE AND NOT FROM THE TABLE, and the difference
            is the whole design of it. Erasing the run would make the MODEL
            depend on something only a live session does: hooks do not run
            during a replay, so a `run.kill` arriving six seconds after its run
            ended would be rejected live (the run is gone) and applied on replay
            (it is not), and the session would fail to reproduce itself.
            Nothing else can tell the difference - `liveRunOf` and
            `lowestFreeTrack` both skip finished runs already - so what is left
            is a tree that stops growing, which was the only real problem.

            The clock it reads is the run's OWN ending tick, written by the
            handler that finished it, so what is published at tick N is the same
            set live and replayed. */
        /*  THE ROSTER, so a client can ask what is running without walking the
            tree and guessing which addresses appeared since last time. It lists
            exactly what is published below, retention included - a run that has
            stopped being published has stopped being in the order. */
        std::string runOrder;

        /*  `current`, NOT `all` (2026-10-13, M68): a run that has settled is
            past its retention, which this filter drops anyway, and walking an
            evening's thousands of them every tick was the tick's to pay. */
        for (const auto& run : runs.current())
        {
            if (run.id.empty())
                continue;

            if (run.endedAtTick >= 0 && tick - run.endedAtTick > cue::retentionTicks)
                continue;

            if (! runOrder.empty())
                runOrder += ' ';

            runOrder += run.id;
        }

        /*  WHERE EACH LIST IS POINTED, AND WHAT THE SHOW WOULD BE THERE.

            All three out of the runtime half, because none of them is about the
            show: an aim is where somebody's finger is, a solve is an answer to
            that question, and a state position is where a jump landed. §4.10
            keeps every one of them out of the document, and the cached half
            would freeze all three at whatever they were when a cue was last
            edited.

            THE SOLVE IS COMPUTED WHEN THE QUESTION CHANGES, not on every
            publish: it is a walk of a list, its rate cap is five hertz, and the
            question is the aim plus the document's revision - the same aim over
            an edited show being a different answer. */
        for (const auto& listId : declaredLists)
        {
            const auto base = std::string (godot) + "/list/" + listId;
            const auto aim = lists != nullptr ? lists->aimOf (listId) : cue::ListAim {};

            if (const auto* row = rowNamed ("list", "aim"))
                runtime.push_back (makeLeaf (base + "/aim", *row, cue::spellAim (aim)));

            if (const auto* row = rowNamed ("list", "statePosition"))
                runtime.push_back (makeLeaf (base + "/statePosition", *row,
                                             cue::spellAim (lists != nullptr
                                                              ? lists->positionOf (listId)
                                                              : cue::ListAim {})));

            /*  WHAT A LOAD TO TIME HOLDS (namespace draft §117): the standby
                cue and the second it is made ready at, or nothing. */
            if (const auto* row = rowNamed ("list", "loaded"))
                runtime.push_back (makeLeaf (base + "/loaded", *row,
                                             cue::spellAim (lists != nullptr
                                                              ? lists->loadedOf (listId)
                                                              : cue::ListAim {})));

            /*  THE STEPS, NEWEST FIRST, because the use is going back a little
                and the first thing an operator reads should be the last thing
                that happened. Kept newest-last in the state, where appending is
                cheap, and turned round here, where it is read. */
            if (const auto* row = rowNamed ("list", "history"))
            {
                std::string text;

                if (lists != nullptr)
                {
                    const auto& steps = lists->historyOf (listId);

                    for (auto step = steps.rbegin(); step != steps.rend(); ++step)
                    {
                        if (! text.empty())
                            text += ' ';

                        text += cue::spellStep (*step);
                    }
                }

                runtime.push_back (makeLeaf (base + "/history", *row, text));
            }

            /*  WHAT THE NEXT GO CARRIES ON (2026-10-02, Doh! D2): the cue a Doh
                paused and the second it carries on from, or nothing. */
            if (const auto* row = rowNamed ("list", "resume"))
                runtime.push_back (makeLeaf (base + "/resume", *row,
                                             lists != nullptr ? lists->resumeOf (listId) : std::string {}));

            if (const auto* row = rowNamed ("list", "solve"))
            {
                /*  THE HISTORY IS PART OF THE QUESTION (2026-09-19): the
                    answer is read from the steps when the aimed cue has one,
                    so a GO, or a jump moving the steps, is a new question. */
                std::string history;

                if (lists != nullptr)
                    for (const auto& step : lists->historyOf (listId))
                        history += cue::spellStep (step) + " ";

                const auto question = std::to_string (document.revision()) + " "
                                        + cue::spellAim (aim) + " " + history;

                if (solvedFor[listId] != question)
                {
                    solvedFor[listId] = question;

                    solves[listId] = aim.isSet()
                                       ? cue::solveAim (document, durations, &mounts,
                                                        { listId, aim.cue, aim.offset },
                                                        lists != nullptr ? &lists->historyOf (listId)
                                                                         : nullptr).toJson()
                                       : std::string {};
                }

                runtime.push_back (makeLeaf (base + "/solve", *row, solves[listId]));
            }
        }

        /*  WHAT DOH! WOULD TAKE BACK (PRD §3.32, 2026-10-01): the list the
            last GO moved, the cue it fired and its tick, or nothing - one node
            for the engine, beside `/godot/list/focus`, because the Doh acts on
            the list of the last GO whichever list has the focus. */
        if (const auto* row = rowNamed ("lists", "doh"))
            runtime.push_back (makeLeaf (std::string (godot) + "/list/doh", *row,
                                         lists != nullptr ? cue::spellDohOffer (lists->dohOffer())
                                                          : std::string {}));

        /*  AND WHAT A PRESS WOULD FORGET INSTEAD (2026-10-03, D2's review, MY):
            the list and the cue of the resume the last Doh left, when no GO a
            press could take back stands before it. */
        if (const auto* row = rowNamed ("lists", "dohForget"))
            runtime.push_back (makeLeaf (std::string (godot) + "/list/dohForget", *row,
                                         lists != nullptr && ! lists->dohForget().list.empty()
                                           ? lists->dohForget().list + " " + lists->dohForget().cue
                                           : std::string {}));

        /*  AND WHAT THE LAST DOH! PUT BACK, AND LEFT (2026-10-03, D3): the list,
            the tick of the report and its sentence, whichever list has the
            focus - the Doh acts on the list of the last GO. */
        if (const auto* row = rowNamed ("lists", "dohReport"))
            runtime.push_back (makeLeaf (std::string (godot) + "/list/dohReport", *row,
                                         lists != nullptr && ! lists->dohReport().list.empty()
                                           ? lists->dohReport().list + " " + std::to_string (lists->dohReport().tick)
                                               + " " + lists->dohReport().text
                                           : std::string {}));

        /*  HOW FAR AHEAD EACH CUE HAS BEEN GOT READY.

            One node per cue, every tick, out of the half that is never stale.
            Built from a map rather than by asking the run table per cue,
            because that would be a scan of every run for every row in the show:
            what carries the answer is `Run::prepare`, and only a run that is
            preparing something has one.

            §13.6's `idle` is the empty string here and is the resting state
            rather than a failure - a MIDI cue can never be prepared and reads
            it for ever.

            THE WORDS ARE `cue::Preparedness`'s (namespace draft §48, AAR): a
            sound's from its run, armed only once the audio side said so; a
            picture's or a movie's, which has no run (AAN), from what is read
            ahead and what the renderer holds of it. A FINISHED RUN NO LONGER
            SPEAKS FOR ITS CUE - its word stayed, so a sound whose arm had
            failed read `armed` until another run of it came - except a failed
            arm of a cue still ahead, the newest run of its cue: `partial`, and
            why, beside it as `prepareError`. */
        {
            std::map<std::string, cue::PrepareWord> preparedness;

            std::set<std::string> ahead;
            bool picturesAhead = false;

            if (lists != nullptr)
                for (const auto& entry : lists->ahead())
                {
                    ahead.insert (entry.cue);
                    picturesAhead = picturesAhead || entry.kind != "sound";
                }

            /*  A FAILED ARM THAT STILL SPEAKS: the newest run of a cue ahead,
                failed with a preparation on it. The table keeps the newest of
                each cue (2026-10-13, M68) where this made a map of every run
                of the session every tick. */
            const auto stillSpeaks = [this, &ahead] (const cue::Run& run)
            {
                return ! run.prepare.empty() && run.state == cue::runState::failed && ahead.count (run.cue) > 0
                         && runs.newestOf (run.cue) == &run;
            };

            for (const auto& run : runs.current())
            {
                if (run.prepare.empty())
                    continue;

                if (run.isFinished() && ! stillSpeaks (run))
                    continue;

                preparedness[run.cue] = cue::runWordOf (run);
            }

            /*  AND ONE THAT FAILED LONGER AGO THAN THE TICK STILL LOOKS: it is
                the newest of its cue, so nothing after it in the walk above
                would have spoken over it - set last, as the walk of every run
                set it. */
            for (const auto& cueId : ahead)
                if (const auto* newest = runs.newestOf (cueId); newest != nullptr && stillSpeaks (*newest))
                    preparedness[cueId] = cue::runWordOf (*newest);

            if (picturesAhead)
            {
                const auto renderer = videoHost != nullptr ? videoHost->readouts() : video::Readouts {};

                for (const auto& entry : lists->ahead())
                    if (entry.kind != "sound" && preparedness.count (entry.cue) == 0)
                        preparedness[entry.cue] = cue::videoWordOf (entry.missing, entry.rendering, renderer.renderer,
                                                                    renderer.heldCurrent, renderer.heldOf (entry.path));
            }

            const auto* row = rowNamed ("cue", "prepare");
            const auto* errorRow = rowNamed ("cue", "prepareError");

            for (const auto& cueId : declaredCues)
            {
                const auto found = preparedness.find (cueId);
                const auto known = found != preparedness.end();

                if (row != nullptr)
                    runtime.push_back (makeLeaf (pathOf ({ godot, "/cue/", cueId, "/prepare" }), *row,
                                                 known && ! found->second.word.empty() ? found->second.word
                                                                                       : std::string (row->defaultText)));

                if (errorRow != nullptr)
                    runtime.push_back (makeLeaf (pathOf ({ godot, "/cue/", cueId, "/prepareError" }), *errorRow,
                                                 known ? found->second.error : std::string {}));
            }
        }

        /*  WHAT THE ANALYSER HAS PUBLISHED, ASKED ONCE. Every hash below and
            every run's timbre further down read this one map, so a publish
            costs one pointer copy under MediaInfo's short lock however many
            clips are playing - and all of them answer out of the same moment,
            rather than a record landing between two runs and giving one of
            them colours the other does not have. Empty with no MediaInfo. */
        const auto mediaRecords = mediaInfo != nullptr ? mediaInfo->snapshot()
                                                       : std::shared_ptr<const audio::MediaRecords> {};

        /*  THE HASH OF EACH MEDIA CUE'S FILE, against the roster the document
            half left behind: `prepare`'s pair, the other half of the skip in
            `collectCue` (§14.5). A hash arrives from the analyser's thread
            while nothing about the show moves, so it is read here, where
            nothing is cached.

            EMPTY UNTIL THE RECORD HAS A PYRAMID AS WELL AS A HASH. The analyser
            publishes the two together, and asking for both here too means no
            client can ever read a hash that `/media/<hash>/timbre` would answer
            with a 404. */
        /*  A MOVIE IS ON THE SAME ROSTER (namespace draft §55.5) for its frame
            rate and codec, which arrive the same way; it has no hash row. */
        const auto* hashRow = rowNamed ("media", "hash");
        const auto* rateRow = rowNamed ("video", "frameRate");
        const auto* codecRow = rowNamed ("video", "codec");

        for (const auto& [cueId, file] : declaredMedia)
        {
            const auto record = mediaRecords != nullptr ? mediaRecords->find (file)
                                                        : audio::MediaRecords::const_iterator {};
            const auto found = mediaRecords != nullptr && record != mediaRecords->end();
            const auto base = pathOf ({ godot, "/cue/", cueId, "/" });

            if (video::movie::isMovieName (file))
            {
                if (rateRow != nullptr)
                    runtime.push_back (makeLeaf (pathOf ({ base, "frameRate" }), *rateRow,
                                                 osc::formatDouble (found ? record->second.frameRate : 0.0)));

                if (codecRow != nullptr)
                    runtime.push_back (makeLeaf (pathOf ({ base, "codec" }), *codecRow, found ? record->second.codec : std::string {}));

                continue;
            }

            if (hashRow == nullptr)
                continue;

            runtime.push_back (makeLeaf (pathOf ({ base, "hash" }), *hashRow,
                                         found && record->second.pyramid != nullptr ? record->second.contentHash
                                                                                      : std::string {}));
        }

        /*  WHO HOLDS EACH DECLARED SLOT, AND WHO IS WAITING FOR IT.

            Read off the run table rather than kept beside it, which is the
            answer `isTrackBusy` already gives for a voice: a second record of
            who holds what is a second thing to keep in step, and the one that
            is wrong is always the copy. So this is a scan, and it is the same
            scan on a replay.

            The roster comes from the document half, which walked the show the
            last time it changed. */
        for (const auto& slotId : declaredSlots)
        {
            const auto base = std::string (godot) + "/slot/" + slotId;

            for (const auto* row : doc::Schema::rowsForOwner ("slot"))
            {
                const auto name = std::string (row->name);

                if (name != "holder" && name != "pending")
                    continue;

                std::string text;

                if (name == "holder")
                {
                    const auto* holder = runs.holderOf (slotId);
                    text = holder != nullptr ? holder->id : std::string {};
                }
                else
                {
                    std::vector<std::string> waiting;

                    for (const auto* run : runs.waitersFor (slotId))
                        waiting.push_back (run->id);

                    text = joinIds (waiting);
                }

                runtime.push_back (makeLeaf (base + "/" + name, *row, text));
            }
        }

        /*  WHERE EACH RACK CHANNEL'S LOOP IS PLAYING (Phase 9c): off the
            account, which the Runner's hook sets from the audio side a tick at
            a time - so every publish, as `holder` is. A replay has no audio
            and reads nought. */
        if (const auto* playheadRow = rowNamed ("rackChannel", "playhead"))
            for (const auto& channelId : declaredRackChannels)
                runtime.push_back (makeLeaf (std::string (godot) + "/slot/" + channelId + "/playhead",
                                             *playheadRow,
                                             osc::formatDouble (takes != nullptr ? takes->of (channelId).playhead
                                                                                 : 0.0)));

        for (const auto* row : doc::Schema::rowsForOwner ("runs"))
            runtime.push_back (makeLeaf (std::string (godot) + "/run/" + std::string (row->name),
                                         *row, runOrder));

        /*  WHAT EACH DEVICE'S LISTEN IS DOING (O.10): off until a curve is armed
            on a device that can be asked, then the listener's word. */
        if (const auto* listenRow = rowNamed ("mount", "listen"))
            for (const auto& mountId : declaredMounts)
                runtime.push_back (makeLeaf (std::string (godot) + "/mount/" + mountId + "/listen", *listenRow,
                                             listenStatusOf ? listenStatusOf (mountId) : std::string ("off")));

        /*  AND WHAT EACH DEVICE'S CONNECTION IS DOING (namespace draft §57,
            AFJ; DP.6): off for a device not reached over one, else the links
            table's word for it - opening, open, retrying, closed - and its
            sentence. Every publish, as LISTEN: the link moves on its own
            thread, with no command. A replay and a tree dump have no table,
            and open nothing: off. */
        if (const auto* linkRow = rowNamed ("mount", "link"))
            if (const auto* linkProblemRow = rowNamed ("mount", "linkProblem"))
                for (const auto& mountId : declaredMounts)
                {
                    /*  BY THE DOCUMENT'S WORD, not the loaded declaration's: a
                        device the load refused - no port yet - still has a
                        link the table knows nothing of, and a row that read
                        off for it would be right; one refused for its
                        framing has a worker reading the stream wrong, and a
                        row that says so is the honest one. */
                    const auto transport = document.getAttribute (std::string (godot) + "/mount/" + mountId + "/transport")
                                               .value_or (std::string ("udp"));
                    const auto wire = document.getAttribute (std::string (godot) + "/mount/" + mountId + "/wire")
                                          .value_or (std::string ("osc"));
                    const auto* table = transport == "tcp" ? links
                                      : transport == "mqtt" ? mqttLinks
                                      : transport == "udp" && wire == "ssc" ? datagramLinks
                                                                            : nullptr;
                    const auto overLink = table != nullptr;
                    const auto linkState = overLink ? table->stateOf (mountId) : serial::PortState {};
                    const auto base = std::string (godot) + "/mount/" + mountId + "/";

                    /*  A BASE STATION OVER HTTPS (§124, BET): its worker's own
                        words, and the certificate it last presented. */
                    if (transport == "https")
                    {
                        const auto station = sscV2 != nullptr ? sscV2->stateOf (mountId) : net::SscV2State {};
                        runtime.push_back (makeLeaf (base + "link", *linkRow, station.state));
                        runtime.push_back (makeLeaf (base + "linkProblem", *linkProblemRow, station.problem));
                        if (const auto* certificateRow = rowNamed ("mount", "certificate"))
                            runtime.push_back (makeLeaf (base + "certificate", *certificateRow, station.certificate));
                        continue;
                    }

                    runtime.push_back (makeLeaf (base + "link", *linkRow, overLink ? linkState.state : std::string ("off")));
                    runtime.push_back (makeLeaf (base + "linkProblem", *linkProblemRow,
                                                 overLink ? linkState.problem : std::string {}));
                    if (const auto* certificateRow = rowNamed ("mount", "certificate"))
                        runtime.push_back (makeLeaf (base + "certificate", *certificateRow, std::string {}));
                }

        /*  WHAT EACH SURFACE'S ROTARIES ARE SHOWING (author, 2026-09-25): its
            page, which of them, how many, what it last wrote and how often a
            hand moved it (namespace draft §101). Every
            publish, because a page moves with no command - the surface's own
            buttons - and the cached half would freeze it. */
        for (const auto& surfaceId : declaredSurfaces)
        {
            const auto page = surfaces != nullptr ? surfaces->pageOf (surfaceId)
                                                  : surface::SurfaceTable::Page {};
            const auto base = std::string (godot) + "/surface/" + surfaceId + "/";

            for (const auto* row : doc::Schema::rowsForOwner ("surface"))
            {
                const auto name = std::string (row->name);

                if (! isPageRow (name))
                    continue;

                const auto text = name == "page"      ? page.word
                                : name == "pageIndex" ? std::to_string (page.index)
                                : name == "pageCount" ? std::to_string (page.count)
                                : name == "moves"     ? std::to_string (page.moves)
                                : name == "keys"      ? (surfaces != nullptr ? surfaces->keysOf (surfaceId)
                                                                             : std::string {})
                                                      : page.edited;

                runtime.push_back (makeLeaf (base + name, *row, text));
            }
        }

        /*  WHAT EACH STRIP IS DOING (PRD §3.16, §3.27), read off the run table
            the way a slot's holder is: the node its fader rides now, the word
            its display shows, and the cue on it. A dca strip rides its DCA's
            trim; a sampler strip rides the trim of the run holding it, which
            changes at every handover - that is how one fader plays a different
            sound after a bank change. */
        /*  THE FLIPPED FADERS' RIDES (namespace draft §34): what each lane's
            fader rides - the number as it is heard, where the file is or where
            it starts, until its lane is armed and touched in a pass, and the
            hand's level from then on. The level's at `/godot/surface/laneRide`,
            a send's at its mix's `laneRide`. Nothing while nothing is flipped. */
        const auto flipped = lanes != nullptr && lanes->flipped();
        const juce::ValueTree flippedCue = flipped ? document.findById (lanes->cue()) : juce::ValueTree {};

        /*  THE OSC CUE ARMED FOR RECORDING ITS CURVES (namespace draft 45,
            O.9): which cue, which curves, whether a pass runs and what the last
            one ended in - every publish, beside the rides they go with. A cue
            deleted since is no arming: empty, as the faders' flipped cue is. */
        for (const auto* row : doc::Schema::rowsForOwner ("curves"))
        {
            const auto name = std::string (row->name);
            const auto armedCue = curveTable != nullptr && curveTable->armed()
                                    && document.findById (curveTable->cue()).isValid();
            std::string text;

            if (name == "cue" && armedCue)
                text = curveTable->cue();

            if (name == "rec" && armedCue)
                for (const auto& id : curveTable->armedCurves())
                    text += (text.empty() ? "" : " ") + id;

            if (name == "recording")
                text = curveTable != nullptr && curveTable->recording ? "true" : "false";

            if (name == "pass" && curveTable != nullptr)
                text = curveTable->lastPass;

            runtime.push_back (makeLeaf (std::string (godot) + "/curves/" + name, *row, text));
        }

        /*  A TEXT CUE'S FIELDS (namespace draft 61, AKM): every blank the show's
            words hold and every name written, each with its value tonight - so a
            client reading the namespace finds what it may fill, and reads back
            what it filled. BUILT BY HAND, on `list/aim`'s shape - a string,
            written, never saved - since a field's address has no row word. */
        if (const auto* aim = rowNamed ("list", "aim"))
        {
            static const auto fieldRow = [aim]
            {
                auto row = *aim;
                row.owner = "text";
                row.name = "value";
                row.description = "A text cue's field (namespace draft 61): what every blank of this name in the"
                                  " words shows, tonight - written by anybody, under the lock too, never saved.";
                row.plain = "What a text cue shows wherever its words have a blank of this name. Anybody may"
                            " write it while the show runs, even when it is locked; it is not saved.";
                return row;
            }();

            if (document.showRevision() != blanksRevision)
            {
                blanksRevision = document.showRevision();
                blankNames.clear();

                std::function<void (const juce::ValueTree&)> walk = [&] (const juce::ValueTree& node)
                {
                    if (node.hasType ("Video") && node.getProperty ("source").toString() == "text")
                        for (auto& name : video::blanksIn (node.getProperty ("words").toString().toStdString()))
                            if (std::find (blankNames.begin(), blankNames.end(), name) == blankNames.end())
                                blankNames.push_back (std::move (name));

                    for (const auto& child : node)
                        walk (child);
                };

                walk (document.root());
            }

            std::set<std::string> fields (blankNames.begin(), blankNames.end());

            if (textFields != nullptr)
                for (const auto& [name, value] : textFields->all())
                    fields.insert (name);

            for (const auto& name : fields)
                runtime.push_back (makeLeaf (std::string (godot) + "/text/" + name, fieldRow,
                                             textFields != nullptr ? textFields->valueOf (name) : std::string {}));
        }

        /*  WHAT EACH ARMED CURVE RIDES: the device's report or the hand's
            value once one has latched it in a pass, its own curve where the
            clock is until then. Nothing for a curve nobody armed. */
        if (const auto* rideRow = rowNamed ("curve", "ride"); rideRow != nullptr && curveTable != nullptr)
            for (const auto& id : curveTable->armedCurves())
            {
                if (! document.findById (id).isValid())
                    continue;

                const auto found = curveTable->rides.find (id);

                runtime.push_back (makeLeaf (std::string (godot) + "/curve/" + id + "/ride", *rideRow,
                                             osc::formatDouble (found != curveTable->rides.end()
                                                                  ? found->second.value : 0.0)));
            }

        if (flipped)
            for (const auto& key : declaredLaneKeys)
            {
                const auto found = lanes->rides.find (key);
                const auto db = found != lanes->rides.end() ? found->second.rideDb
                                                            : (key == cue::levelLaneKey ? 0.0 : -120.0);

                //  An aux's under its slot, by the rack channel's row (§177).
                const auto aux = isDeclaredAuxLane (key);
                const auto* row = key == cue::levelLaneKey ? rowNamed ("surfaces", "laneRide")
                                                           : rowNamed (aux ? "rackChannel" : "bus", "laneRide");

                if (row != nullptr)
                    runtime.push_back (makeLeaf (key == cue::levelLaneKey
                                                   ? std::string (godot) + "/surface/laneRide"
                                                   : cue::sendLaneRideAddress (key, aux),
                                                 *row, osc::formatDouble (std::round (db * 100.0) / 100.0)));

                /*  AND THE KNOB'S, A SEND'S LEAN (namespace draft 152, BKX):
                    only where the cue sends into this mix with a shape that
                    leans - absent, the knob turns nothing. */
                if (key == cue::levelLaneKey)
                    continue;

                if (const auto* panRow = rowNamed (aux ? "rackChannel" : "bus", "panRide"); panRow != nullptr)
                    for (const auto& child : flippedCue)
                    {
                        if (! child.hasType ("Send") || child[juce::Identifier ("bus")].toString().toStdString() != key)
                            continue;

                        if (! cue::leanRowOfSend (child).empty())
                        {
                            const auto pan = lanes->rides.find (cue::panLaneKeyOf (key));
                            const auto lean = pan != lanes->rides.end() ? pan->second.rideDb : 0.0;

                            runtime.push_back (makeLeaf (cue::sendPanRideAddress (key, aux),
                                                         *panRow, osc::formatDouble (std::round (lean * 1000.0) / 1000.0)));
                        }

                        break;
                    }
            }

        /*  AND THE KNOBS' RIDES ON THE FLIPPED CUE'S EQ AND DYNAMICS (namespace
            draft 153): each row's value as heard - its lane where the file is,
            or the row as written - or the hand's in a pass, for the EQ and
            Dynamics pages to show and turn. */
        if (flipped && flippedCue.isValid() && flippedCue.hasType ("Media"))
        {
            static const cue::Reader schema;

            for (const auto& lane : cue::paramLanes)
            {
                const auto* row = rowNamed ("surfaces", cue::paramRideRow (lane.row));

                if (row == nullptr)
                    continue;

                const auto found = lanes->rides.find (std::string (lane.row));
                const auto value = found != lanes->rides.end() ? found->second.rideDb
                                                               : schema.number (flippedCue, "sound", std::string (lane.row).c_str());

                runtime.push_back (makeLeaf (cue::paramRideAddress (lane.row), *row,
                                             osc::formatDouble (std::round (value * 1000.0) / 1000.0)));
            }
        }

        for (const auto& strip : declaredStrips)
        {
            std::string target;
            std::string word;
            std::string cueText;

            /*  A FLIPPED FADER rides its lane and nothing else while the faders
                are flipped (namespace draft §34, UN): strip k of a fader surface
                is lane k - before its DCA and before any clip the sampler put
                under it, whose claim is untouched and comes back to it when the
                faders flip back. A strip past the last lane is dark. Its word
                says whether its REC is armed, and whether it is being written:
                armed and touched in a pass. A send switched off says so (US). */
            /*  A BINDING STRIP (§162) is its binding's control, flipped or not:
                it rides no node of its own - the binding writes - so its target
                is empty and its word says so. */
            if (strip.role == "binding")
            {
                word = strip.binding.empty() ? "unassigned" : "binding";
            }
            else if (flipped && ! strip.pad)
            {
                word = "free";

                /*  The level on the first strip, then the sends from the one the
                    arrows moved to (§179). */
                if (const auto key = strip.index >= 0 ? cue::laneOnStrip (declaredLaneKeys, lanes->firstSend,
                                                                          static_cast<std::size_t> (strip.index))
                                                      : std::string {};
                    ! key.empty())
                {
                    cueText = lanes->cue();
                    const auto ride = lanes->rides.find (key);
                    const auto writing = lanes->recording && lanes->isArmed (key)
                                           && ride != lanes->rides.end() && ride->second.touched;
                    auto off = false;

                    if (key != cue::levelLaneKey)
                        for (const auto& child : flippedCue)
                            if (child.hasType ("Send") && child[juce::Identifier ("bus")].toString().toStdString() == key)
                                off = document.getAttribute (std::string (godot) + "/send/"
                                                               + child[idProperty].toString().toStdString() + "/on")
                                        .value_or ("true") == "false";

                    target = key == cue::levelLaneKey ? std::string (godot) + "/surface/laneRide"
                                                      : cue::sendLaneRideAddress (key, isDeclaredAuxLane (key));
                    word = writing                 ? "recording"
                         : lanes->isArmed (key)    ? "rec"
                         : off                     ? "off"
                                                   : "lane";
                }
            }
            else if (strip.role == "dca")
            {
                word = strip.dca.empty() ? "unassigned" : "dca";

                if (! strip.dca.empty())
                    target = std::string (godot) + "/dca/" + strip.dca + "/trim";
            }
            else if (const auto* holder = runs.holderOf (strip.id); holder != nullptr)
            {
                target = std::string (godot) + "/run/" + holder->id + "/trim";
                cueText = holder->cue;

                const auto* group = runs.find (holder->parent);
                const auto closing = group != nullptr
                                       && (group->closing
                                             || std::find (group->lostStrips.begin(),
                                                           group->lostStrips.end(), strip.id)
                                                  != group->lostStrips.end());

                /*  A POOL'S STRIP SAYS WHAT ITS CLIPS ARE DOING (namespace draft
                    §168, BQT): the pool's run holds the strip and is never
                    launched itself, so its own state is armed for as long as
                    the bank is - held while a hand holds any of its clips, then
                    playing while any sounds or is on its way, stopping while
                    the last of them goes out over its release. */
                auto poolHeld = false, poolPlaying = false, poolStopping = false;

                if (holder->pool.on)
                    for (const auto* member : runs.childrenOf (holder->id))
                    {
                        if (member->isFinished())
                            continue;

                        poolHeld = poolHeld || member->held;
                        poolStopping = poolStopping || member->state == cue::runState::stopping;
                        poolPlaying = poolPlaying || member->state == cue::runState::playing
                                        || member->state == cue::runState::waiting
                                        || (member->state == cue::runState::armed && member->launchRequested);
                    }

                if (closing)
                    word = "closing";
                else if (holder->pool.on)
                    word = poolHeld                                                             ? "held"
                         : poolPlaying                                                          ? "playing"
                         : poolStopping || holder->state == cue::runState::stopping             ? "stopping"
                                                                                                : "armed";
                else if (holder->held)
                    word = "held";
                else if (holder->state == cue::runState::stopping)
                    word = "stopping";
                else if (holder->state == cue::runState::playing
                          || holder->state == cue::runState::waiting
                          || holder->launchRequested)
                    word = "playing";
                else if (! holder->pending.empty())
                    word = "pending";
                else
                    word = "armed";
            }
            else if (const auto waiting = runs.waitersFor (strip.id); ! waiting.empty())
            {
                word = "pending";
                cueText = waiting.front()->cue;
            }
            else
            {
                word = "free";
            }

            const auto base = std::string (godot) + "/slot/" + strip.id + "/";

            for (const auto* row : doc::Schema::rowsForOwner ("strip"))
            {
                const auto name = std::string (row->name);

                if (name == "target")
                    runtime.push_back (makeLeaf (base + name, *row, target));
                else if (name == "word")
                    runtime.push_back (makeLeaf (base + name, *row, word));
                else if (name == "cue")
                    runtime.push_back (makeLeaf (base + name, *row, cueText));
            }
        }

        /*  WHAT THE RENDERER FOUND TONIGHT (Phase 8a, namespace draft 35.3):
            the displays this machine has, how the renderer is, and per video
            output whether a display is behind it and how its frames are
            going. From this half because none of it is anything somebody
            decided, and all of it moves while the show does not. */
        {
            const auto found = videoHost != nullptr ? videoHost->readouts() : video::Readouts {};

            if (! declaredVideoOutputs.empty() || videoHost != nullptr)
                for (const auto* row : doc::Schema::rowsForOwner ("videoOutputs"))
                {
                    const auto name = std::string (row->name);
                    std::string text;

                    if (name == "displays")
                    {
                        for (const auto& display : found.displays)
                            text += (text.empty() ? "" : "\n") + display.name;
                    }
                    else if (name == "renderer")
                        text = found.renderer;
                    else if (name == "rendererProblem")
                        text = found.rendererProblem;
                    else if (name == "projectorsHidden")
                        text = videoHost != nullptr && videoHost->projectorsHidden() ? "true" : "false";
                    else if (name == "ffmpeg")
                        text = converter != nullptr ? converter->ffmpegPath() : std::string {};
                    else if (name == "ffmpegInstall")
                    {
                        if (installer != nullptr)
                        {
                            const auto status = installer->status();

                            if (! status.state.empty())
                                text = status.state + "\t" + std::to_string (status.percent) + "\t" + status.problem
                                     + "\t" + video::ffmpeg::downloadSource();
                        }
                    }
                    else if (name == "conversions")
                    {
                        if (converter != nullptr)
                            for (const auto& status : converter->statuses())
                                text += (text.empty() ? "" : "\n") + status.sourceName + "\t" + status.state + "\t"
                                      + std::to_string (static_cast<int> (status.progress * 100.0)) + "\t" + status.problem;
                    }
                    else if (name == "cards")
                        text = found.cards;
                    else
                        continue;

                    runtime.push_back (makeLeaf (std::string (godot) + "/videoOutput/" + name, *row, text));
                }

            for (const auto& outputId : declaredVideoOutputs)
            {
                const auto* entry = found.output (outputId);
                const auto base = std::string (godot) + "/videoOutput/" + outputId + "/";

                for (const auto* row : doc::Schema::rowsForOwner ("videoOutput"))
                {
                    if (row->persist != doc::Persist::none)
                        continue;

                    const auto name = std::string (row->name);
                    std::string text;

                    if (name == "bound")
                        text = entry != nullptr && entry->bound ? "true" : "false";
                    else if (name == "problem")
                        text = entry != nullptr ? entry->problem
                                                : (found.renderer == "running" ? std::string ("the renderer has not reached it yet")
                                                                               : std::string ("the renderer is not running"));
                    else if (name == "testPattern")
                        text = videoHost != nullptr && videoHost->identifying (outputId) ? "true" : "false";
                    else if (name == "grid")
                        text = videoHost != nullptr && videoHost->gridding (outputId) ? "true" : "false";
                    else if (name == "framesPresented")
                        text = std::to_string (entry != nullptr ? entry->framesPresented : 0);
                    else if (name == "framesLate")
                        text = std::to_string (entry != nullptr ? entry->framesLate : 0);
                    else if (name == "presentJitter")
                        text = osc::formatDouble (entry != nullptr ? entry->jitterMs : 0.0);
                    else if (name == "latency")
                        text = osc::formatDouble (entry != nullptr ? entry->latencyMs : 0.0);
                    else if (name == "skew")
                        text = osc::formatDouble (entry != nullptr ? entry->skewPpm : 0.0);
                    else if (name == "reference")
                        text = entry != nullptr ? entry->reference : std::string ("none");
                    else if (name == "soundLate")
                        text = std::to_string (entry != nullptr ? entry->soundLate : 0);
                    else if (name == "soundSent")
                        text = std::to_string (entry != nullptr ? entry->soundSent : 0);
                    else
                        continue;

                    runtime.push_back (makeLeaf (base + name, *row, text));
                }
            }

            /*  WHAT EACH VIDEO INPUT IS DOING TONIGHT (namespace draft §44, YB),
                and what other programs offer this machine now. */
            if (! declaredVideoInputs.empty() || videoHost != nullptr)
                for (const auto* row : doc::Schema::rowsForOwner ("videoInputs"))
                {
                    if (row->name == "available")
                        runtime.push_back (makeLeaf (std::string (godot) + "/videoInput/available", *row, found.available));
                    else if (row->name == "devices")
                        runtime.push_back (makeLeaf (std::string (godot) + "/videoInput/devices", *row, found.devices));
                }

            for (const auto& inputId : declaredVideoInputs)
            {
                const auto* entry = found.input (inputId);
                const auto base = std::string (godot) + "/videoInput/" + inputId + "/";

                for (const auto* row : doc::Schema::rowsForOwner ("videoInput"))
                {
                    if (row->persist != doc::Persist::none)
                        continue;

                    const auto name = std::string (row->name);
                    std::string text;

                    if (name == "connected")
                        text = entry != nullptr && entry->connected ? "true" : "false";
                    else if (name == "width")
                        text = std::to_string (entry != nullptr ? entry->width : 0);
                    else if (name == "height")
                        text = std::to_string (entry != nullptr ? entry->height : 0);
                    else if (name == "frameRate")
                        text = osc::formatDouble (entry != nullptr ? entry->frameRate : 0.0);
                    else if (name == "format")
                        text = entry != nullptr ? entry->format : std::string {};
                    else if (name == "problem")
                        text = entry != nullptr ? entry->problem
                                                : (found.renderer == "running" ? std::string ("the renderer has not reached it yet")
                                                                               : std::string ("the renderer is not running"));
                    else
                        continue;

                    runtime.push_back (makeLeaf (base + name, *row, text));
                }
            }

            /*  HOW EACH SERIAL PORT IS TONIGHT (namespace draft §51, PC.10), and
                the last line it said. */
            for (const auto& serialId : declaredSerials)
            {
                const auto base = std::string (godot) + "/serial/" + serialId + "/";
                const auto port = serialTable != nullptr ? serialTable->stateOf (serialId) : serial::PortState {};

                for (const auto* row : doc::Schema::rowsForOwner ("serial"))
                {
                    if (row->persist != doc::Persist::none)
                        continue;

                    const auto name = std::string (row->name);
                    std::string text;

                    if (name == "state")
                        text = port.state;
                    else if (name == "problem")
                        text = port.problem;
                    else if (name == "lastLine")
                        text = serialHeard != nullptr ? serialHeard->lastLine (serialId) : std::string {};
                    else
                        continue;

                    runtime.push_back (makeLeaf (base + name, *row, text));
                }
            }


            /*  AND EACH VIDEO INSERT (§44, YE, YH): what comes back, how often,
                how long since the last, and why a cue shows black. */
            for (const auto& insertId : declaredVideoInserts)
            {
                const auto* entry = found.insert (insertId);
                const auto base = std::string (godot) + "/videoInsert/" + insertId + "/";

                for (const auto* row : doc::Schema::rowsForOwner ("videoInsert"))
                {
                    if (row->persist != doc::Persist::none)
                        continue;

                    const auto name = std::string (row->name);
                    std::string text;

                    if (name == "connected")
                        text = entry != nullptr && entry->connected ? "true" : "false";
                    else if (name == "frameRate")
                        text = osc::formatDouble (entry != nullptr ? entry->frameRate : 0.0);
                    else if (name == "returnAge")
                        text = osc::formatDouble (entry != nullptr ? entry->returnAge : 0.0);
                    else if (name == "problem")
                        text = entry != nullptr ? entry->problem
                                                : (found.renderer == "running" ? std::string ("the renderer has not reached it yet")
                                                                               : std::string ("the renderer is not running"));
                    else
                        continue;

                    runtime.push_back (makeLeaf (base + name, *row, text));
                }
            }

            /*  WHAT EACH CANVAS SHOWS, as one colour (namespace draft §38, WR):
                a DCA strip's ring, for a canvas the DCA rides. */
            for (const auto& [canvasId, rgb] : found.canvasTints)
                for (const auto* row : doc::Schema::rowsForOwner ("canvas"))
                    if (row->name == "tint")
                        runtime.push_back (makeLeaf (std::string (godot) + "/canvas/" + canvasId + "/tint", *row,
                                                     video::tintText (rgb)));
        }

        /*  WHAT EACH PICTURE RUN SHOWS, as one colour (namespace draft §38, WR),
            read once for every run below. */
        const auto pictureTints = videoHost != nullptr ? videoHost->readouts().layerTints
                                                       : std::vector<std::pair<std::string, std::uint32_t>> {};

        /*  WHAT EACH DCA IS TRIMMING BY TONIGHT (PRD §3.28), against the
            roster the document half left behind. From this half because a trim
            is what a fader is doing - it moves fifty times a second while a
            hand rides it and nothing about the show does - and the other half
            is a cache. */
        for (const auto& dcaId : declaredDcas)
            for (const auto* row : doc::Schema::rowsForOwner ("dca"))
                if (row->name == "trim")
                    runtime.push_back (makeLeaf (std::string (godot) + "/dca/" + dcaId + "/trim", *row,
                                                 osc::formatDouble (dcas != nullptr ? dcas->trimOf (dcaId)
                                                                                    : 0.0)));

        for (const auto& run : runs.current())
        {
            if (run.id.empty())
                continue;

            if (run.endedAtTick >= 0 && tick - run.endedAtTick > cue::retentionTicks)
                continue;

            const auto base = std::string (godot) + "/run/" + run.id;

            /*  A POOL'S STRIP READS THE CLIP ITS LAST PRESS STARTED (namespace
                draft §168, BQT): the pool's run holds the strip and plays
                nothing of its own, so what the strip pulses with, its colours
                and a picture's tint are that member's while it is going -
                nothing once it has ended, as a single clip's. Its meter and
                position the Runner has copied onto the pool's run already. */
            const auto* readFrom = &run;

            if (run.pool.on)
                if (const auto* last = runs.find (run.pool.lastStarted);
                    last != nullptr && ! last->isFinished() && last->parent == run.id)
                    readFrom = last;

            for (const auto& entry : runRows())
            {
                std::string text;

                switch (entry.which)
                {
                    case RunRow::cue:       text = run.cue; break;
                    case RunRow::kind:      text = run.kind; break;
                    case RunRow::state:     text = run.state; break;
                    case RunRow::track:     text = std::to_string (run.track); break;
                    case RunRow::position:  text = osc::formatDouble (run.position); break;

                    /*  WHEN IT STARTED, as the tick a GO was applied on - which is
                        what the runner already keeps in order to measure lateness,
                        handed out so a client can order a pane by it. */
                    case RunRow::started:   text = std::to_string (run.launchRequestedAtTick); break;

                    /*  HOW LONG UNTIL IT DOES THE NEXT THING, and nought whenever
                        it is not in a wait - so a reader never has to ask the state
                        node whether this one means anything.

                        FROM THE DEADLINE AND NOT FROM A COUNTER. `dueTick` is an
                        absolute tick a handler set from its own tick, so this is a
                        subtraction rather than an accumulation: a client that
                        missed twenty publishes reads the truth on the next one, and
                        nothing here can drift. */
                    case RunRow::remaining: text = osc::formatDouble (remainingOf (run, tick)); break;

                    /*  A table lookup at that same position, every tick: the 10 in
                        the row is what a surface is told to draw it at, and nothing
                        here throttles it (§14.5). */
                    case RunRow::timbre:    text = timbreText (*readFrom, mediaRecords.get()); break;
                    case RunRow::envelope:  text = envelopeText (*readFrom, mediaRecords.get()); break;

                    //  A picture's colour, from the renderer (namespace draft §38, WR).
                    case RunRow::tint:
                        for (const auto& [layerId, rgb] : pictureTints)
                            if (layerId == readFrom->id)
                                text = video::tintText (rgb);
                        break;

                    //  What left the track after the fader, to a tenth, as the envelope is.
                    case RunRow::meter:     text = osc::formatDouble (std::round (run.meter * 10.0) / 10.0); break;
                    //  What its own dynamics took off, to a tenth (namespace draft §141).
                    case RunRow::reduction: text = osc::formatDouble (std::round (run.reduction * 10.0) / 10.0); break;
                    case RunRow::level:     text = osc::formatDouble (run.level); break;
                    //  The speed it plays at now (namespace draft §22), to a thousandth.
                    case RunRow::rate:      text = osc::formatDouble (std::round (run.rateNow * 1000.0) / 1000.0); break;
                    case RunRow::trim:      text = osc::formatDouble (run.trim); break;
                    case RunRow::late:      text = std::to_string (run.late); break;
                    case RunRow::parent:    text = run.parent; break;
                    case RunRow::children:  text = joinIds (run.children); break;
                    case RunRow::phase:     text = run.phase; break;
                    case RunRow::claims:    text = joinIds (run.claims); break;
                    case RunRow::pending:   text = joinIds (run.pending); break;
                    case RunRow::warning:   text = run.warning; break;
                    case RunRow::asserted:  text = run.asserted ? "true" : "false"; break;

                    //  Whether a seek would move it, as the Runner keeps it (K9, namespace draft §23.18).
                    case RunRow::seekable:  text = run.seekable && ! run.isFinished() ? "true" : "false"; break;

                    /*  The round a scrub is held to, as the Runner solved it (namespace draft §30.6). */
                    case RunRow::roundFrom:   text = osc::formatDouble (run.roundFrom); break;
                    case RunRow::roundLength: text = osc::formatDouble (run.roundLength); break;
                    case RunRow::strip:     text = run.strip; break;
                    case RunRow::held:      text = run.held ? "true" : "false"; break;
                    case RunRow::solo:      text = run.solo ? "true" : "false"; break;
                    case RunRow::error:     text = run.error; break;

                    //  A process cue's patch, as its host last saw it (namespace draft §51).
                    case RunRow::processState:   text = run.processState; break;
                    case RunRow::processLate:    text = std::to_string (run.processLate); break;
                    case RunRow::processDropped: text = std::to_string (run.processDropped); break;
                    case RunRow::said:           text = run.processSaid; break;
                    case RunRow::ports:          text = run.processPorts; break;
                    case RunRow::iteration:  text = std::to_string (run.iteration); break;
                    case RunRow::iterations: text = std::to_string (run.iterations); break;
                    /*  A POOL'S, THE ORDER ITS NEXT PRESSES PLAY (namespace draft
                        §168): every member once, the next first - the Runner's
                        readout. A shuffled pool's drawn round is in the log. */
                    case RunRow::round:      text = joinIds (run.pool.on ? run.pool.upcoming : run.round); break;

                    //  The member a pool's last press started, by its cue (namespace draft §168).
                    case RunRow::member:     text = run.pool.lastStartedCue; break;
                    case RunRow::pruned:     text = joinIds (run.pruned); break;
                    case RunRow::seed:       text = std::to_string (run.seed); break;
                    case RunRow::range:      text = std::to_string (run.range); break;
                    case RunRow::rangeIteration: text = std::to_string (run.rangeIteration); break;

                    /*  Where a timecode run's code has got to (namespace draft §59),
                        as the Runner wrote it - a copy, and empty for every other
                        kind, so no other run pays for a label it does not have. */
                    case RunRow::timecode:   text = run.timecode; break;

                    /*  How a time group's member keeps up with its code (namespace
                        draft §60, TG.8), as the Runner's hook last measured it: a
                        copy, nought and empty for every run nothing chases. */
                    case RunRow::chaseError: text = osc::formatDouble (std::round (run.chaseError * 100.0) / 100.0); break;
                case RunRow::joinDb: text = osc::formatDouble (std::round (run.joinDb * 100.0) / 100.0); break;

                    //  What a lined-up timeline holds its members to (namespace draft §140): the group run's own, a copy.
                    case RunRow::lineUp: text = std::to_string (run.lineUp); break;
                    case RunRow::chaseState: text = run.chaseState; break;

                    /*  THE SAMPLE ITS SOUND WAS PLACED ON (namespace draft §58,
                        RD.9b), on the audio side's own count: what a capture's
                        sidecar ties the inputs' frames to, so the bench can put a
                        GO and the click it heard back on one axis. Nought until it
                        is placed, and always in a replay, which places nothing. */
                    case RunRow::launchSample: text = std::to_string (run.launchedAtSample); break;
                    case RunRow::other:      text = std::string (entry.row->defaultText); break;
                }

                runtime.push_back (makeLeaf (base + entry.suffix, *entry.row, text));
            }
        }

        /*  "/", "/godot" and "/godot/document" belong to the document half, so
            the runtime half must not carry them too - `find` looks in one and
            then the other, and a duplicate would make the answer depend on
            which it reached first. What is left for this side to add is
            "/godot/engine".

            AND EVERY CUE AND EVERY SLOT, which is new here and closes a hole
            that was already open: the runtime half has published a slot's
            `holder` and `pending` since PR 4.3, so `/godot/slot` and
            `/godot/slot/<id>` were already being carried by both halves. No
            test caught it because the case needs a show with a declared slot AND
            the whole-tree walk that counts addresses, and no fixture had both.
            `prepare` puts every CUE in the same position, which is what made it
            visible. A media cue's `hash` needs nothing more: a media cue is a
            cue, so `declaredCues` already names its container, and
            `/godot/run/<id>`, where `timbre` lives, is this half's alone. */
        std::vector<std::string> ownedByTheDocument {
            std::string (rootAddress), std::string (godot),
            std::string (godot) + "/document",
            std::string (godot) + "/audio",

            /*  `/godot/input` for the reason `/godot/dca` is below: both
                halves publish under it - an input's name from the show, its
                meter from the interface. */
            std::string (godot) + "/input",

            /*  `/godot/network` belongs to the document half for the reason
                `/godot/audio` does: both halves publish rows under it -
                `strictSenders` is a decision and `refused` is a count - and
                whichever one minted the container would decide what `find`
                answered for it. The show's half owns it, since a show always
                has a Network element and may have no engine running. */
            std::string (godot) + "/network",

            /*  And `/godot/sync` for Network's reason (namespace draft §59): the
                rate is a decision, how late MTC was is a count. */
            std::string (godot) + "/sync",

            /*  `/godot/port` for the reason `/godot/audio` is here: both
                halves publish under it - the declared ports from the show,
                this machine's device lists from the runtime - and whichever
                one minted the container would decide what `find` answered. */
            std::string (godot) + "/port",
            std::string (godot) + "/cue",
            std::string (godot) + "/list",
            std::string (godot) + "/slot",

            /*  `/godot/dca` for the reason `/godot/port` is here: both halves
                publish under it - a DCA's name from the show, its trim from
                the fader - and whichever minted the container would decide
                what `find` answered for it. */
            std::string (godot) + "/dca",

            /*  `/godot/plugin` for the same reason: the set's rows from the
                show, and later the catalogue and the known list beside them. */
            std::string (godot) + "/plugin",

            /*  And `/godot/videoOutput` (Phase 8a): an output's name from the
                show, whether it is bound from the renderer. */
            std::string (godot) + "/videoOutput" };

        for (const auto& id : declaredDcas)
            ownedByTheDocument.push_back (std::string (godot) + "/dca/" + id);

        for (const auto& id : declaredCanvases)
            ownedByTheDocument.push_back (std::string (godot) + "/canvas/" + id);

        for (const auto& id : declaredVideoOutputs)
            ownedByTheDocument.push_back (std::string (godot) + "/videoOutput/" + id);

        for (const auto& id : declaredVideoInputs)
            ownedByTheDocument.push_back (std::string (godot) + "/videoInput/" + id);

        for (const auto& id : declaredVideoInserts)
            ownedByTheDocument.push_back (std::string (godot) + "/videoInsert/" + id);

        for (const auto& id : declaredSerials)
            ownedByTheDocument.push_back (std::string (godot) + "/serial/" + id);

        for (const auto& id : declaredPlugins)
            ownedByTheDocument.push_back (std::string (godot) + "/plugin/" + id);

        for (const auto& input : declaredInputs)
            ownedByTheDocument.push_back (std::string (godot) + "/input/" + input.id);

        for (const auto& id : declaredLists)
            ownedByTheDocument.push_back (std::string (godot) + "/list/" + id);

        for (const auto& id : declaredCues)
            ownedByTheDocument.push_back (std::string (godot) + "/cue/" + id);

        for (const auto& id : declaredSlots)
            ownedByTheDocument.push_back (std::string (godot) + "/slot/" + id);

        /*  `/godot/surface` and each surface's container, since 2026-09-25:
            the show's half publishes what a surface is, this half the page
            its rotaries show. A show with no surface publishes neither. */
        if (! declaredSurfaces.empty())
            ownedByTheDocument.push_back (std::string (godot) + "/surface");

        for (const auto& id : declaredSurfaces)
            ownedByTheDocument.push_back (std::string (godot) + "/surface/" + id);

        /*  `/godot/mount` and each device's, since O.10: the show's half
            publishes what a device is, this half what its LISTEN is doing. */
        if (! declaredMounts.empty())
            ownedByTheDocument.push_back (std::string (godot) + "/mount");

        for (const auto& id : declaredMounts)
            ownedByTheDocument.push_back (std::string (godot) + "/mount/" + id);

        /*  And each armed curve's, since O.9: its `ride` is this half's. */
        if (curveTable != nullptr)
        {
            auto any = false;

            for (const auto& id : curveTable->armedCurves())
                if (document.findById (id).isValid())
                {
                    ownedByTheDocument.push_back (std::string (godot) + "/curve/" + id);
                    any = true;
                }

            if (any)
                ownedByTheDocument.push_back (std::string (godot) + "/curve");
        }

        /*  AND EVERY CONTAINER THE SHOW'S HALF MADE, whatever the list above
            says (2026-12-01). The list was kept by hand and fell behind it:
            `/godot/canvas` and `/godot/serial` were not on it, so a canvas's
            tint or a serial port's state - this half's rows under a container
            the show's half had already made - made it a second time, and an AI
            agent reading /godot was handed both. The show's half was rebuilt
            above, in this same publish, so what it made is what it holds now.
            The list stays for the containers this half must not make even
            when the show's half has made none (`/godot/input` in a show with
            no inputs). */
        if (documentSort.valid)
            ownedByTheDocument.insert (ownedByTheDocument.end(),
                                       documentSort.containers.begin(), documentSort.containers.end());

        sortWithContainers (runtime, ownedByTheDocument, false, &runtimeSort);

        runtimeNodesSeen = runtime.size();

        auto result = std::make_shared<const TreeSnapshot> (tick, documentPart, mountPart,
                                                            std::move (runtime), mountWritten, messagePart,
                                                            watchPart);

        {
            const std::lock_guard<std::mutex> lock { publishMutex };
            published = result;
        }

        return result;
    }

    std::shared_ptr<const TreeSnapshot> ParameterTree::snapshot() const
    {
        {
            const std::lock_guard<std::mutex> lock { publishMutex };

            if (published != nullptr)
                return published;
        }

        /*  Never nullptr, so no caller has to check. An empty tree at tick -1
            is the honest description of an engine that has not ticked yet. */
        return std::make_shared<const TreeSnapshot> (
            -1, std::make_shared<const std::vector<Node>>(),
            std::make_shared<const std::vector<Node>>(), std::vector<Node> {});
    }
}

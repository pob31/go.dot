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

#include <wfg/engine/document/CanonicalXml.h>
#include <wfg/engine/document/CueParts.h>

#include <wfg/engine/osc/OscValue.h>

#include <juce_core/juce_core.h>

#include <algorithm>
#include <cstddef>
#include <map>
#include <string>
#include <vector>

namespace wfg::doc
{
    namespace
    {
        const juce::Identifier idProperty { "id" };

        /*  XML attribute escaping, and the list is deliberately longer than the
            minimum. `<` and `&` must be escaped; `"` must be inside a
            double-quoted value. `>` need not be, and the tab, newline and
            carriage return survive a parser without escaping but do not survive
            a ROUND TRIP: an XML reader normalises them to spaces in an
            attribute value, so a cue name with a tab in it would come back
            different. Escaping them is what makes the round trip exact. */
        std::string escapeAttribute (const std::string& text)
        {
            std::string out;
            out.reserve (text.size() + 8);

            /*  Iterated as char and cast once, rather than as unsigned char.
                A range-for over a std::string yields char, which is signed on
                every platform we build for, and the implicit narrowing is what
                -Wsign-conversion objects to under the strict preset - GCC
                warns, MSVC does not, so this only ever showed up on Linux CI. */
            for (const char raw : text)
            {
                const auto c = static_cast<unsigned char> (raw);

                switch (c)
                {
                    case '&':  out += "&amp;";  break;
                    case '<':  out += "&lt;";   break;
                    case '>':  out += "&gt;";   break;
                    case '"':  out += "&quot;"; break;
                    case '\t': out += "&#9;";   break;
                    case '\n': out += "&#10;";  break;
                    case '\r': out += "&#13;";  break;
                    default:   out.push_back (static_cast<char> (c)); break;
                }
            }

            return out;
        }

        /*  THE NAME OF EVERY ROW AS JUCE KEYS A PROPERTY, made once for the
            process (2026-10-11, §31.5). A juce::Identifier is interned in a pool
            under a lock, and making one for every attribute the parameter tree
            reads - every row of every cue, on every applied command - was a
            fifth of its rebuild of the show in the Debug build CI runs. A
            function-local static, so made whichever thread asks first, and
            only ever read after. A row that is not the table's is named as
            it comes. */
        juce::Identifier propertyOf (const Attribute& attribute)
        {
            static const auto names = []
            {
                std::vector<juce::Identifier> made;
                made.reserve (Schema::rowCount());

                for (std::size_t at = 0; at < Schema::rowCount(); ++at)
                    made.emplace_back (juce::String (std::string (Schema::rowAt (at).name)));

                return made;
            }();

            const auto at = attribute.row != nullptr ? Schema::rowIndex (*attribute.row) : Schema::rowCount();

            return at < names.size() ? names[at]
                                     : juce::Identifier { juce::String (std::string (attribute.name())) };
        }

        /*  The canonical text for one attribute, or nothing when it equals its
            default and can be left out.

            Omitting defaults is what keeps a diff about decisions: a cue that
            nobody disabled has no `enabled` attribute, so enabling and
            re-disabling one leaves the file exactly as it was. */
        std::optional<std::string> attributeTextImpl (const Attribute& attribute,
                                                      const juce::ValueTree& node)
        {
            const auto property = propertyOf (attribute);

            if (! node.hasProperty (property))
                return std::nullopt;

            const auto& raw = node[property];

            std::string text;

            /*  A LIST IS HELD AS ITS TEXT, and canonicalised on the way out. A
                juce::var cannot hold a run of doubles, and inventing a place to
                put one would have meant a second representation of a value that
                already has a perfectly good one: the space-separated spelling
                the file uses and XSD calls a list. So the model carries that
                string and the writer re-formats each element, which is what
                makes `1.50  0` and `1.5 0` the same document. */
            if (attribute.isList())
            {
                std::string canonical;

                if (! Schema::parseList (attribute, raw.toString().toStdString(), canonical).ok)
                    return std::nullopt;

                if (canonical == attribute.defaultText())
                    return std::nullopt;

                return canonical;
            }

            switch (attribute.type())
            {
                case ValueType::string:
                    text = raw.toString().toStdString();
                    break;

                case ValueType::integer:
                case ValueType::integer64:
                    text = std::to_string (static_cast<long long> (raw));
                    break;

                case ValueType::boolean:
                    text = static_cast<bool> (raw) ? "true" : "false";
                    break;

                case ValueType::number:
                    text = osc::formatDouble (static_cast<double> (raw));
                    break;

                case ValueType::blob:
                    return std::nullopt;
            }

            /*  No hasDefault() test, deliberately. ShowDocument::getAttribute
                returns defaultText() for an ABSENT attribute whether or not the
                table declares a default - so for a row with none, absence reads
                back as the empty string, and writing `notes=""` would produce a
                second file spelling one show. Clearing a note and never having
                written one are the same show, and canonical means they are the
                same bytes.

                Sound for every type because the only rows without a declared
                default are strings; for anything else "" is not a value the
                formatter can produce, so the comparison simply never fires. */
            if (text == attribute.defaultText())
                return std::nullopt;

            return text;
        }

        /*  ONE ELEMENT'S OPENING - `<Media id="..." file="..."` - with no
            closing of any kind, which is what `writeNode` and a fingerprint's
            units (namespace draft §58, RD.10) both need. `withMachineRows`
            false leaves out every row the table marks `machine` (RD.3, AGC):
            what this computer is plugged into, which two machines playing one
            show never share. */
        void writeOpening (const juce::ValueTree& node, bool withMachineRows, std::string& out)
        {
            const auto elementName = node.getType().toString().toStdString();
            const auto* element = Schema::instance().element (elementName);

            out += '<';
            out += elementName;

            /*  Sorted by name, with `id` first. Sorting means an edit cannot
                reorder a file; `id` first means the identity is where the eye
                lands, which matters when reading a cue list in a diff. */
            if (node.hasProperty (idProperty))
            {
                out += " id=\"";
                out += escapeAttribute (node[idProperty].toString().toStdString());
                out += '"';
            }

            if (element != nullptr)
            {
                std::map<std::string, std::string> sorted;

                for (const auto& attribute : element->attributes)
                {
                    /*  show.xml carries what someone decided and nothing else
                        (PRD §4.10). A `persist=state` attribute - a list's
                        standby is the first - is what the machine happened to be
                        doing, and it goes to state.xml, which EphemeralState
                        writes using this same function. Without this line the
                        two files would both claim the standby and a load would
                        have to pick one. */
                    if (attribute.persist() != Persist::show)
                        continue;

                    if (! withMachineRows && attribute.isMachine())
                        continue;

                    if (auto text = attributeTextImpl (attribute, node))
                        sorted.emplace (std::string (attribute.name()), std::move (*text));
                }

                for (const auto& [name, value] : sorted)
                {
                    out += ' ';
                    out += name;
                    out += "=\"";
                    out += escapeAttribute (value);
                    out += '"';
                }
            }
        }

        void writeNode (const juce::ValueTree& node, int depth, bool withMachineRows, std::string& out)
        {
            const std::string indent (static_cast<std::size_t> (depth) * 2, ' ');

            out += indent;
            writeOpening (node, withMachineRows, out);

            if (node.getNumChildren() == 0)
            {
                out += "/>\n";
                return;
            }

            out += ">\n";

            for (const auto& child : node)
                writeNode (child, depth + 1, withMachineRows, out);

            out += indent;
            out += "</";
            out += node.getType().toString().toStdString();
            out += ">\n";
        }
    }

    //==============================================================================
    std::optional<std::string> CanonicalXml::attributeText (const Attribute& attribute,
                                                            const juce::ValueTree& node)
    {
        return attributeTextImpl (attribute, node);
    }

    std::string CanonicalXml::write (const ShowDocument& document)
    {
        /*  No XML declaration. It would carry an encoding the file already is
            (UTF-8 is XML's default) and a version nothing varies, and it is one
            more line to keep byte-identical for no reader's benefit. */
        std::string out;
        out.reserve (4096);
        writeNode (document.root(), 0, true, out);
        return out;
    }

    std::string CanonicalXml::writeDecided (const juce::ValueTree& root)
    {
        /*  The same writer, the same order, the same numbers - so two machines
            whose show.xml differ only by the interface each is plugged into
            write this text byte for byte alike, and a standby, which is state,
            is in neither. Any thread, on a tree nobody else is writing. */
        std::string out;
        out.reserve (4096);
        writeNode (root, 0, false, out);
        return out;
    }

    std::string CanonicalXml::openingOf (const juce::ValueTree& node, bool withMachineRows)
    {
        std::string out;
        writeOpening (node, withMachineRows, out);
        return out;
    }

    //==============================================================================
    namespace
    {
        /*  Builds a ValueTree from parsed XML with every value TYPED by the
            schema.

            Not ValueTree::fromXml, and this is the single most important line in
            the file: that function stores every attribute as a string
            (juce_NamedValueSet.cpp), so a freshly loaded document would hold
            "12" where 12 belongs, compare equal to a typed 12, and silently
            drop the first real write to it. WFS-DIY carries exactly that defect.

            Refuses rather than guesses: an unknown element or attribute, a value
            that does not parse, a duplicate identifier - each is a problem, and
            the caller throws the whole document away. */
        struct Builder
        {
            IdRegistry& registry;
            std::vector<std::string>& problems;

            juce::ValueTree build (const juce::XmlElement& xml, const std::string& path)
            {
                const auto elementName = xml.getTagName().toStdString();
                const auto* element = Schema::instance().element (elementName);

                std::string here = path + "/" + elementName;

                if (element == nullptr)
                {
                    problems.push_back (here + ": unknown element");
                    return {};
                }

                juce::ValueTree node { xml.getTagName() };

                if (xml.hasAttribute ("id"))
                {
                    const auto id = xml.getStringAttribute ("id").toStdString();
                    here += "[" + id + "]";

                    if (! element->hasIdentity)
                    {
                        problems.push_back (here + ": <" + elementName + "> may not carry an id");
                    }
                    else if (! Id::isValid (id))
                    {
                        problems.push_back (here + ": malformed id \"" + id + "\"");
                    }
                    else if (! registry.reserve (id))
                    {
                        problems.push_back (here + ": duplicate id \"" + id + "\"");
                    }
                    else
                    {
                        node.setProperty (idProperty, juce::String (id), nullptr);
                    }
                }
                else if (element->hasIdentity)
                {
                    problems.push_back (here + ": missing id");
                }

                for (int i = 0; i < xml.getNumAttributes(); ++i)
                {
                    auto name = xml.getAttributeName (i).toStdString();

                    if (name == "id")
                        continue;

                    /*  THE MORNING'S CROSSFADE (namespace draft 55.9, AEH): the fade
                        into its section - and the fade out of the one before, which
                        the parent says once its sections are all read. */
                    if (elementName == "Section" && name == "crossfade" && ! xml.hasAttribute ("fadeIn"))
                    {
                        name = "fadeIn";
                        node.setProperty (legacyCrossfade, true, nullptr);
                    }

                    const auto* attribute = element->attribute (name);

                    if (attribute == nullptr)
                    {
                        problems.push_back (here + ": unknown attribute \"" + name + "\"");
                        continue;
                    }

                    /*  Refused rather than moved. A show.xml carrying a standby
                        was either hand-edited or written by something that did
                        not know the split, and silently relocating it would hide
                        whichever of those it was - while silently keeping it
                        would leave two files disagreeing about where GO is
                        pointed. The message says where it goes. */
                    if (attribute->persist() != Persist::show)
                    {
                        problems.push_back (here + ": \"" + name + "\" is engine state; it belongs"
                                            " in state.xml, not in show.xml");
                        continue;
                    }

                    Value value;
                    const auto text = xml.getAttributeValue (i).toStdString();

                    /*  Validated element by element and stored canonicalised,
                        so that what the model holds is already what the file
                        will say. See Schema::parseList. */
                    if (attribute->isList())
                    {
                        std::string canonical;
                        const auto list = Schema::parseList (*attribute, text, canonical);

                        if (! list.ok)
                        {
                            problems.push_back (here + ": \"" + name + "\" " + list.error);
                            continue;
                        }

                        node.setProperty (juce::Identifier (juce::String (name)),
                                          juce::var (juce::String (canonical)), nullptr);
                        continue;
                    }

                    const auto parsed = Schema::parseValue (*attribute, text, value);

                    if (! parsed.ok)
                    {
                        problems.push_back (here + ": \"" + name + "\" " + parsed.error);
                        continue;
                    }

                    switch (value.type())
                    {
                        case ValueType::string:
                            node.setProperty (juce::Identifier (juce::String (name)),
                                              juce::var (juce::String (value.getString())), nullptr);
                            break;
                        case ValueType::integer:
                        case ValueType::integer64:
                            node.setProperty (juce::Identifier (juce::String (name)),
                                              juce::var (static_cast<juce::int64> (value.getInteger())), nullptr);
                            break;
                        case ValueType::number:
                            node.setProperty (juce::Identifier (juce::String (name)),
                                              juce::var (value.getNumber()), nullptr);
                            break;
                        case ValueType::boolean:
                            node.setProperty (juce::Identifier (juce::String (name)),
                                              juce::var (value.getBoolean()), nullptr);
                            break;
                        case ValueType::blob:
                            break;
                    }
                }

                /*  REQUIRED ATTRIBUTES, and the rule that decides which are.

                    A row with a declared default is optional: absent means the
                    default, and the canonical writer omits it precisely so that
                    two files do not spell one show. A row with NO default has
                    nothing to fall back on - so if its type can tell absence
                    from emptiness, absence is a hole and not a value.

                    That last clause is the whole rule. For a string, "" IS a
                    value and an absent `notes` reads back as the empty note
                    somebody meant; those rows are optional and always have
                    been. For a number or a boolean there is no such reading:
                    the formatter cannot produce "", so an absent one was never
                    written by us and cannot be defaulted either.

                    Today that makes exactly one attribute required, `Audio`'s
                    `tracks`, which is the intent - the polyphony ceiling is a
                    decision every show has to state and no number here could be
                    right for every rig. The rule is general rather than a named
                    exception so that the next such attribute needs a table row
                    and nothing else.

                    A LIST IS A STRING FOR THIS PURPOSE, and until PR 5.16a the
                    rule said otherwise. "" is a list - the empty one, a cue
                    routed nowhere yet - and the writer has always omitted it
                    as the default it is, so the reader demanding it back was
                    the two disagreeing: `route.create` makes a Route with no
                    gains, a save wrote it without them, and the reopen refused
                    the file. Nothing had tripped over it: every test that saves
                    a Route gives it gains by hand first, and no client could
                    give it any before the write door learned lists. Neither
                    row is defaulted to an
                    IDENTITY by this (PRD §3.9b): absent is the empty matrix,
                    which routes nothing, exactly as `gains=""` always did. */
                for (const auto& attribute : element->attributes)
                {
                    if (attribute.hasDefault() || attribute.persist() != Persist::show)
                        continue;

                    if (attribute.type() == ValueType::string
                          || attribute.type() == ValueType::blob
                          || attribute.isList())
                        continue;

                    /*  A DEVICE NOBODY HAS GIVEN A PORT YET IS A DEVICE, NOT A
                        BROKEN FILE (audit 2026-12-24, A9; namespace draft §183,
                        BVE). ADD DEVICE makes one and the port is typed after;
                        a save in between was a show that did not open again,
                        and a device reached over MIDI or a serial port never
                        had a port to type. The row keeps no default, for the
                        reason its description gives - no number could be right
                        - so absent stays absent: the device sends nowhere and
                        says so (`mount/problem`), as it does in the session
                        that made it. */
                    if (elementName == "Mount" && attribute.name() == "port")
                        continue;

                    const juce::String attributeName { std::string (attribute.name()) };

                    if (! xml.hasAttribute (attributeName))
                        problems.push_back (here + ": <" + elementName + "> must carry \""
                                            + std::string (attribute.name()) + "\", which has no"
                                            " default to fall back on");
                }

                for (auto* child : xml.getChildIterator())
                {
                    if (child->isTextElement())
                    {
                        /*  Whitespace between elements is the indentation; text
                            anywhere else is content this format does not have,
                            and dropping it silently would lose whatever someone
                            typed. */
                        if (child->getText().trim().isNotEmpty())
                            problems.push_back (here + ": unexpected text content");

                        continue;
                    }

                    if (! element->mayContain (child->getTagName().toStdString()))
                        problems.push_back (here + ": <" + elementName + "> may not contain <"
                                            + child->getTagName().toStdString() + ">");

                    if (auto built = build (*child, here); built.isValid())
                        node.addChild (built, -1, nullptr);
                }

                /*  A MORNING'S CROSSFADE WAS BOTH SIDES OF ITS JOIN (AEH): the
                    section before takes it as its fade out, unless it says one. */
                juce::ValueTree previous;

                for (auto child : node)
                {
                    if (! child.hasType ("Section"))
                        continue;

                    if (child.hasProperty (legacyCrossfade))
                    {
                        child.removeProperty (legacyCrossfade, nullptr);

                        if (previous.isValid() && ! previous.hasProperty ("fadeOut"))
                            previous.setProperty ("fadeOut", child["fadeIn"], nullptr);
                    }

                    previous = child;
                }

                /*  A START OFFSET BESIDE RANGES, from a show saved before §81
                    (ATZ): the table's + made a cue's first range and left its
                    offset, which the ranges were already playing without -
                    dropped here, so the show plays as it did and opens. */
                if ((node.hasType ("Media") || node.hasType ("Video"))
                      && node.getChildWithName ("Range").isValid()
                      && osc::parseDouble (node["startOffset"].toString().toStdString()).value_or (0.0) > 0.0)
                    node.removeProperty ("startOffset", nullptr);

                /*  A CUE'S CHAIN WAS THE SHOW'S SET, IN THE SET'S ORDER (decision
                    AE), until a cue's chain became its own and sounds in the
                    order of its Fx children (namespace draft §133, stage 4).
                    A show written before is put into the order it sounded in,
                    cue by cue, once, and marked; one marked is left alone. */
                if (node.hasType ("Show"))
                    if (auto plugins = node.getChildWithName ("Audio").getChildWithName ("Plugins");
                        plugins.isValid() && plugins["chains"].toString() != "own")
                    {
                        std::vector<juce::String> set;

                        for (const auto entry : plugins)
                            if (entry.hasType ("Plugin"))
                                set.push_back (entry["id"].toString());

                        const auto placeOf = [&set] (const juce::ValueTree& fx)
                        {
                            const auto at = std::find (set.begin(), set.end(), fx["plugin"].toString());
                            return static_cast<int> (at - set.begin());
                        };

                        const auto sortChains = [&placeOf] (juce::ValueTree at, auto&& recurse) -> void
                        {
                            for (auto child : at)
                                recurse (child, recurse);

                            if (! at.hasType ("Media"))
                                return;

                            //  One at a time, each to the last place an insert before it holds: stable, and small.
                            for (;;)
                            {
                                auto moved = false;
                                auto last = -1;

                                for (int i = 0; i < at.getNumChildren(); ++i)
                                {
                                    if (! at.getChild (i).hasType ("Fx"))
                                        continue;

                                    if (last >= 0 && placeOf (at.getChild (i)) < placeOf (at.getChild (last)))
                                    {
                                        at.moveChild (i, last, nullptr);
                                        moved = true;
                                        break;
                                    }

                                    last = i;
                                }

                                if (! moved)
                                    break;
                            }
                        };

                        sortChains (node.getChildWithName ("Lists"), sortChains);
                        plugins.setProperty ("chains", "own", nullptr);
                    }

                return node;
            }

            const juce::Identifier legacyCrossfade { "wfg-legacy-crossfade" };
        };
    }

    ReadResult CanonicalXml::read (std::string_view text, ShowDocument& document)
    {
        juce::XmlDocument parser { juce::String (std::string (text)) };
        const auto xml = parser.getDocumentElement();

        if (xml == nullptr)
            return ReadResult::failed ("not valid XML: "
                                       + parser.getLastParseError().toStdString());

        if (xml->getTagName() != juce::String (std::string (Schema::rootElement)))
            return ReadResult::failed ("the root element is <" + xml->getTagName().toStdString()
                                       + ">, expected <" + std::string (Schema::rootElement) + ">");

        ReadResult result;

        /*  Into a registry of its own, so a document that turns out to be
            broken leaves the one already loaded untouched. */
        auto registry = IdRegistry::withSystemEntropy();
        Builder builder { registry, result.problems };

        auto built = builder.build (*xml, "");

        if (! result.problems.empty() || ! built.isValid())
            return result;

        document.adopt (std::move (built), std::move (registry));

        /*  A last pass over the finished tree. The builder checks each element
            as it goes; this catches what only the whole document shows -
            and it is cheap insurance against the two disagreeing. */
        result.problems = document.validate();
        result.ok = result.problems.empty();
        return result;
    }

    std::string CanonicalXml::writeFragment (const std::vector<juce::ValueTree>& nodes)
    {
        std::string out;
        out.reserve (1024);
        out += "<Fragment>\n";

        for (const auto& node : nodes)
            if (node.isValid())
                writeNode (node, 1, true, out);

        out += "</Fragment>\n";
        return out;
    }

    namespace
    {
        /*  THE PRE-PASS: new names into the XML before it is built, so the
            builder - which insists on an id and reserves it - sees the names
            the pasted cues will carry. What each element was called is kept
            beside what it is called now, in walk order, for the references. */
        void renameIdentities (juce::XmlElement& xml, IdRegistry& registry,
                               const std::vector<std::string>& supplied, std::size_t& drawn,
                               std::map<std::string, std::string>& oldToNew,
                               std::vector<std::string>& newIds, std::string& problem)
        {
            const auto* element = Schema::instance().element (xml.getTagName().toStdString());

            if (element != nullptr && element->hasIdentity)
            {
                const auto old = xml.getStringAttribute ("id").toStdString();
                std::string fresh;

                if (drawn < supplied.size())
                {
                    fresh = supplied[drawn];

                    if (! Id::isValid (fresh))
                        problem = "malformed id \"" + fresh + "\" supplied for the paste";
                }
                else if (! supplied.empty())
                {
                    problem = "the paste was handed fewer ids than the fragment has cues";
                }
                else
                {
                    /*  Drawn, then let go of: the builder reserves it again a
                        moment later, and a name reserved twice reads as a
                        duplicate. Nothing else draws in between. */
                    fresh = registry.generate();
                    registry.release (fresh);
                }

                ++drawn;
                xml.setAttribute ("id", juce::String (fresh));
                newIds.push_back (fresh);

                if (! old.empty())
                    oldToNew[old] = fresh;
            }

            for (auto* child : xml.getChildIterator())
                if (! child->isTextElement())
                    renameIdentities (*child, registry, supplied, drawn, oldToNew, newIds, problem);
        }

        /*  THE REFERENCES: an attribute the schema says refers to a cue, whose
            value was one of the copied cues' old names, now says the new one. */
        void repointReferences (juce::ValueTree node, const std::map<std::string, std::string>& oldToNew)
        {
            const auto* element = Schema::instance().element (node.getType().toString().toStdString());

            if (element != nullptr)
            {
                for (const auto& attribute : element->attributes)
                {
                    /*  WHATEVER THE ROW NAMES THAT CAME WITH THE COPY (audit
                        2026-12-26, B105): a slice as well as a cue. An
                        `advance` told to jump to the outro went on naming the
                        original's, found none, and took the next slice. */
                    if (attribute.refers().empty())
                        continue;

                    const juce::Identifier property { juce::String (std::string (attribute.name())) };

                    if (! node.hasProperty (property))
                        continue;

                    const auto found = oldToNew.find (node[property].toString().toStdString());

                    if (found != oldToNew.end())
                        node.setProperty (property, juce::String (found->second), nullptr);
                }
            }

            for (auto child : node)
                repointReferences (child, oldToNew);
        }
    }

    CanonicalXml::FragmentResult CanonicalXml::readFragment (std::string_view text, IdRegistry& registry,
                                                             const std::vector<std::string>& ids)
    {
        FragmentResult result;

        juce::XmlDocument parser { juce::String (std::string (text)) };
        auto xml = parser.getDocumentElement();

        if (xml == nullptr)
        {
            result.problem = "not a fragment: " + parser.getLastParseError().toStdString();
            return result;
        }

        if (xml->getTagName() != "Fragment")
        {
            result.problem = "not a fragment: the root is <" + xml->getTagName().toStdString() + ">";
            return result;
        }

        /*  PART OF A CUE IS NOT A CUE: its stripped copy would paste as one,
            without its file or its name (namespace draft §38). */
        if (xml->hasAttribute ("part"))
        {
            result.problem = "not a fragment of cues: it holds part of a cue";
            return result;
        }

        std::map<std::string, std::string> oldToNew;
        std::size_t drawn = 0;

        for (auto* child : xml->getChildIterator())
            if (! child->isTextElement())
                renameIdentities (*child, registry, ids, drawn, oldToNew, result.ids, result.problem);

        if (! result.problem.empty())
        {
            result.ids.clear();
            return result;
        }

        /*  Built with the document's own registry, so the new names are
            reserved as they are read - and released again if anything in the
            fragment is refused, since a paste that did not happen must leave
            the registry as it found it. */
        std::vector<std::string> problems;
        Builder builder { registry, problems };

        for (auto* child : xml->getChildIterator())
        {
            if (child->isTextElement())
                continue;

            if (auto built = builder.build (*child, ""); built.isValid())
                result.nodes.push_back (built);
        }

        if (! problems.empty())
        {
            for (const auto& id : result.ids)
                registry.release (id);

            result.problem = problems.front();
            result.nodes.clear();
            result.ids.clear();
            return result;
        }

        for (auto& node : result.nodes)
            repointReferences (node, oldToNew);

        result.ok = true;
        return result;
    }

    std::string CanonicalXml::writePartFragment (std::string_view partWords, const juce::ValueTree& cue)
    {
        std::string out;
        out.reserve (512);
        out += "<Fragment part=\"" + std::string (partWords) + "\">\n";

        if (cue.isValid())
            writeNode (cue, 1, true, out);

        out += "</Fragment>\n";
        return out;
    }

    CanonicalXml::PartFragmentResult CanonicalXml::readPartFragment (std::string_view text)
    {
        PartFragmentResult result;

        juce::XmlDocument parser { juce::String (std::string (text)) };
        const auto xml = parser.getDocumentElement();

        if (xml == nullptr || xml->getTagName() != "Fragment" || ! xml->hasAttribute ("part"))
        {
            result.problem = "not part of a cue";
            return result;
        }

        const auto words = xml->getStringAttribute ("part").toStdString();
        const auto named = parts::partsForWords (words);

        if (! named.has_value())
        {
            result.problem = "\"" + words + "\" names no parts of a cue";
            return result;
        }

        const juce::XmlElement* only = nullptr;

        for (auto* child : xml->getChildIterator())
        {
            if (child->isTextElement())
                continue;

            if (only != nullptr)
            {
                result.problem = "part of more than one cue";
                return result;
            }

            only = child;
        }

        if (only == nullptr)
        {
            result.problem = "part of no cue";
            return result;
        }

        const auto element = only->getTagName().toStdString();

        for (const auto part : *named)
        {
            if (! parts::fits (part, element))
            {
                result.problem = "<" + element + "> has no \"" + std::string (parts::wordFor (part)) + "\"";
                return result;
            }
        }

        auto registry = IdRegistry::withSystemEntropy();
        std::vector<std::string> problems;
        Builder builder { registry, problems };

        auto built = builder.build (*only, "");

        if (! problems.empty() || ! built.isValid())
        {
            result.problem = problems.empty() ? std::string ("unreadable") : problems.front();
            return result;
        }

        result.ok = true;
        result.parts = parts::wordsFor (*named);
        result.node = built;
        return result;
    }

    std::string CanonicalXml::canonicalise (std::string_view text, ReadResult& result)
    {
        ShowDocument document;
        result = read (text, document);

        if (! result.ok)
            return {};

        return write (document);
    }
}

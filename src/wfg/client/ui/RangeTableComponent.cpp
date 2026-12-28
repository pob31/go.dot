/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#include <wfg/client/ui/RangeTableComponent.h>

#include <wfg/client/ui/Look.h>
#include <wfg/engine/osc/OscValue.h>

#include <algorithm>
#include <array>
#include <cstddef>
#include <string>
#include <utility>

namespace wfg::client::ui
{
    /*  ONE RANGE, ACROSS. The order of the columns is the order the questions
        are asked about a region: what it is called, where it starts, where it
        stops, how long that makes it, and how many times it goes round. */
    struct RangeTableComponent::Row
    {
        model::RangeRow range;
        std::size_t at = 0;

        /*  THE WHOLE FILE, standing in for a range the show does not hold yet:
            no identifier, and a change to it is what makes one. */
        bool standing = false;

        juce::Label name, in, out, length, count;

        std::array<juce::Label*, 4> boxes() noexcept { return { &name, &in, &out, &count }; }

        /*  FOR EVER IS NOT A NUMBER, which is what makes a loop count unlike
            every other count in the show: nought means it never stops. A box
            on its own could not say that, so the box says how many and this
            says whether "how many" is a question at all. */
        juce::ToggleButton forever;

        /*  AND WHETHER IT BOUNCES (namespace draft §41, the author's ping-pong
            loop): out to its out-point and back, each way a pass. */
        juce::ToggleButton bounce;

        juce::TextButton copy, drop { "x" };
    };

    namespace
    {
        constexpr int loopsForever = 0;

        /*  THE COLUMNS, AT A SCALE OF ONE, in the order they are drawn. Kept
            here rather than spread through the layout so that the heading
            painted above the list and the boxes inside it cannot drift apart:
            both ask this for their rectangles. */
        struct Columns
        {
            juce::Rectangle<int> name, in, out, length, copy, forever, count, bounce, drop;
        };

        constexpr int gap = 4;
        constexpr int nameWidth = 76, timeWidth = 62, lengthWidth = 58;
        constexpr int copyWidth = 24, foreverWidth = 30, countWidth = 40, bounceWidth = 30, dropWidth = 22;

        int scaled (int base, const model::Theme& theme)
        {
            return juce::roundToInt (static_cast<float> (base) * theme.type);
        }

        Columns columnsOf (juce::Rectangle<int> row, const model::Theme& theme)
        {
            const auto take = [&row, &theme] (int base)
            {
                auto cut = row.removeFromLeft (scaled (base, theme));
                row.removeFromLeft (scaled (gap, theme));
                return cut;
            };

            Columns out;
            out.name = take (nameWidth);
            out.in = take (timeWidth);
            out.out = take (timeWidth);
            out.length = take (lengthWidth);
            out.copy = take (copyWidth);
            out.forever = take (foreverWidth);
            out.count = take (countWidth);
            out.bounce = take (bounceWidth);
            out.drop = row.removeFromLeft (scaled (dropWidth, theme));

            return out;
        }

        int totalWidth (const model::Theme& theme)
        {
            return scaled (nameWidth + timeWidth * 2 + lengthWidth + copyWidth
                             + foreverWidth + countWidth + bounceWidth + dropWidth + gap * 8,
                           theme);
        }
    }

    RangeTableComponent::RangeTableComponent (const model::Theme& themeToUse, Actions actionsToUse)
        : theme (themeToUse), actions (std::move (actionsToUse))
    {
        viewport.setViewedComponent (&content, false);
        viewport.setScrollBarsShown (true, false);
        addAndMakeVisible (viewport);

        /*  A CUE WITH NO RANGES PLAYS THE WHOLE FILE, which is a perfectly
            good thing for it to do - so this is an offer and never a
            correction. It is also the only way to make the FIRST range from
            here, and a table that could edit regions but not make one would
            send somebody back to a menu for the one gesture it exists for. */
        /*  IN THE HEAD, OVER THE COLUMN THAT REMOVES ONE (author, 2026-09-21:
            *"put the add range in the head of the table above the [X] to
            remove the ranges"*). It was a button across the foot of the panel
            and it overlapped the ruler's last figure; here it is a glyph in
            the one column that is about adding and taking away, and the
            picture gets its whole width back. */
        add.setButtonText ("+");
        add.setWantsKeyboardFocus (false);
        add.setTooltip ("Adds a range after the last one, to the end of the file");
        add.onClick = [this]
        {
            const auto wanted = model::addAt (reading.ranges, playhead, reading.fileLength, 0.05, reading.startOffset);

            switch (wanted.kind)
            {
                case model::RangeAdd::Kind::split:
                    if (actions.splitRange)
                        actions.splitRange (reading.subject.objectId, wanted.at);

                    break;

                case model::RangeAdd::Kind::create:
                    if (actions.createRange)
                        actions.createRange (reading.subject.objectId, wanted.in, wanted.out);

                    break;

                case model::RangeAdd::Kind::nothing:
                    if (actions.say)
                        actions.say (juce::String (wanted.why));

                    break;
            }
        };

        addAndMakeVisible (add);

        rest.setWantsKeyboardFocus (false);
        rest.onClick = [this]
        {
            if (reading.ranges.empty() || actions.createRange == nullptr)
                return;

            if (const auto span = model::nextRange (reading.ranges, reading.fileLength))
                actions.createRange (reading.subject.objectId, span->first, span->second);
        };

        content.addChildComponent (rest);

        applyTheme (theme);
    }

    RangeTableComponent::~RangeTableComponent() = default;

    int RangeTableComponent::wantedWidth() const
    {
        //  Plus the scrollbar, which is inside the viewport and not over the last column.
        return totalWidth (theme) + scaled (14, theme);
    }

    void RangeTableComponent::applyTheme (const model::Theme& themeToUse)
    {
        theme = themeToUse;

        viewport.setColour (juce::ScrollBar::thumbColourId, Look::colour (theme, "rule"));

        for (auto& row : rows)
        {
            for (auto* label : { &row->name, &row->in, &row->out, &row->count })
            {
                label->setFont (Look::font (theme, 12.0f));
                label->setColour (juce::Label::textColourId, Look::colour (theme, "ink"));
                label->setColour (juce::Label::backgroundColourId,
                                  Look::colour (theme, "panel-in"));
            }

            row->length.setFont (Look::font (theme, 12.0f));
            row->length.setColour (juce::Label::textColourId, Look::colour (theme, "ink-dim"));
        }

        repaint();
    }

    bool RangeTableComponent::standing() const noexcept
    {
        return reading.ranges.empty() && reading.fileLength > 0.0;
    }

    std::string RangeTableComponent::shapeOf() const
    {
        /*  THE IDENTITY OF THE LIST AND NOT ITS VALUES: a table is rebuilt when
            a range appears, goes or changes places, and merely retyped when a
            number moves. Rebuilding on a number would take the focus out of
            the box somebody is typing into, twenty-five times a second. */
        std::string out;

        for (const auto& range : reading.ranges)
            out += range.id + ";";

        //  The whole file's row comes and goes with a length to draw it over.
        return standing() ? std::string ("whole file") : out;
    }

    void RangeTableComponent::setPlayhead (double seconds)
    {
        if (juce::approximatelyEqual (playhead, seconds))
            return;

        playhead = seconds;
        sayWhatThePlusWouldDo();
    }

    /*  WHAT PRESSING IT WOULD DO, ON IT: the plus cuts where the head is, and
        where the head is changes as a cue plays - so the button says whether
        there is a cut to be made there before somebody presses it, rather than
        refusing afterwards. §4.8: the word does the telling, and the greying
        only agrees with it. */
    void RangeTableComponent::sayWhatThePlusWouldDo()
    {
        const auto wanted = model::addAt (reading.ranges, playhead, reading.fileLength, 0.05, reading.startOffset);

        add.setEnabled (wanted.kind != model::RangeAdd::Kind::nothing);

        switch (wanted.kind)
        {
            case model::RangeAdd::Kind::split:
                add.setTooltip ("Cuts this range in two at "
                                  + juce::String (model::timeText (wanted.at)));
                break;

            case model::RangeAdd::Kind::create:
                add.setTooltip ("Makes a range from " + juce::String (model::timeText (wanted.in))
                                  + " to " + juce::String (model::timeText (wanted.out)));
                break;

            case model::RangeAdd::Kind::nothing:
                add.setTooltip (juce::String (wanted.why));
                break;
        }
    }

    /*  THE REST OF THE FILE (§54): offered only when the cue has ranges and the
        furthest of their out points stops short of the end - a cue with none
        plays the whole file already, and its standing row says so. The words
        say the span, so what a press makes is read before it is made (§4.8). */
    void RangeTableComponent::sayWhatTheRestWouldDo()
    {
        const auto span = reading.ranges.empty() ? std::nullopt
                                                 : model::nextRange (reading.ranges, reading.fileLength);

        if (span.has_value())
        {
            rest.setButtonText ("+ range from " + juce::String (model::timeText (span->first))
                                  + " to the end of the file");
            rest.setTooltip ("Makes a range from the last out point, "
                               + juce::String (model::timeText (span->first)) + ", to the end of the file, "
                               + juce::String (model::timeText (span->second))
                               + " - the end of the material, reachable again");
        }

        if (rest.isVisible() != span.has_value())
        {
            rest.setVisible (span.has_value());
            layOut();
        }
    }

    void RangeTableComponent::show (const model::FootReading& readingToUse)
    {
        reading = readingToUse;

        /*  THE CHANGE MADE ON THE WHOLE FILE'S ROW, written to the range that
            change made, the first pass the tree has it - before the table is
            rebuilt around it, so the new row does not show the old value for a
            pass. Another cue picked meanwhile drops it: it was about that cue. */
        if (pending.has_value())
        {
            if (pending->cueId != reading.subject.objectId)
                pending.reset();
            else if (reading.ranges.size() == 1)
            {
                if (actions.set)
                    actions.set (model::rangeAddress (reading.ranges.front().id, pending->attribute.c_str()),
                                 pending->value);

                pending.reset();
            }

            /*  REFUSED, or a second gone with no range (audit 2026-12-26, B152):
                dropped, so the row says what the sound does, and the value is
                not put on a range made some other way later. */
            else if (reading.locked || juce::Time::getMillisecondCounter() - pending->askedAt > 1000)
                pending.reset();
        }

        const auto shape = shapeOf();

        if (shape != drawnShape || reading.subject.objectId != drawnCue)
        {
            //  A box open on the same cue's rows is open after it (second reading 2026-12-28).
            const auto open = reading.subject.objectId == drawnCue ? openBox() : std::nullopt;

            drawnShape = shape;
            drawnCue = reading.subject.objectId;
            rebuild();

            if (open.has_value())
                openAgain (*open);

            return;
        }

        refresh();
    }

    std::optional<RangeTableComponent::OpenBox> RangeTableComponent::openBox() const
    {
        for (const auto& row : rows)
        {
            const auto boxes = row->boxes();

            for (std::size_t at = 0; at < boxes.size(); ++at)
                if (const auto kept = typedBox::keep (*boxes[at]))
                    return OpenBox { row->range.id, at, *kept };
        }

        return std::nullopt;
    }

    void RangeTableComponent::openAgain (const OpenBox& open)
    {
        for (auto& row : rows)
            if (row->range.id == open.rangeId || (open.rangeId.empty() && rows.size() == 1))
            {
                typedBox::open (*row->boxes()[open.box], open.kept);
                return;
            }
    }

    void RangeTableComponent::rebuild()
    {
        rows.clear();
        content.removeAllChildren();

        /*  THE ROWS TO BUILD: the cue's ranges, or - when it has none and its
            length is known - the whole file, standing in for the first. */
        auto ranges = reading.ranges;

        if (standing())
            ranges.push_back ({ {}, {}, reading.startOffset > 0.0 && reading.startOffset < reading.fileLength
                                          ? reading.startOffset : 0.0,
                                reading.fileLength, 1, 0 });

        for (std::size_t at = 0; at < ranges.size(); ++at)
        {
            auto row = std::make_unique<Row>();
            row->range = ranges[at];
            row->at = at;
            row->standing = row->range.id.empty();

            auto* raw = row.get();

            /*  ON THE WHOLE FILE'S ROW A CHANGE IS TWO THINGS IN ORDER: the
                range over the whole file, then this change to it - held until
                the tree has the range to write it to (`show`). */
            const auto write = [this, raw] (const char* attribute, const std::string& value)
            {
                if (raw->standing)
                {
                    if (reading.locked)
                    {
                        refresh();
                        return;
                    }

                    pending = Pending { reading.subject.objectId, attribute, value, juce::Time::getMillisecondCounter() };

                    if (actions.createRange)
                        actions.createRange (reading.subject.objectId, raw->range.in, raw->range.out);

                    return;
                }

                if (actions.set)
                    actions.set (model::rangeAddress (raw->range.id, attribute), value);
            };

            //  The name, which is what the bar writes across the band as well.
            row->name.setEditable (true, true, false);
            row->name.setTooltip ("What this range is called");
            row->name.onTextChange = [raw, write]
            {
                const auto typed = raw->name.getText().toStdString();

                //  Leaving the whole file's own words as they were is not a decision.
                if (raw->standing && typed == "whole file")
                    return;

                write ("name", typed);
            };

            /*  IN AND OUT AS TIMES. A cell that will not parse is put back to
                what the document says rather than written as nought: a slip of
                the keyboard must not move a cue point, and the number is still
                there to try again from. */
            const auto time = [this, raw, write] (juce::Label* box, bool isIn)
            {
                box->setEditable (true, true, false);
                box->onTextChange = [this, raw, box, isIn, write]
                {
                    const auto typed = model::timeFrom (box->getText().toStdString());

                    if (! typed.has_value())
                    {
                        box->setText (juce::String (model::timeText (isIn ? raw->range.in
                                                                          : raw->range.out)),
                                      juce::dontSendNotification);

                        if (actions.say)
                            actions.say ("that is not a time: seconds, or minutes:seconds");

                        return;
                    }

                    write (isIn ? "in" : "out", osc::formatDouble (*typed));
                };
            };

            time (&row->in, true);
            time (&row->out, false);

            row->in.setTooltip ("Where this range starts, in seconds or minutes:seconds");
            row->out.setTooltip ("Where it stops");

            row->length.setJustificationType (juce::Justification::centredRight);
            row->length.setTooltip ("How long it is");

            /*  THE BUTTON THE AUTHOR ASKED FOR. It writes the NEXT range's
                out-point, leaving its in-point alone, so a join survives and
                pressing it down the table builds a run of equal slices - and
                on the last row it makes the next slice (namespace draft §173),
                so the run goes on to the end of the file without a + and a cut
                for each. */
            row->copy.setButtonText (juce::String::fromUTF8 ("\xe2\x86\x92"));
            row->copy.setWantsKeyboardFocus (false);
            row->copy.setTooltip ("Give the next range this same length");
            row->copy.onClick = [this, raw]
            {
                applyLengthCopy (model::copyLength (reading.ranges, raw->at, reading.fileLength));
            };

            row->forever.setButtonText (juce::String::fromUTF8 ("\xe2\x88\x9e"));
            row->forever.setWantsKeyboardFocus (false);
            row->forever.setTooltip ("Repeat for ever, until something stops it");

            row->count.setEditable (true, true, false);
            row->count.setJustificationType (juce::Justification::centredRight);
            row->count.setTooltip ("How many times it plays: 1 is once through");

            /*  THE TWO TOGETHER, in one place so that neither can say something
                the other contradicts: ticked is nought and means for ever,
                unticked is the number in the box and never less than one. */
            const auto commitLoops = [raw, write]
            {
                const auto typed = juce::jmax (1, raw->count.getText().getIntValue());
                const auto wanted = raw->forever.getToggleState() ? loopsForever : typed;

                raw->count.setVisible (! raw->forever.getToggleState());
                write ("loops", std::to_string (wanted));
            };

            row->forever.onClick = commitLoops;
            row->count.onTextChange = commitLoops;

            //  A shape and a tooltip, never a colour alone (§4.8).
            row->bounce.setButtonText (juce::String::fromUTF8 (" \xe2\x87\x84"));
            row->bounce.setWantsKeyboardFocus (false);
            row->bounce.setTooltip ("Ping-pong: out to the out-point and back to the in-point, each way a pass");
            row->bounce.onClick = [raw, write]
            {
                write ("pingPong", raw->bounce.getToggleState() ? "true" : "false");
            };

            /*  THE WHOLE FILE'S ROW SAYS WHAT IT IS on every box: it is what
                the cue plays now, and a change here is what makes it a range. */
            if (row->standing)
                for (auto* box : { &row->name, &row->in, &row->out, &row->count })
                    box->setTooltip ("The whole file, as this cue plays it now: change anything"
                                     " here and it becomes the cue's first range");

            row->drop.setWantsKeyboardFocus (false);
            row->drop.setTooltip ("Removes this range");
            row->drop.onClick = [this, raw]
            {
                if (actions.removeRange)
                    actions.removeRange (raw->range.id);
            };

            juce::Component* children[] { &row->name, &row->in, &row->out, &row->length,
                                          &row->copy, &row->forever, &row->count, &row->bounce, &row->drop };

            for (auto* child : children)
                content.addAndMakeVisible (*child);

            rows.push_back (std::move (row));
        }

        //  Taken out with the rows; the rest-of-the-file button goes back under them.
        content.addChildComponent (rest);

        applyTheme (theme);
        refresh();
        layOut();
    }

    /*  THE ARROW'S ANSWER, DONE: the next slice's out-point written, or the
        new slice made - which `range.create` makes after the last in the list,
        where the row pressed is - then the arrows on the picture and the words
        in the head (namespace draft §173). */
    void RangeTableComponent::applyLengthCopy (const model::LengthCopy& copy)
    {
        switch (copy.kind)
        {
            case model::LengthCopy::Kind::nothing:
                break;

            case model::LengthCopy::Kind::setNext:
                if (actions.set)
                    actions.set (model::rangeAddress (copy.rangeId, "out"), osc::formatDouble (copy.out));

                //  The slice joined to it goes with it (BTN): the two keep one instant.
                if (actions.set)
                    if (! copy.followingId.empty())
                        actions.set (model::rangeAddress (copy.followingId, "in"), osc::formatDouble (copy.out));

                break;

            case model::LengthCopy::Kind::create:
                if (actions.createRange)
                    actions.createRange (reading.subject.objectId, copy.in, copy.out);

                break;
        }

        if (copy.kind != model::LengthCopy::Kind::nothing && actions.measure)
            actions.measure (copy.measures);

        if (actions.say)
            actions.say (juce::String (model::lengthCopyWords (copy)));
    }

    void RangeTableComponent::refresh()
    {
        /*  THE WHOLE FILE'S ROW: its words and times, dimmed as a reading is,
            and nothing to copy to and nothing to remove - it is not there yet. */
        if (rows.size() == 1 && rows.front()->standing)
        {
            auto& row = *rows.front();
            row.range.out = reading.fileLength;

            if (! row.name.isBeingEdited())
                row.name.setText ("whole file", juce::dontSendNotification);

            if (! row.in.isBeingEdited())
                row.in.setText (juce::String (model::timeText (row.range.in)), juce::dontSendNotification);

            if (! row.out.isBeingEdited())
                row.out.setText (juce::String (model::timeText (row.range.out)), juce::dontSendNotification);

            row.length.setText (juce::String (model::timeText (row.range.length())), juce::dontSendNotification);

            /*  ONCE THROUGH - or what a hand just set on it, while the range it
                makes is on its way, so a ticked for ever does not untick itself
                for the pass before the tree has the range. */
            const auto loops = pending.has_value() && pending->attribute == "loops"
                                 ? juce::String (pending->value).getIntValue() : 1;

            row.forever.setToggleState (loops == loopsForever, juce::dontSendNotification);
            row.count.setVisible (loops != loopsForever);

            if (! row.count.isBeingEdited())
                row.count.setText (juce::String (loops == loopsForever ? 1 : loops), juce::dontSendNotification);

            row.copy.setEnabled (false);
            row.drop.setEnabled (false);
            row.drop.setTooltip ("Nothing to remove: the whole file is not a range until something on it is changed");

            for (auto* box : { &row.name, &row.in, &row.out, &row.count })
                box->setColour (juce::Label::textColourId, Look::colour (theme, "ink-dim"));

            sayWhatThePlusWouldDo();
            sayWhatTheRestWouldDo();
            return;
        }

        for (std::size_t at = 0; at < rows.size() && at < reading.ranges.size(); ++at)
        {
            auto& row = *rows[at];
            const auto& range = reading.ranges[at];

            row.range = range;
            row.at = at;

            /*  NEVER OVER A HAND THAT IS TYPING. The pass arrives twenty-five
                times a second and the half-typed number in a box is the one
                thing this table must not take back. */
            if (! row.name.isBeingEdited())
                row.name.setText (juce::String (range.name.empty()
                                                  ? "range " + std::to_string (range.index + 1)
                                                  : range.name),
                                  juce::dontSendNotification);

            if (! row.in.isBeingEdited())
                row.in.setText (juce::String (model::timeText (range.in)),
                                juce::dontSendNotification);

            if (! row.out.isBeingEdited())
                row.out.setText (juce::String (model::timeText (range.out)),
                                 juce::dontSendNotification);

            row.length.setText (juce::String (model::timeText (range.length())),
                                juce::dontSendNotification);

            const auto goesOnForEver = range.loops == loopsForever;

            row.forever.setToggleState (goesOnForEver, juce::dontSendNotification);
            row.count.setVisible (! goesOnForEver);

            if (! row.count.isBeingEdited())
                row.count.setText (juce::String (goesOnForEver ? 1 : range.loops),
                                   juce::dontSendNotification);

            row.bounce.setToggleState (range.pingPong, juce::dontSendNotification);

            //  The last range makes the next one (namespace draft §173), and says so.
            row.copy.setEnabled (true);
            row.copy.setTooltip (at + 1 < rows.size() ? "Give the next range this same length"
                                                      : "Add a range after this one, the same length - cut"
                                                        " short if the file ends first");

            /*  AND THE LAST ONE LEFT CANNOT BE REMOVED (author, 2026-09-21:
                *"there can't [be] less than one range"*). A cue that has said
                which region of its file it plays has said something, and
                taking the last one away would quietly turn it back into a cue
                that plays the whole recording - a decision, made by a cross
                that looks like a tidy-up. The way back is deliberate: drag the
                one range to cover what is wanted, or say so in the boxes. */
            row.drop.setEnabled (rows.size() > 1);
            row.drop.setTooltip (rows.size() > 1
                                   ? "Removes this range"
                                   : "A cue with ranges keeps at least one");
        }

        sayWhatThePlusWouldDo();
        sayWhatTheRestWouldDo();
    }

    juce::TextButton* RangeTableComponent::copyButton (std::size_t row) noexcept
    {
        return row < rows.size() ? &rows[row]->copy : nullptr;
    }

    void RangeTableComponent::resized()
    {
        layOut();
    }

    void RangeTableComponent::layOut()
    {
        const auto row = juce::roundToInt (theme.row * theme.type);
        auto area = getLocalBounds();

        auto head = area.removeFromTop (row);        // the column names, painted below

        viewport.setBounds (area);

        const auto inner = juce::jmax (totalWidth (theme),
                                       viewport.getWidth() - scaled (14, theme));

        //  The plus sits in the head, in the column the crosses are in.
        add.setBounds (columnsOf (head.withWidth (inner), theme).drop.reduced (1, 2));

        const auto lines = static_cast<int> (rows.size()) + (rest.isVisible() ? 1 : 0);
        content.setSize (inner, juce::jmax (row, lines * row));

        auto y = 0;

        for (auto& line : rows)
        {
            const auto columns = columnsOf (juce::Rectangle<int> (0, y, inner, row), theme);

            line->name.setBounds (columns.name.reduced (0, 1));
            line->in.setBounds (columns.in.reduced (0, 1));
            line->out.setBounds (columns.out.reduced (0, 1));
            line->length.setBounds (columns.length);
            line->copy.setBounds (columns.copy.reduced (1, 2));
            line->forever.setBounds (columns.forever);
            line->count.setBounds (columns.count.reduced (0, 1));
            line->bounce.setBounds (columns.bounce);
            line->drop.setBounds (columns.drop.reduced (1, 2));

            y += row;
        }

        //  Under the last row, across the whole of it.
        if (rest.isVisible())
        {
            const auto columns = columnsOf (juce::Rectangle<int> (0, y, inner, row), theme);
            rest.setBounds (columns.name.getUnion (columns.drop).reduced (0, 2));
        }
    }

    void RangeTableComponent::paint (juce::Graphics& g)
    {
        const auto row = juce::roundToInt (theme.row * theme.type);
        auto area = getLocalBounds();
        auto head = area.removeFromTop (row);

        /*  THE COLUMN NAMES, over the boxes they belong to. Drawn rather than
            laid out as labels so that the heading and the rows ask the same
            function for their rectangles and cannot come apart. */
        const auto inner = juce::jmax (totalWidth (theme),
                                       viewport.getWidth() - scaled (14, theme));
        const auto columns = columnsOf (juce::Rectangle<int> (0, head.getY(), inner, row), theme);

        g.setColour (Look::colour (theme, "ink-faint"));
        g.setFont (Look::font (theme, 11.0f));

        g.drawText ("range", columns.name, juce::Justification::centredLeft, false);
        g.drawText ("in", columns.in, juce::Justification::centredLeft, false);
        g.drawText ("out", columns.out, juce::Justification::centredLeft, false);
        g.drawText ("length", columns.length, juce::Justification::centredRight, false);
        g.drawText ("repeats", columns.forever.withWidth (columns.count.getRight()
                                                            - columns.forever.getX()),
                    juce::Justification::centredLeft, false);

        g.setColour (Look::colour (theme, "rule"));
        g.fillRect (head.getX(), head.getBottom() - 1, head.getWidth(), 1);

        /*  AND WHEN THERE ARE NONE, what that means rather than an empty box.
            A media cue with no ranges is not unfinished: it plays its file
            from the start offset to the end, which is what most cues do. */
        if (rows.empty())
        {
            g.setColour (Look::colour (theme, "ink-off"));
            g.setFont (Look::font (theme, 12.0f));
            g.drawFittedText ("no ranges: the whole file plays, from "
                                + juce::String (model::timeText (reading.startOffset))
                                + " - the + above makes one",
                              area.reduced (6, 4), juce::Justification::centredLeft, 2);
        }

        /*  AND UNDER THE WHOLE FILE'S ROW, that it is not a range yet - the
            dimmed words say so too, and this says what makes it one. */
        if (rows.size() == 1 && rows.front()->standing)
        {
            g.setColour (Look::colour (theme, "ink-off"));
            g.setFont (Look::font (theme, 11.5f));
            g.drawFittedText ("the whole file, as it plays now - set its repeats, or anything"
                              " else on it, and it becomes this cue's first range",
                              area.withTrimmedTop (row).reduced (6, 4), juce::Justification::topLeft, 2);
        }
    }
}

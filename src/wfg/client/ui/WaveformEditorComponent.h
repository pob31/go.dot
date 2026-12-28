/* Go.dot — Copyright (C) 2026 Pierre-Olivier Boulant
   SPDX-License-Identifier: GPL-3.0-or-later */
#pragma once

/*
    A MEDIA CUE'S FILE, drawn wide and editable: the coloured waveform, its
    ranges, and the in-points, out-points and loop slices somebody places on it.

    The author asked for this on 2026-09-21: *"coloured zoomable waveform to
    place the in and out points and slice separator for loops"*. The running
    pane has drawn a coloured bar since `b87bef7`, but it is a READOUT the
    width of a strip and spans the whole file; this is the same picture given
    room, a zoom, and handles.

    THE COLOURS ARE THE ENGINE'S and not this component's. §3.30's analysis
    gives every slice of every file a hue from its spectral centroid, a
    saturation from its flatness and a peak that is the shape; `model/Waveform`
    buckets that into one column per pixel and this draws it. There is no
    signal processing here and there must never be any - a window that decided
    for itself what a file looks like would be a second answer to a question
    the engine has already answered.

    AND THE ARITHMETIC IS THE MODEL'S. Where a window is looking (`model/View`),
    which edge the pointer is over and what dragging it writes
    (`model/Ranges`) are all pure and tested with no window. What is left here
    is hit radius, colour, and turning a gesture into the `node.set` the model
    named - which is the same division the cue list's drag already uses.
*/

#include <wfg/client/model/Foot.h>
#include <wfg/client/model/Lane.h>
#include <wfg/client/model/Ranges.h>
#include <wfg/client/model/Sections.h>
#include <wfg/client/model/Theme.h>
#include <wfg/client/model/View.h>
#include <wfg/client/model/Waveform.h>
#include <wfg/client/ui/RangeTableComponent.h>
#include <wfg/engine/audio/MediaInfo.h>
#include <wfg/engine/video/Strip.h>

#include <juce_gui_basics/juce_gui_basics.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace wfg::client::ui
{
    class WaveformEditorComponent final : public juce::Component,
                                          private juce::Timer
    {
    public:
        struct Actions
        {
            /** One `node.set` per write the drag implied. */
            std::function<void (const std::string& address, const std::string& text)> set;

            /** Several values as one edit - the two edges of a join dragged (B20). */
            std::function<void (const std::vector<std::pair<std::string, std::string>>&)> setMany;

            /** A sentence under the bar, or nothing to clear it. */
            std::function<void (const juce::String&)> say;

            /** `range.create` on this cue, over that span, from the table's `+`. */
            std::function<void (const std::string& cueId, double in, double out)> createRange;

            /** `object.delete` on one range, from the table's cross. */
            std::function<void (const std::string& rangeId)> removeRange;

            /** `range.split` at the playhead, from the table's plus. */
            std::function<void (const std::string& cueId, double at)> splitRange;

            /*  A SOUND'S EDIT (namespace draft §55): the sections row's verbs.
                A trim and a crossfade are `set` on the section's row. */
            std::function<void (const std::string& cueId, double at)> splitSection;
            std::function<void (const std::string& sectionId)> joinSection;
            std::function<void (const std::string& sectionId, int index)> moveSection;
            std::function<void (const std::string& sectionId, bool leaveGap)> removeSection;
            std::function<void (const std::string& cueId)> freezeEdit;

            /*  THE HANDLES ON THE BAR (namespace draft §55.9): an edge moved
                with its material in place, a fade's length and its curve (alone
                with Shift), a selection split at both ends or deleted. */
            std::function<void (const std::string& sectionId, bool inSide, double seconds)> edgeSection;

            /*  A SECTION SLID BY SECONDS, everything after it with it, beneath the
                one before on the way left (namespace draft §82, AUD). */
            std::function<void (const std::string& sectionId, double seconds)> slideSection;
            std::function<void (const std::string& sectionId, bool inSide, double seconds, bool alone)> fadeSection;
            std::function<void (const std::string& sectionId, bool inSide, double curve, bool alone)> curveSection;
            std::function<void (const std::string& cueId, double from, double to)> splitSpan;
            std::function<void (const std::string& cueId, double from, double to, bool ripple)> deleteSpan;
            std::function<void (const std::string& cueId)> unfreezeEdit;

            /*  THE RIGHT-CLICK MENUS (namespace draft §81): the whole of a cue
                with no ranges cut into two slices, where it starts and ends
                (a negative second leaving that side), a selection made slices,
                and a marker made and taken away. */
            std::function<void (const std::string& cueId, double at, double length)> splitWhole;
            std::function<void (const std::string& cueId, double start, double end)> spanRanges;
            std::function<void (const std::string& cueId, double from, double to, int count, double length)> sliceSpan;
            std::function<void (const std::string& cueId, double at, const std::string& name)> createMarker;
            std::function<void (const std::string& markerId)> removeMarker;

            /*  THE THREE THE TRANSPORT NEEDS. `play` fires this cue - the real
                one, through its own routing - `stop` kills the run it made,
                and `seek` moves that run to a second of its file. All three
                are named commands the surface could send too (4.11); nothing
                here is a private channel to the audio. */
            std::function<void (const std::string& cueId)> play;
            std::function<void (const std::string& runId)> stop;
            std::function<void (const std::string& runId, double seconds)> seek;

            /*  RECORDING THE LANE FROM A FADER (namespace draft §20.9): arm this
                cue's lane (empty cancels), let the fader go, start a pass from
                a second of the file, end it. */
            std::function<void (const std::string& cueId)> laneArm;
            std::function<void()> laneFree;
            std::function<void (double fromSeconds)> laneRecord;
            std::function<void()> laneStop;

            /*  A LANE'S REC from the window (namespace draft 152, BKS): `level`
                or a mix's identifier, and whether to arm it - `lane.rec`. */
            std::function<void (const std::string& laneKey, bool on)> laneRec;

            /*  THE LANE DRAWN, said to the engine (namespace draft 169, BSS):
                `lane.show`, so a flipped surface's SELECT lights follow the
                picker here as the picture follows a SELECT there. */
            std::function<void (const std::string& laneKey)> laneShow;

            /*  THE FIRST CURVE ON A MIX OR AUX THE CUE DOES NOT SEND TO YET
                (§178): `lane.write <cue> <mix> <lane>`, which makes the send
                at nought and writes its lane in one step. */
            std::function<void (const std::string& cueId, const std::string& busId, const std::string& lane)> writeLane;

            /*  CURVES COPIED AND PASTED (namespace draft §174): one curve, kept
                by the window so it outlives this editor and goes onto another
                cue's; and every curve of the cue, as the foot's `curves` part
                - copied into the part clipboard, pasted onto this cue or the
                picked ones, one step of Undo. */
            std::function<void (const model::CurveClip&)> keepCurve;
            std::function<std::optional<model::CurveClip>()> keptCurve;
            std::function<void (const std::string& part)> copyPart;
            std::function<void (const std::string& part)> pastePart;
        };

        WaveformEditorComponent (const model::Theme&, Actions);
        ~WaveformEditorComponent() override;

        void applyTheme (const model::Theme&);

        /*  WHERE THE TABLE'S COLUMN BEGINS, so the split under the window
            lines up with the split across it: the same boundary the panes
            above already draw between the inspector and the running cues, and
            the same air either side of it. Nought leaves the table asking for
            the width it wants. */
        void setRightColumn (int width, int gap);

        /** The reading for this pass, and the analyser's table the columns come from. */
        void show (const model::FootReading&, std::shared_ptr<const audio::MediaRecords>);

        /** What was typed in the ranges' table is not all written yet: a save waits for it. */
        bool stillWriting() const noexcept { return table != nullptr && table->stillWriting(); }

        /*  WHAT THE MONITOR SHOWS OF A MOVIE (namespace draft §47, AAH): the
            second an in or out point being dragged is at, and which - "in
            point", "out point", "slice" - or nothing while none is; and where
            the playhead stands. */
        std::optional<double> heldEdge() const noexcept  { return edgeHeld; }
        std::string heldEdgeWord() const;
        double playhead() const noexcept                 { return point; }

        /*  A MOVIE'S TWO SWITCHES FOR ITS CUTS (§47.10): whether they are
            marked, and whether the playhead and the edges land on them. Public
            so a test can click them, as `pickLaneAt` is. */
        juce::ToggleButton& sceneChangesButton() noexcept { return showCuts; }
        juce::ToggleButton& snapButton() noexcept         { return snapCuts; }

        /*  THE SECTIONS ROW (namespace draft §55, 55.5): which section is picked
            and where the row is, for a test; its buttons are found by their
            tooltips. Empty when the cue has no row - a memo, a still. */
        std::size_t pickedSectionIndex() const noexcept { return pickedSection; }
        juce::Rectangle<int> sectionsRow() const        { return sectionsArea(); }

        void paint (juce::Graphics&) override;
        void resized() override;

        /*  WHERE A LEVEL POINT IS DRAWN, in this component's pixels - the one
            place that says so, which the painter draws at and a test aims its
            clicks with, so the two cannot disagree about where a point is. A
            point at nought on a lane nobody has drawn is on the unity line. */
        juce::Point<float> pointPosition (const model::LanePoint&) const;

        /*  PICKS THE LANE DRAWN, as the picker's menu does: -1 for the level,
            else a send by its place in the reading's `sendLanes`. Public so a
            test can pick without a menu, which a test cannot click. */
        void pickLaneAt (int sendIndex, bool pan = false);

        /*  PICKS ONE OF THE CUE'S EQ OR DYNAMICS ROWS' LANES (namespace draft
            153), as the picker's EQ and Dynamics menus do: `eqB1Gain`. */
        void pickParam (const std::string& row);

        /** The lane drawn, by its key - `level`, a mix, `<mix>/pan`, a row: what a test reads (169, BSS). */
        std::string laneDrawn() const                { return pickedKey(); }

        /*  A LANE'S REC TOGGLE on the head row (namespace draft 152, BKS), by
            its key - `level` or a mix's identifier - or null while the faders
            are not flipped to this cue. Public so a test can click one. */
        juce::TextButton* recToggleFor (const std::string& laneKey);

        /** Whether the toggles found room on the first row, or took the row under it. */
        bool recTogglesOnHead() const;

        /** How many points of its ride the lane drawn has kept in this pass: a test's count. */
        std::size_t trailPoints() const;

        /** How many times the toggles' width has been measured: a test's count, a paint adding none (169). */
        int recTogglesMeasured() const noexcept     { return recMeasures; }

        /*  THE HEAD ROW'S LINE WHILE THE FADERS SHOW THIS CUE (namespace draft
            169): the next step, numbered, said before it is needed - empty
            when the faders are elsewhere. And whether it is the line that
            wants seeing: nothing armed. Public for a test to read. */
        juce::String laneStepWords() const;
        bool laneStepWarns() const;

        /** Where that line is drawn when not on the head row: beside the REC toggles on their own row. */
        juce::Rectangle<int> laneStepArea() const;

        /** The card the "?" opens, as text, and as the component a call-out shows. */
        static juce::String helpText();
        std::unique_ptr<juce::Component> makeHelpCard() const;

        /*  HOW LONG AFTER A CLICK THE SAME BUTTON TAKES NO OTHER (namespace
            draft 169), half a second unless a test says nought. */
        void setClickGuard (int milliseconds);

        void mouseMove (const juce::MouseEvent&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDoubleClick (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

        /*  THE KEYS ONCE THE PANEL HAS BEEN CLICKED (namespace draft §55.9,
            AEF): x splits, Backspace and Delete delete - leaving silence, or
            closing up with Shift. AND THE PLAYHEAD (§180; the author,
            2026-12-21: "it would be nice to have the keyboard left and right
            keys control the cursor in the waveform. Home key can also help
            out"): Left and Right move it by a hundredth of what is in view,
            a tenth with Shift; Home to the file's start, End to its end.
            Every other key goes on to the window. */
        bool keyPressed (const juce::KeyPress&) override;
        bool keyStateChanged (bool isKeyDown) override;

        /*  THE SELECTION OF TIME, on the edited timeline, sorted; nothing
            while there is none. Public for a test. */
        std::optional<std::pair<double, double>> selectionShown() const noexcept { return selection; }

        /** The window of the file the bar shows. Public for a test. */
        const model::View& shownView() const noexcept { return view; }

        /*  THE BAR, in this component's pixels, and where a handle of the
            section `index` is drawn - for a test to aim at, as `pointPosition`. */
        juce::Rectangle<int> barBounds() const { return barArea(); }
        juce::Point<float> gripPosition (model::Grip, std::size_t index) const;

        /*  THE WHEEL'S ONE WRITE NOW, rather than once it has been still a
            moment - what the timer does, for a test that has no message loop. */
        void settleWheel() { flushCurve(); }

        /*  THE RIGHT-CLICK MENUS (the author, 2026-10-18, namespace draft §81):
            on the playhead "Set to start; Set to end; Add marker; Add new
            slice; Split", on a selection "Set start and end; Make new slices;
            Trim; Remove", and on a marker its own two. */
        enum class MenuLine { setToStart, setToEnd, addMarker, addSlice, split,
                              setStartAndEnd, makeSlices, trim, remove,
                              renameMarker, removeMarker,

                              /*  THE SLICE UNDER THE POINTER (namespace draft
                                  §173, the author's, 2026-12-19: "Make it a
                                  right click contextual option for the slice
                                  under the mouse pointer. Add another item to
                                  make the next slice the same lenght too next
                                  slice. And add looping too"), after the
                                  playhead's lines: cut it into equal slices,
                                  the next slice the same length - or, on the
                                  last, a new one - and its repeats. */
                              cutSlice, nextSameLength, newSameLength, loopForever, pingPong, repeats,

                              /*  THE EMPTY PART AFTER THE LAST SLICE (his,
                                  the same day): a slice as long as the one
                                  before, or the rest cut into equal slices. */
                              addAsPrevious, splitRest };

        /*  WHAT A RIGHT CLICK THERE OFFERS, having first done what the click
            does: on a marker, that marker's; inside the selection, the
            selection's; anywhere else the playhead's, the playhead brought
            there first as a left click would (ATV). Public, as `pickLaneAt`,
            so a test can ask without a menu it cannot click - and `choose`
            then does what the line says. */
        std::vector<MenuLine> menuFor (juce::Point<int>);
        void choose (MenuLine);
        static juce::String wordsFor (MenuLine);

        /*  THE TWO LINES THAT ASK FIRST, with the answer typed: how many slices
            the selection makes, and what the marker is called now. */
        void makeSlices (int count);
        void renameMarker (const std::string& name);

        /*  AND THE SLICE MENU'S THREE THAT ASK (namespace draft §173): the
            slice the menu was opened on cut into `count`, its repeats, and the
            rest of the file after the last slice cut into `count`. */
        void cutSlice (int count);
        void setRepeats (int count);
        void splitRest (int count);

        /*  THE LENGTHS DRAWN FOR A MOMENT (namespace draft §173, BTI): what a
            copied length or a cut drew on the picture, shown at once and faded
            out after two seconds. Public so the table's arrow can ask, and a
            test can read what is up. */
        void showMeasures (const std::vector<model::Measure>&);
        const std::vector<model::Measure>& measuresShown() const noexcept { return measures; }

        /** The grid's lines over the bar as drawn now: a test's reading (§173, BTJ). */
        std::vector<model::GridLine> gridShown() const;

        /*  THE CURVE DRAWN, copied and pasted (namespace draft §174): what
            the picker's lines do, public so a test can do them without the
            menu. `curveKind` is what a pasted curve must match (BTQ). */
        void copyCurve();
        void pasteCurve();
        std::string curveKind() const;
        juce::String curveName() const;

        /*  WHERE A MARKER'S FLAG IS DRAWN, for a test to aim at, as
            `pointPosition`; nothing when it is out of the view. */
        std::optional<juce::Point<int>> markerFlag (const std::string& markerId) const;

    private:
        /*  WHAT IS LEFT FOR THE PICTURE once the table has its column. The bar
            and the ruler are both cut from this and never from the whole
            component, or a drag aimed at the last second of the file would
            land under the numbers. */
        juce::Rectangle<int> pictureArea() const;
        int tableWidth() const;

        juce::Rectangle<int> headArea() const;
        juce::Rectangle<int> barArea() const;

        /*  THE REC TOGGLES (namespace draft 152, BKS): one a lane while the
            faders are flipped to this cue, on the first row after its left
            block when they fit beside room for the clock and a line of words,
            else on a row of their own under it - the author's "To the right of
            the lefthand block on the first row if there's room, otherwise skip
            to the line below". */
        juce::Rectangle<int> recRowArea() const;
        int recTogglesWidth() const;

        /*  Measures it again - their words in the row's font - and says whether
            it moved. In `resized` and when a toggle's word changes; never while
            painting, which asks the width for every point it draws (169). */
        bool measureRecToggles();
        int recTogglesWide = 0;
        int recMeasures = 0;
        int leftBlockWidth() const;
        void sayRecToggles();
        juce::OwnedArray<juce::TextButton> recToggles;
        std::vector<std::string> recKeys;
        std::vector<std::string> recNames;

        /*  THE SECTIONS' TWO ROWS under the head (namespace draft §55), for a
            sound: the buttons, then the blocks drawn over the bar's own
            seconds. Nothing for a movie or a cue with a notice. */
        bool editShown() const;
        juce::Rectangle<int> buttonsArea() const;
        juce::Rectangle<int> sectionsArea() const;
        std::vector<model::SectionLayout> sectionLayout() const;
        void paintSections (juce::Graphics&, juce::Rectangle<int>);
        void sayEdit();
        void showPickedSection();
        void refuseEdit();
        void tell (const juce::String&);
        juce::Rectangle<int> rulerArea() const;

        /** Where the head is: the run's position when one is sounding, else the point. */
        double headSeconds() const;

        void moveHeadTo (int x, bool letGo, bool snap);

        /*  The same by seconds - the keys' (§180): clamped to the file, a
            sounding cue seeked to it, the view paged along when it leaves it. */
        void moveHeadToSeconds (double seconds, bool letGo);

        /*  An arrow held moves the head at the key's repeat; the cue playing
            is seeked as a drag seeks it, and once more when the key is let go. */
        bool arrowHeld = false;
        void sayWhichWayTheTransportGoes();

        double secondsAt (int x) const;
        double toleranceSeconds() const;

        const std::vector<model::Column>& columns();
        void paintHead (juce::Graphics&, juce::Rectangle<int>);
        void paintBar (juce::Graphics&, juce::Rectangle<int>);
        void paintRanges (juce::Graphics&, juce::Rectangle<int>);
        void paintLane (juce::Graphics&, juce::Rectangle<int>);
        void paintRuler (juce::Graphics&, juce::Rectangle<int>);

        /*  THE LEVEL LANE (namespace draft §20.5): the points as the hand has
            them while a gesture runs, else as the reading has them; where a
            height of the bar is on the fader's throw and back; which point is
            under the pointer; and the one write a gesture sends. */
        std::vector<model::LanePoint> lane() const;
        double heightAt (int y) const;
        float yForLevel (double levelDb) const;
        double toleranceHeight() const;
        std::size_t laneHit (juce::Point<int>) const;
        void sendLane (const std::vector<model::LanePoint>&);
        void showPicked();
        juce::Rectangle<int> pointBoxes() const;

        model::Theme theme;
        Actions actions;

        /*  THE SAME THREE NUMBERS, TYPED. Owned here rather than beside this
            in the panel because they are one subject - "the waveform, in and
            out points" - and a host that had to lay out two halves of one
            editor would be a host that knew what a waveform is. */
        std::unique_ptr<RangeTableComponent> table;

        model::FootReading reading;
        std::shared_ptr<const audio::MediaRecords> media;

        model::View view;
        std::string viewFile;   ///< which file `view` was reset for

        /*  The columns for the window as it stands, kept until the window or
            the width moves. Keyed on all three because any of them changes
            what the picture is. */
        std::vector<model::Column> bars;
        std::string barsFile;
        int barsWidth = 0;
        double barsFrom = 0.0, barsTo = 0.0;

        int columnWidth = 0, columnGap = 0;

        /*  THE POINT: where playing would start, and where the head sits when
            nothing of this cue is sounding. Placed by a press in the ruler,
            which is the strip a time ruler is for (author, 2026-09-21: *"the
            playhead can be controlled in the time ruler"*), and kept across
            passes so a chosen start survives a stop.

            `askedToPlay` is the other half of a play from somewhere other than
            the top: `cue.fire` makes a run and the run turns up on a later
            pass, so the seek is sent when it does. The same "find what it
            made" shape the importer uses, and for the same reason - the
            engine draws the identifiers, not the window. */
        double point = 0.0;
        bool askedToPlay = false;
        std::string playingRun;

        /*  ONE SEEK PER POSITION THE HAND SETTLES ON, not one per pixel: a
            drag makes a hundred events a second and each `run.seek` stops and
            re-asks a voice. The same rule `model::Scrub` states for the
            running pane's strip, kept by hand here because the gesture is a
            different one - a wide, zoomable ruler at 1:1 rather than a thin
            strip with gearing. */
        double sentSeek = -1.0;
        double sentAtMs = 0.0;

        juce::TextButton transport;

        /*  THE LANE'S REC (namespace draft §20.9), beside the transport, in the
            author's words (2026-10-05, QY): "Level autom." arms this cue's
            lane, "Touch a fader…" waits for a fader to be touched (a click
            cancels), "● Rec level" starts a pass from the playhead once one is
            taken, "■ Stop" ends it - the words say which, never the colour
            alone (§4.8) - and the ✕ lets the fader go. As wide as the longest
            of the four (`recWide`, measured in the button's own font), so no
            state is cut short. */
        juce::TextButton rec;

        /*  SINCE 2026-12-18 (namespace draft 169) "Autom." IS A SWITCH - on,
            the faders show this cue; off, they are given back - and playing
            the cue is what records, by the transport or by anything else. The
            three states above and the ✕ went with it. Beside it a "?" opens
            the steps, to record a curve and to change one (the author:
            "More guidance is needed in the steps to record and edit
            automation"). */
        juce::TextButton help;
        void showHelp();

        /*  THE CURVE DRAWN FOLLOWS WHAT A PASS WROTE (namespace draft 169):
            given the keys of the lanes written, nothing when the one on the
            picture is among them, else the first of them is picked. */
        void showWritten (const std::vector<std::string>& keys);

        /*  THE LANE LOOKED AT, BOTH WAYS (namespace draft 169, BSS; the author,
            2026-12-19: "Could they be used to switch the display of the
            automation curve in the foot panel?"). `pickKey` draws the lane a
            key names - a flipped strip's SELECT said it, by way of the tree -
            and says whether there was one to draw; `tellShown` says the lane
            the picker here chose, so the SELECT lights follow. `shownSeen` is
            what the tree last said, so a SELECT is acted on once and the
            window's own pick is not undone by the tree's older word;
            `followingShown` is up while a SELECT's pick is made, so it is not
            said back. */
        bool pickKey (const std::string& key);
        void tellShown();
        std::string shownSeen;
        bool followingShown = false;

        /*  A PRESS THAT CANNOT UNDO THE ONE BEFORE IT (namespace draft 169):
            when each of the two buttons last took a click, `clickGuardMs`
            apart at least; and when the transport last started the cue, held
            until it sounds (`startHeld`). Milliseconds of the system's
            counter, nought for never. */
        mutable juce::uint32 transportClickedAt = 0;
        mutable juce::uint32 recClickedAt = 0;
        juce::uint32 startAskedAt = 0;
        juce::uint32 clickGuardMs = 500;
        static juce::uint32 nowMs();
        bool clickCounts (juce::uint32& lastAt) const;
        bool startHeld() const;

        void sayWhatRecDoes();
        bool laneIsMine() const;
        std::string pickedKey() const;
        std::optional<double> drawnRide() const;
        int recWidth() const;
        void measureRec();
        int recWide = 0;

        /*  WHERE THE VIEW GOES WHILE A PASS RECORDS, AND AFTER (namespace draft
            §30.4): it follows the playhead no wider than `followSeconds` (RG),
            and when the pass has ended it frames what was written and says
            so. `passSeen` is the tick of the last pass's end this editor has
            already said, so a pass is said once, and one that ended before the
            editor opened is not said at all. */
        static constexpr double followSeconds = 60.0;
        std::int64_t passSeen = -1;
        bool passSeenSet = false;

        /*  WHICH LANE IS DRAWN (namespace draft §28, QB): the level's, or one
            send's, picked from the button after Rec - *Level*, then each send
            by its mix's name. One lane at a time, so two curves never share an
            axis with two meanings. `pickedSend` is the mix's or the aux's
            identifier (§178: a lane may have no send yet), empty for the
            level; it goes back to the level when the cue or the mix goes. Rec records the level only (§28.5). */
        juce::TextButton lanePick;
        std::string pickedSend;
        void pickLane();
        void sayWhichLane();
        int pickWidth() const;
        bool sendPicked() const { return ! pickedSend.empty(); }

        /*  AND WHETHER IT IS THAT SEND'S PAN LANE (namespace draft 152, BKZ),
            drawn on its own axis: a lean within -1..1, the right at the top. */
        bool pickedPan = false;
        model::LaneAxis axis() const;
        const model::SendLaneReading* pickedSendReading() const;

        /*  OR AN EQ'S OR DYNAMICS' ROW (153): its row, empty for none; when one
            is picked no send is. */
        std::string pickedParam;
        const model::ParamLaneReading* pickedParamReading() const;

        /** The points of the lane picked, as the reading has them. */
        const std::vector<model::LanePoint>& shownLane() const;

        /** Where that lane is written. */
        std::string shownLaneAddress() const;

        /*  THE RIDE AS IT IS HEARD, drawn over the lane while a pass records -
            the file's second and the fader's level, a point a pass - until the
            pass ends and the lane it wrote comes back in the reading. */
        /*  One a lane, by key, kept for the whole pass whichever lane is drawn
            (2026-12-19): a lane picked halfway shows its ride from the start. */
        std::map<std::string, std::vector<model::LanePoint>> trails;
        std::optional<double> rideOf (const std::string& key) const;
        std::vector<std::string> laneKeys() const;
        void paintTrail (juce::Graphics&, juce::Rectangle<int>);

        model::Hit hover;
        model::Hit grabbed;
        std::optional<double> edgeHeld;

        /*  THE WHOLE FILE ON THE BAR (the author, 2026-11-20: "I first have to
            add a single complete range and then start editing the in and out
            points. Could we make this range by default"). A cue with no ranges
            is drawn with the range it plays - the start offset to the end of
            the file - whose two edges can be dragged as any range's, the
            table's standing row on the bar (RangeTableComponent's `Pending`).
            The show does not hold it, so a drag is drawn here (`standingHeld`)
            and made on release: one `range.create` over the span the hand left,
            one step of Undo. Drawn until the tree has the range, another cue is
            picked, or a second of passes says the make was refused. */
        std::optional<std::pair<double, double>> standingHeld;
        std::string standingCue;
        bool standingSent = false;
        int standingPasses = 0;

        /** The ranges the bar draws and grabs: the cue's, or the whole file standing in. */
        std::vector<model::RangeRow> rangesShown() const;

        /*  A MOVIE'S STRIP (namespace draft §47, AAI): its cuts and small
            pictures from the analyser's table, each picture made an image the
            first time it is drawn and kept while the strip is the same. */
        std::shared_ptr<const video::strip::MovieStrip> strip;
        std::map<std::size_t, juce::Image> stripImages;
        void paintStrip (juce::Graphics&, juce::Rectangle<int> pictures);
        void paintCuts (juce::Graphics&, juce::Rectangle<int> bar);

        /*  THE CUTS AS THE BAR SHOWS THEM (namespace draft §55.5): the file's
            own, or each laid where the section holding it now is while an
            edit is open - what the marks are drawn from and the snap reads. */
        std::vector<video::strip::Cut> cutsShown() const;

        /*  ITS CUTS SHOWN, AND SNAPPED TO (the author, 2026-10-10: "a toggle
            to show the scene changes and another toggle to snap the cursor to
            the scene changes markers"). Two ticks at the right of the head
            row, a movie's only, both on at first and kept from cue to cue
            while the window is open: a way of looking at the panel, like its
            zoom, and nothing the show holds. Nothing snaps to a mark that is
            not drawn, so the second waits on the first. */
        juce::ToggleButton showCuts { "Scene changes" };
        juce::ToggleButton snapCuts { "Snap to scene changes" };
        void sayCuts();
        int cutsWidth() const;
        bool cutsSnap() const;

        /*  THE LANE AS THE HAND HAS IT. A drag moves a copy and sends the
            whole list ONCE, on release (the fade editor's rule: a write per
            mouse move would be a hundred undo steps a second), and the copy
            is drawn until the reading says the same - so the point does not
            jump back to where it was for the few passes the write takes to
            come round. It lets go the moment the reading MOVES - to what was
            sent, or to somebody else's edit, which is newer than the hand's -
            and `sentPasses` gives up on a write a refusal means never comes. */
        std::optional<std::vector<model::LanePoint>> held;
        std::string laneBeforeSend;
        int sentPasses = 0;

        static constexpr std::size_t noPoint = static_cast<std::size_t> (-1);

        /*  THE SECTIONS ROW (namespace draft §55): its buttons and the picked
            section's trim box; the picked section; a block being dragged into
            a new place, and a join handle held - its crossfade as the hand has
            it, written once on release. The columns are keyed on the edit too,
            since the bar draws the edited timeline. */
        static constexpr std::size_t noSection = static_cast<std::size_t> (-1);
        juce::TextButton splitButton, removeButton, joinButton, freezeButton;
        juce::Label trimBox;
        std::string sectionsCue;
        std::size_t pickedSection = noSection;
        std::size_t draggedSection = noSection;
        bool sectionMoved = false;
        int pressX = 0, dragX = 0;
        std::string barsEdit;

        /*  THE HANDLES ON THE BAR (namespace draft §55.9): the grip the
            pointer is over, the one held and the edit as its drag would
            leave it - drawn until the one write on release; the selection
            being dragged out in the top half; a curve being turned by the
            wheel, written once the wheel has been still a moment. */
        model::GripHit gripHover;
        model::GripHit gripHeld;
        std::vector<model::SectionRow> gripPreview;
        bool gripMoved = false;
        bool gripAlone = false;
        double gripValue = 0.0;
        std::optional<std::pair<double, double>> selection;
        bool selecting = false;
        bool selectingFromRow = false;      ///< begun on the row above, where a click picks and moves no playhead
        double selectFrom = 0.0;
        int selectPressX = 0;
        bool lowerPress = false;

        /*  A SECTION SLID FROM THE LOWER HALF (§55.13, §82): which, where it
            began, the second the hand pressed at, the seconds it is slid by -
            everything after it with it - and the edit so, drawn, waveform and
            all, until the one write on release. With Ctrl/⌘ (§82, AUE),
            `slideSlot` is the place in the order it would take, else -1. */
        std::size_t slidSection = static_cast<std::size_t> (-1);
        double slideFrom = 0.0, slidePress = 0.0, slideValue = 0.0;
        bool slideMoved = false;
        int slideSlot = -1;
        std::vector<model::SectionRow> slidePreview;
        std::optional<std::pair<std::size_t, bool>> curveTarget;
        double curveHeld = 0.0;
        bool curveAlone = false;
        std::vector<model::SectionRow> curvePreview;
        void timerCallback() override;
        void flushCurve();
        void writeCurve();         ///< the bent curve sent, if it moved; nothing drawn
        const std::vector<model::SectionRow>& sectionsShown() const;
        void paintGrips (juce::Graphics&, juce::Rectangle<int> bar);
        void splitHere();
        double sourceLength() const;

        /*  THE MENUS AND THE MARKERS (namespace draft §81): a right press, which
            pans when it drags and opens a menu when it does not; the marker a
            menu is about; the section Trim cut out, picked once its cut comes
            back; a marker held by its flag, where the hand has it, written
            once on release; a press that took the selection (Shift) and leaves
            its release nothing to do. */
        bool rightPress = false;
        int rightPressX = 0;
        std::string menuMarker;
        std::optional<double> pickWhenCut;
        int pickWaited = 0;
        std::string markerHeld, markerHover;
        double markerValue = 0.0;
        bool markerMoved = false;
        bool pressTookSelection = false;

        /*  A MARKER MOVED, drawn where it was put until the reading says the
            same, or a second of passes says the write was refused. */
        std::string markerSent;
        double markerSentAt = 0.0;
        int markerSentPasses = 0;

        juce::Rectangle<int> flagBand() const;
        std::string markerUnder (juce::Point<int>) const;
        std::vector<double> markerSeconds() const;
        std::vector<double> marksNow() const;
        bool selectIntervalAt (int x, bool extend);
        void paintMarkers (juce::Graphics&, juce::Rectangle<int> bar);
        void openMenuAt (juce::Point<int>);
        void askSliceCount();
        void askMarkerName();
        void addSliceHere();
        bool rangesRefused();

        /*  THE SLICE A MENU IS ABOUT (namespace draft §173): its place in the
            reading's ranges, or the whole file's standing row when the cue has
            none - and whether the click was in the empty part after the last. */
        std::optional<std::size_t> menuSlice;
        bool menuStanding = false;
        bool menuRest = false;
        std::optional<model::RangeRow> sliceForMenu() const;
        void askCount (const juce::String& title, const juce::String& words, const juce::String& first,
                       std::function<void (WaveformEditorComponent&, int)> then);
        void applyLengthCopy (const model::LengthCopy&);

        /*  THE ARROWS (§173, BTI): the spans, when they went up, and the beat
            that fades them. Their own timer, the component's being the wheel's. */
        std::vector<model::Measure> measures;
        double measuresSince = 0.0;
        void fadeMeasures();
        juce::TimedCallback measureFade { [this] { fadeMeasures(); } };
        float measureAlpha() const;
        void paintMeasures (juce::Graphics&, juce::Rectangle<int> bar);
        void paintGrid (juce::Graphics&, juce::Rectangle<int> bar);

        std::size_t grabbedPoint = noPoint;
        std::size_t hoverPoint = noPoint;
        std::size_t pickedPoint = noPoint;   ///< whose numbers the head row's boxes show
        bool pointMoved = false;

        /*  THE PICKED POINT'S TWO NUMBERS, typed (PRD §3.10: "breakpoint lists
            with numeric entry, not only draggable pixels"): where it is in the
            file, and the offset it asks for there. */
        juce::Label pointAt;
        juce::Label pointLevel;
        bool panning = false;
        bool onRuler = false;    ///< the press started in the time ruler, so it moves the head
        int panFrom = 0;
    };
}

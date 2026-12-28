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

#include <wfg/client/model/Transport.h>

#include <wfg/client/model/Inspector.h>
#include <wfg/client/model/ListTabs.h>
#include <wfg/client/model/Surfaces.h>

#include <wfg/engine/clock/TickClock.h>
#include <wfg/engine/tree/TreeSnapshot.h>

#include <algorithm>
#include <charconv>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <tuple>

namespace wfg::client::model
{
    namespace
    {
        /*  THE DASH IS "THE ENGINE HAS NOT SAID", and it is the same dash the
            page draws, for the same reason: a reading nobody has published yet
            is not a zero and not a no. */
        constexpr const char* unsaid = "—";

        /*  A TICK AS THE ENGINE WRITES IT, digits and nothing else; -1 for
            anything that is not one. One reading for the three sentences that
            compare ticks - the refusal, the moved clock, Doh!'s window and its
            report (D4's review hoisted it out of three copies). */
        std::int64_t tickOf (std::string_view digits)
        {
            std::int64_t value = -1;
            const auto* end = digits.data() + digits.size();
            return std::from_chars (digits.data(), end, value).ptr == end ? value : -1;
        }

        /*  `join`, which put a middle dot between two half-sentences, went with
            the last line that had two halves to put together: the transport
            lost its saved/unsaved line and its audio word on 2026-09-18, and
            what is left says one thing each. Kept out rather than kept unused -
            GCC's -Werror=unused-function is right that a helper nothing calls
            is a claim about a shape the file no longer has. */
    }

    std::string TransportReading::standbyLine() const
    {
        if (standbyId.empty())
            return "no standby";

        if (standbyKind.empty())
            return standbyName + resumeWords();

        return standbyName + "  " + standbyKind + resumeWords();
    }

    bool TransportReading::dohClickable() const
    {
        return dohLook().phase != DohPhase::over || words (dohForget).size() == 2;
    }

    std::string TransportReading::resumeWords() const
    {
        /*  ONLY WHEN IT IS THE STANDBY THE NEXT GO CARRIES ON (Doh! D2): the
            second it carries on from, as minutes and seconds, whole. */
        const auto parts = words (resume);

        if (parts.empty() || standbyId.empty() || parts[0] != standbyId)
            return {};

        if (parts.size() < 2)
            return "  resumes";

        const auto seconds = osc::parseDouble (std::string (parts[1])).value_or (-1.0);

        if (! (seconds >= 0.0))
            return "  resumes";

        const auto whole = static_cast<long long> (std::floor (seconds));
        const auto ss = whole % 60;

        return "  resumes at " + std::to_string (whole / 60) + ":" + (ss < 10 ? "0" : "") + std::to_string (ss);
    }

    namespace
    {
        /*  ONE HALF OF THE OLD UNDO LINE, now a tooltip apiece. `—` for a
            client the engine has not answered yet, the plain refusal when
            there is nothing, and otherwise the engine's own name for what
            would be taken back. */
        std::string tipFor (Flag can, const std::string& name,
                            const char* verb, const char* nothing)
        {
            if (can == Flag::unsaid)    return std::string (verb) + ": " + unsaid;
            if (can == Flag::no)        return std::string (nothing);

            return std::string (verb) + " " + (name.empty() ? "the last edit" : name);
        }
    }

    std::string TransportReading::undoTip() const
    {
        return tipFor (canUndo, undoName, "undo", "nothing to undo");
    }

    std::string TransportReading::redoTip() const
    {
        return tipFor (canRedo, redoName, "redo", "nothing to redo");
    }

    std::size_t countWarnings (std::string_view all)
    {
        if (all.empty())
            return 0;

        /*  ONE PER LINE, so the count is the lines - and a trailing newline
            does not invent a last empty warning. */
        auto lines = std::size_t { 1 };

        for (std::size_t at = 0; at < all.size(); ++at)
            if (all[at] == '\n' && at + 1 < all.size())
                ++lines;

        return lines;
    }

    std::string firstWarning (std::string_view all)
    {
        const auto end = all.find ('\n');
        const auto first = all.substr (0, end == std::string_view::npos ? all.size() : end);

        /*  CLIPPED HERE, not by whatever draws it. One warning of a quarter of
            a megabyte is as able to hang a text layout as eighteen hundred
            short ones, and the place that knows this is a foot-of-window
            summary is here. */
        constexpr std::size_t longest = 160;

        if (first.size() > longest)
            return std::string (first.substr (0, longest)) + "…";

        return std::string (first);
    }

    std::string TransportReading::warningLine() const
    {
        if (warningCount == 0)
            return {};

        const auto count = std::to_string (warningCount)
                         + (warningCount == 1 ? " warning" : " warnings");

        return warningFirst.empty() ? count : count + " · " + warningFirst;
    }

    std::string TransportReading::errorLine() const
    {
        if (status == "noClock")
            return "Audio disconnected - cues paused; waiting for the interface and clock.";

        /*  THE SHOW HELD (PRD §3.34), said for as long as it is - and a press
            it refused said as that, since the pause is its whole reason. */
        if (showPaused())
        {
            const auto said = words (lastError);

            if (said.size() == 5 && said[3] == "paused")
                return (said[4] == "go" ? std::string ("GO") : said[4])
                       + " ignored: the show is paused - press Play (F8) to go on";

            return "Paused - press Play (F8) to go on";
        }

        /*  tick, sequence, origin, reason, command - and the command may carry
            no spaces, so five fields is exactly what a well-formed record has.
            What follows the fifth is where a refusal happened when the reason
            cannot say: the address a `node.setMany` was refused at (namespace
            draft §30.11) - the rest of the line, since an address a client
            sent may hold a space. Anything else is shown as it came. */
        const auto fields = words (lastError);

        /*  THE CLOCK MOVED AND THE SHOW FOLLOWED IT (PRD §6.2, 2026-09-28):
            said until something is refused after it, because the cues it
            stopped are the first thing anybody at the desk will ask about -
            and a refusal from before it is older news. */
        if (! rateMoved.empty()
              && (lastError.empty() || (fields.size() >= 5 && tickOf (fields[0]) <= tickOf (rateMovedTick))))
            return rateMoved;

        if (lastError.empty())
            return {};

        /*  SEVERAL VALUES AS ONE EDIT, refused at one of them (§30.11): which
            one is the news, since none of the others was written either. */
        if (fields.size() >= 6 && fields[4] == "node.setMany")
        {
            //  Past the fifth word and the space after it, whatever the address holds.
            std::size_t at = 0;

            for (int word = 0; word < 5; ++word)
            {
                at = lastError.find_first_not_of (' ', at);
                at = lastError.find (' ', at);
            }

            const auto where = lastError.substr (lastError.find_first_not_of (' ', at));
            return "node.setMany refused: " + fields[3] + " at " + where + " - none of its values was written";
        }

        /*  AN UNDO OR A REDO THAT DID NOTHING, AND WHY (namespace draft §207, BZS):
            its sentence is the engine's, and the record before it is no news. */
        if (fields.size() >= 6 && fields[3] == "changed-since" && (fields[4] == "undo" || fields[4] == "redo"))
        {
            std::size_t at = 0;

            for (int word = 0; word < 5; ++word)
            {
                at = lastError.find_first_not_of (' ', at);
                at = lastError.find (' ', at);
            }

            return (fields[4] == "undo" ? "Undo did nothing: " : "Redo did nothing: ")
                     + lastError.substr (lastError.find_first_not_of (' ', at));
        }

        if (fields.size() != 5)
            return lastError;

        /*  A BOUNCED GO IN WORDS (2026-09-28): the refusal the operator is
            likeliest to meet mid-show, and "go refused: too-soon" makes them
            read a code to learn that the press was eaten on purpose. */
        if (fields[4] == "go" && fields[3] == "too-soon")
            return "GO ignored: too soon after the last one (Show settings > Playback)";

        /*  IN SHOW MODE, A CUE WHOSE PLUGINS ARE STILL COMING UP (namespace
            draft 133, stage 5, BGI): the GO, or a fire of the cue by a hand.
            Said in words for too-soon's reason - and that pressing again is
            what there is to do. */
        if (fields[3] == "plugins-loading")
            return fields[4] == "go" ? "GO ignored: the standby's plugins are still loading - press again in a moment"
                                     : "Not fired: that cue's plugins are still loading - press again in a moment";

        /*  A NINTH INSERT (stage 4): a cue has eight places and no more. */
        if (fields[3] == "chain-full")
            return "Not added: a cue takes eight plugins at most";

        /*  A PATCH OR A SCRIPT THAT COULD NOT BE OPENED (audit 2026-12-26, B87),
            said a moment after the press by the thread that tried. */
        if (fields[4] == "editor.notOpened")
        {
            if (fields[3] == "pd-missing")
                return "Not opened: neither plugdata nor Pure Data is on this computer";
            if (fields[3] == "help-missing")
                return "Not opened: Go.dot's help patch is not beside it";
            if (fields[3] == "editor-missing")
                return "Not opened: no program on this computer edits that script";

            return "Not opened: its file could not be written, or the editor would not start";
        }

        /*  A FEEDBACK LOOP (namespace draft §176, BUE): a send, a surface's
            turn or a fade that would make an aux hear itself, or hear itself
            louder. Words mine, owed the author's. */
        if (fields[3] == "feedback-loop")
            return "Refused: that would make an aux hear itself (a feedback loop) - such a send can only be"
                   " lowered, switched off or taken away";

        /*  DOH!'S REFUSALS IN WORDS (PRD §3.32, 2026-10-01), each naming
            what to do about it: the window and the debounce are Playback
            settings, and "trigger-after-go" is the author's own sentence. A
            window of nought is Doh! switched off, which is not "too late". */
        if (fields[4] == "go.doh")
        {
            if (fields[3] == "too-late")
                return dohWindowSeconds() > 0.0
                         ? "Doh! ignored: the last GO is too long ago to take back (Show settings > Playback)"
                         : "Doh! is off (Show settings > Playback)";

            if (fields[3] == "nothing-to-take-back")
                return "Doh! ignored: there is no GO it can take back";

            if (fields[3] == "trigger-after-go")
                return "Doh! ignored: a trigger fired after the last GO";

            if (fields[3] == "too-soon")
                return "Doh! ignored: pressed again too soon (Show settings > Playback)";
        }

        /*  SHIFT+F'S REFUSALS IN WORDS (namespace draft §63, ALO): nothing to
            flag yet, or the cue the last GO fired gone since. */
        if (fields[4] == "go.flag")
        {
            if (fields[3] == "nothing-to-flag")
                return "Nothing flagged: no GO has fired a cue yet";

            if (fields[3] == "unknown-id")
                return "Nothing flagged: the cue the last GO fired has been deleted";
        }

        /*  THE LEVEL LANE'S REFUSALS IN WORDS (namespace draft §30.4): a pass
            that does not start writes nothing, and that is said rather than
            left to a code - under the recorder's own name, the button's (QY),
            and with what to do about it where there is something. */
        /*  THE ENGINE'S OWN JOIN, REFUSED, IS NOTHING ANYBODY ASKED FOR (namespace
            draft 169): the flipped cue played, the Runner asked for its pass,
            and by the time the command was read the run had gone or a hand's
            own pass had begun. Nothing was lost and nothing is said. */
        if (fields[4] == "lane.join")
            return {};

        /*  AND SO IS A LANE TO LOOK AT THAT IS NOT THERE (169, BSS): the SELECT
            of a mix this cue sends nothing to has no curve to draw, and the
            picture staying where it was says so. */
        if (fields[4] == "lane.show")
            return {};

        if (fields[4] == "lane.record" || fields[4] == "lane.arm" || fields[4] == "lane.free"
              || fields[4] == "lane.rec")
        {
            const std::string name = laneRecorderName;

            if (fields[3] == "not-flipped")
                return name + " not recorded: the faders show no cue - press " + name + " first";

            if (fields[3] == "busy")
                return name + ": a pass is running - stop it first";

            if (fields[3] == "locked")
                return name + " not " + (fields[4] == "lane.record" ? "recorded" : "armed") + ": the show is locked";

            if (fields[4] == "lane.arm" && fields[3] == "bad-value")
                return name + " records an audio cue's level and sends only";

            if (fields[4] == "lane.record" && (fields[3] == "bad-value" || fields[3] == "unknown-id"))
                return name + " not recorded: its cue cannot be played";
        }

        return fields[4] + " refused: " + fields[3];
    }

    double TransportReading::dohWindowSeconds() const
    {
        /*  The schema's ten seconds when the show has not said. */
        return std::max (0.0, osc::parseDouble (dohWindow).value_or (10.0));
    }

    DohLook TransportReading::dohLook() const
    {
        /*  "<list> <cue> <tick>", or nothing to take back - and a cue the list
            can name, or the engine would refuse it at the pointer's door. */
        const auto parts = words (doh);

        if (parts.size() != 3 || dohCue.empty())
            return {};

        const auto now = tickOf (tick);
        const auto at = tickOf (parts[2]);

        /*  ON THE ENGINE'S CLOCK (TickClock::rateHz), never this window's:
            the engine's own test - inside while fewer ticks have passed than
            the window holds - so the button goes idle on the tick a press
            would start being refused. */
        constexpr auto ticksPerSecond = static_cast<std::int64_t> (TickClock::rateHz);
        const auto window = static_cast<std::int64_t> (std::llround (dohWindowSeconds() * static_cast<double> (ticksPerSecond)));

        if (now < 0 || at < 0 || now < at || now - at >= window)
            return {};

        const auto left = window - (now - at);

        /*  THE FADE: the window's last two seconds, or its second half when it
            is shorter than four, so a short window is not all fade. It ends on
            the window's last tick inside, one step from the idle look, and the
            next tick is over: an animation at the window's own pace - one step
            a reading - and never a jump. */
        const auto fade = std::max<std::int64_t> (1, std::min<std::int64_t> (2 * ticksPerSecond, window / 2));

        DohLook look;
        look.phase = left < fade ? DohPhase::fading : DohPhase::open;
        look.strength = left < fade ? static_cast<double> (left) / static_cast<double> (fade) : 1.0;
        look.secondsLeft = static_cast<int> ((left + ticksPerSecond - 1) / ticksPerSecond);
        return look;
    }

    std::string TransportReading::dohCaption() const
    {
        return dohLook().phase == DohPhase::over ? std::string ("Doh!") : "Doh! " + dohCue;
    }

    std::string TransportReading::dohTip() const
    {
        const std::string what = "F9: Doh! - takes back the last GO: the standby goes back, and what it "
                                 "started comes down, no footers.";

        const auto look = dohLook();

        /*  AND WHEN THE LAST DOH PAUSED A CUE THE NEXT GO CARRIES ON (D2): a
            second press forgets that, and the next GO starts it from its top -
            said only where the engine says a press would act on it (MY), and
            naming the cue it would act on, whichever list has the focus. */
        if (look.phase == DohPhase::over && words (dohForget).size() == 2)
            return what + " The next GO carries " + (dohForgetCue.empty() ? std::string ("the paused cue") : dohForgetCue)
                        + " on from where it was; press again to start it from the top instead.";

        if (look.phase == DohPhase::over)
            return what + " Nothing to take back now: no GO inside the show's Doh! window "
                          "(Show settings > Playback).";

        return what + " The GO on " + dohCue + ": " + std::to_string (look.secondsLeft)
                    + " s left (Show settings > Playback).";
    }

    std::string TransportReading::dohNotice() const
    {
        /*  "<list> <tick> <sentence>", the sentence the rest of the line: the
            engine joins its items with "; " (NK), and a cue's name may hold a
            space, so it is not split into words. */
        const auto first = dohReport.find (' ');
        const auto second = first == std::string::npos ? std::string::npos : dohReport.find (' ', first + 1);

        if (second == std::string::npos || second + 1 >= dohReport.size())
            return {};

        const auto list = dohReport.substr (0, first);
        const auto sentence = dohReport.substr (second + 1);

        /*  A REFUSAL NEWER THAN THE REPORT TAKES THE LINE (the design's D4): the
            operator pressed something since, and what it said is the news now. */
        if (const auto fields = words (lastError); fields.size() >= 5)
            if (const auto reportedAt = tickOf (std::string_view (dohReport).substr (first + 1, second - first - 1));
                reportedAt >= 0 && tickOf (fields[0]) > reportedAt)
                return {};

        /*  THE SENTENCE AS THE ENGINE COMPOSED IT, whole: what was left to an
            operator comes first there (D4's review, OL), and a cue's name may
            hold the "; " its items are joined by, so it is never cut up here.

            WHATEVER LIST HAS THE FOCUS (red team C, minor 4): the Doh acts on
            the list of the last GO, so a report on another list opens with that
            list's name. */
        if (list == listId)
            return "Doh!: " + sentence;

        return "Doh! on " + (dohReportList.empty() ? std::string ("another list") : dohReportList) + ": " + sentence;
    }

    std::string TransportReading::lockLine() const
    {
        /*  `unsaid` gets no word at all, because "the engine has not told us
            whether the show is locked" belongs beside the lock's own button,
            which says so by being disabled. */
        return locked == Flag::yes ? "locked" : "";
    }

    std::string TransportReading::pauseTip() const
    {
        return showPaused() ? "Play: everything held goes on from where it stood (F8)"
                            : "Pause: hold everything Go.dot runs where it is, silent, until Play (F8)";
    }

    std::string TransportReading::goLine() const
    {
        if (showPaused())
            return "paused";

        if (audioRunning())
            return {};

        if (status == "noClock")
            return "no clock";

        return status.empty() ? std::string ("audio ") + unsaid : "no audio";
    }

    bool TransportReading::operator== (const TransportReading& other) const noexcept
    {
        const auto tie = [] (const TransportReading& r)
        {
            return std::tie (r.show, r.dirty, r.locked, r.recovery, r.recording,
                             r.tick, r.clock, r.rate,
                             r.listId, r.listName, r.standbyId, r.standbyName, r.standbyKind,
                             r.standbyNotes,
                             r.canUndo, r.canRedo, r.undoName, r.redoName,
                             r.status, r.lastError, r.paused, r.rateMoved, r.rateMovedTick, r.dial, r.writeError,
                             r.warningCount, r.warningFirst, r.revision,
                             r.doh, r.dohCue, r.dohWindow, r.resume, r.dohForget, r.dohForgetCue,
                             r.dohReport, r.dohReportList, r.pair);
        };

        return tie (*this) == tie (other);
    }

    TransportReading readTransport (const tree::TreeSnapshot& snapshot)
    {
        TransportReading reading;

        reading.show = text (snapshot, "/godot/document/name");
        reading.dirty = flag (snapshot, "/godot/document/dirty");
        reading.locked = flag (snapshot, "/godot/document/locked");
        reading.recovery = flag (snapshot, "/godot/document/recovery");
        reading.recording = flag (snapshot, "/godot/document/recording");

        reading.tick = text (snapshot, "/godot/engine/tick");
        reading.clock = text (snapshot, "/godot/engine/clock");

        const auto rate = text (snapshot, "/godot/engine/sampleRate");
        const auto block = text (snapshot, "/godot/engine/blockSize");
        reading.rate = (rate.empty() || rate == "0") ? std::string() : rate + " / " + block;

        /*  THE FOCUSED LIST, WITH THE PAGE'S FALLBACK (strip.js:223): the
            engine's `focus` when it names one, else the first list there is,
            else nothing - a show with no list has no standby to show. Never a
            cart, which GO never meets (namespace draft §74): the first show
            list, as the engine falls back. */
        reading.listId = goListOf (snapshot);

        if (! reading.listId.empty())
        {
            reading.listName = text (snapshot, "/godot/list/" + reading.listId + "/name");
            reading.standbyId = text (snapshot, "/godot/list/" + reading.listId + "/standby");
            reading.resume = text (snapshot, "/godot/list/" + reading.listId + "/resume");
        }

        if (! reading.standbyId.empty())
        {
            reading.standbyName = shownCueName (snapshot, reading.standbyId);
            reading.standbyKind = text (snapshot, "/godot/cue/" + reading.standbyId + "/kind");
            reading.standbyNotes = text (snapshot, "/godot/cue/" + reading.standbyId + "/notes");
        }

        reading.canUndo = flag (snapshot, "/godot/document/canUndo");
        reading.canRedo = flag (snapshot, "/godot/document/canRedo");
        reading.undoName = text (snapshot, "/godot/document/undoName");
        reading.redoName = text (snapshot, "/godot/document/redoName");

        reading.status = text (snapshot, "/godot/audio/status");
        reading.lastError = text (snapshot, "/godot/engine/lastError");
        reading.paused = flag (snapshot, "/godot/engine/paused");
        reading.rateMoved = text (snapshot, "/godot/audio/rateMoved");
        reading.rateMovedTick = text (snapshot, "/godot/audio/rateMovedTick");
        reading.writeError = text (snapshot, "/godot/document/writeError");
        reading.dial = dialLine (snapshot);
        /*  READ, SUMMARISED, AND THE LONG STRING DROPPED on the spot: nothing
            downstream of here ever holds it, so nothing downstream can be hung
            by a show with eighteen hundred things wrong with it. */
        const auto warnings = text (snapshot, "/godot/document/warnings");
        reading.warningCount = countWarnings (warnings);
        reading.warningFirst = firstWarning (warnings);

        if (const auto* node = snapshot.find ("/godot/document/revision"))
            if (const auto sole = node->soleValue(); sole.has_value() && sole->isInt64())
                reading.revision = static_cast<std::uint64_t> (sole->getInt64());

        /*  WHAT DOH! WOULD TAKE BACK (PRD §3.32), and the cue it names in
            the words the list shows it by: its number, or its name when it has
            none. */
        reading.doh = text (snapshot, "/godot/list/doh");
        reading.dohWindow = text (snapshot, "/godot/list/dohWindow");

        if (const auto parts = words (reading.doh); parts.size() == 3)
        {
            reading.dohCue = text (snapshot, "/godot/cue/" + parts[1] + "/number");

            if (reading.dohCue.empty())
                reading.dohCue = shownCueName (snapshot, parts[1]);
        }

        reading.dohForget = text (snapshot, "/godot/list/dohForget");

        if (const auto parts = words (reading.dohForget); parts.size() == 2)
        {
            reading.dohForgetCue = text (snapshot, "/godot/cue/" + parts[1] + "/number");

            if (reading.dohForgetCue.empty())
                reading.dohForgetCue = shownCueName (snapshot, parts[1]);
        }

        /*  WHAT THE LAST DOH! SAID (D4): the runner's readout, and the name of
            the list it was on, which need not be the focused one. */
        reading.dohReport = text (snapshot, "/godot/list/dohReport");

        if (const auto space = reading.dohReport.find (' '); space != std::string::npos && space > 0)
            reading.dohReportList = text (snapshot, "/godot/list/" + reading.dohReport.substr (0, space) + "/name");

        /*  THE PAIR'S ROWS (RD.11): read on every pass like the rest, a few
            lookups - the run table walked only when a show that differs makes
            it decide a button. */
        reading.pair = readPair (snapshot);

        return reading;
    }
}

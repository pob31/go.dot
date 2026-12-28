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

/*  HOW LONG THE ENGINE HAS SAID NOTHING, and what may still be sent to it
    (audit 2026-12-26, B82). A network that goes quiet does not close a socket:
    the browser keeps what is written to it and delivers it when the link comes
    back, so a GO pressed on a dead link fired the show seconds later.

    SILENCE IS AN UNANSWERED QUESTION, counted from when the first poll with no
    answer was asked, and never from the last answer: a page put in the
    background asks nothing for a minute and nothing is wrong. An answer still
    arriving is counted from its last byte (audit 2026-12-27, window-2): the
    tree is most of a poll, and a network that stops in the middle of one is
    as silent as one that never answered.

    WHAT STOPS, HOLDS OR LETS GO IS SENT ALL THE SAME. Late, it is still what
    the hand meant, and a page that would not even try to stop the show is the
    worse of the two. Everything else is refused, and said.

    ON A CLOSED SOCKET NOTHING CAN GO, a stop no more than the rest, and that is
    said too (proofread 2026-12-28, W7; plumbing/link.js calls `refuse`): PANIC
    pressed while a restarted engine was still being reached looked as if it
    had stopped the show. */

const SILENT_MS = 2000;

const SENT_ANYWAY = new Set(["run.stopAll", "run.killAll", "run.stop", "run.kill", "run.pauseAll",
                             "watch.stop", "record.stop", "cue.release", "strip.release",
                             "trigger.release", "node.release"]);

/*  What a hand has to know did not go, in the page's own words; and nothing
    lesser takes its place on the line while it is said - a box written as the
    finger leaves PANIC, a key let go. */
const SAID = { "go": "GO", "go.doh": "Doh!", "run.pauseAll": "Pause", "run.playAll": "Play", "run.stopAll": "stop all",
               "run.killAll": "KILL ALL", "run.stop": "stop", "run.kill": "kill" };
const SAID_FOR_MS = 5000;

class Silence {
  constructor() {
    this.since = null;
    this.refused = "";
    this.refusedAt = -Infinity;
  }

  asked(now) { if (this.since === null) this.since = now; }
  heard(now) { this.since = now; }
  answered() { this.since = null; }
  lasting(now) { return this.since === null ? 0 : now - this.since; }

  /*  Whether `what` - a command's name, or an address written - may go now. */
  takes(what, now) {
    if (this.lasting(now) < SILENT_MS || SENT_ANYWAY.has(what)) return true;

    this.refuse(what, now);
    return false;
  }

  /*  `what` was asked and did not go. */
  refuse(what, now) {
    if (this.saying(now) && SAID[this.refused] && !SAID[what]) return;

    this.refused = what;
    this.refusedAt = now;
  }

  saying(now) { return now - this.refusedAt < SAID_FOR_MS; }

  /*  For the link line, while it lasts and five seconds on: a press that went
      nowhere must not have to be guessed. */
  words(now) {
    return this.saying(now) ? " · NOT SENT: " + (SAID[this.refused] || this.refused) : "";
  }
}

export { Silence, SILENT_MS };

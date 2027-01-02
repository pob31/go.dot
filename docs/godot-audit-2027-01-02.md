# Code audit, 2027-01-02

Audited: whether the recent fixes hold, and whether they cover the cases beside them. That is what changed from `c9c935af`
(`main` on 2026-12-27, where the last audit looked) to `bb36ec93` (0.2.17): the fixes of that audit (namespace draft §200 and
§202), the two readings of the fixes (§203 to §207), the device that is two machines (§208), the OSC port (§209), what waited
for a Linux machine (§210), the backup's alarm (§211), and spatcore b5172c6 to d87e4e8. About 13,000 lines of the product.
Nothing in the product was changed.

*The author, 2027-01-02: "Can you run a new audit on the codebase. Look at recent fixes if they hold and if they cover also
neighbouring cases."*

**The answer.** Most of the fixes hold where they were made, and many leave a case beside them: of 200 mends checked one by
one, 128 hold, 60 hold and miss a case beside them, 8 do not do all they say, and 4 cannot be checked on this machine. The
list is at the end. CI is green on `bb36ec93` in every job, so none of what follows is seen by a test.

| | High | Medium | Low |
|---|---|---|---|
| New with these fixes | 0 | 6 | 7 |
| A fix misses this case, or does not do what it says | 1 | 27 | 19 |
| Older, met on the way | 0 | 10 | 7 |

*High*: the show stops, or GO or a stop fails, from an ordinary gesture. *Medium*: wrong output, a stall or lost work in a
plausible situation, or something worse that needs a rare one. *Low*: minor, or rare and recoverable.

**What a show would meet first:**

- **C1** A movie pressed again within a second of Doh!, of Esc or of its own fade-out plays to its end **without its sound**.
- **C25**, **C26**, **C24** Undo beside the AI agent: the operator's cues vanish with a group they made; a song is left with
  its last piece alone; and an Undo that says it did nothing has left a show that does not open.
- **C21** *Take over* pressed on a machine that has run nothing since it started is taken back by itself, and nobody sends
  for a second.
- **C20**, **C23** A backup started in the middle of a song with ranges, or of clips on the bar, is many seconds late at the
  next one.
- **C28** A Live song whose clip fades out at its end is silenced minutes early by the next move of its bus, and the report
  says nothing.
- **C8** In an automatic sequence, a scrub inside a song starts the next song together with the vamp. This one is new with §207.

**Five shapes the faults have**, worth asking of the next fix:

1. *A rule on one path and not on the one beside it*: 47 of the 77, as in every audit so far.
2. *A movie's own sound, looked for by its cue and not by its run*: C1, C3; and C2 and C7 beside them.
3. *A sample below nought read as "not there"*, on a machine younger than what it joins: C20, C23.
4. *"The show opens" taken for "the show is right"* after an Undo: C25, C26, C27.
5. *A write or a copy JUCE says went well*, which it does not look at: C37, C38.

## Before you start

- **Reproduce first.** Write the test, see it fail, then fix. The suggested fixes were not tried.
- **Line numbers are those of `bb36ec93`.** Where a file is named without its folder, `Runner.cpp`, `Solver.cpp`,
  `RunnerSeat.cpp`, `ShowWalk.h` and `ListState.h` are in `src/wfg/engine/cue`, and `AlsWalk.cpp` in `src/wfg/engine/import`.
- **Labels** run from C1 to C77 and are this audit's. A and B numbers are those of 2026-12-24 and 2026-12-26; labels such as
  `cue-1` or `gpu-1` are those of 2026-12-27. In comments and commit messages: "(audit 2027-01-02, C1)".
- **The record.** Earlier rounds wrote their fixes up in the namespace draft, whose last section is §211.
- **Ask the author first** about these, because the fix changes something written down, pinned by a test, or needs a decision:
  - C6: whether a last cue switched off while its act plays ends the act (§27 speaks of groups that loop).
  - C25, C26: whether such an Undo takes the agent's later steps back with it, or is refused with the sentence.
  - C34: two ports out and one unit there. A test pins "the first port's"; guessing for neither changes it.
  - C65: whether a Live scene that only sets a bus, with nothing playing, makes a GO.

## An order to work in

Findings in one row share code, so take them together.

| | Findings | Code | Why here |
|---|---|---|---|
| 1 | C1, C3, C2, C7, C5 | `Runner.cpp`: `fireLockedSounds`, `takeDownSoundsOf`, `startVideoFade`, `leftBehind`, `takeDownPicturesOf` | Movies and their own sounds. The corrected GO after Doh! is silent |
| 2 | C24, C60, C25, C26, C27, C59 | `ShowDocument.cpp`: `moveHistory`, `undoAgentStep`; `ObjectUndo.cpp` | Lost cues, and a show that does not open. C24 and half of C60 have one cause |
| 3 | C21 | `pair/Leadership.cpp`, `Presence` | Nobody sends. One condition, and §211's own code |
| 4 | C20, C23 | `Runner.cpp`: `launchIfDue`, `quantiseLaunch`; `pair/Position.cpp` | One cause: a sample below nought |
| 5 | C8, C16, C17, C14, C9, C15 | `Solver.cpp`, `Runner.cpp`: `seatPlan` | What a load puts back |
| 6 | C12, C13, C19, C10, C18 | `Runner.cpp`: `seekGroup`, `relaunchScene` | What a scrub and Doh! put back |
| 7 | C11 | `Solver.cpp`: a message still going | By itself |
| 8 | C28, C32, C29, C30, C31, C64, C65, C66 | `AlsWalk.cpp` | C28 first: the commonest drawing there is. Then add their shapes to the six hundred random sets |
| 9 | C4, C6 | `Runner.cpp`: `adoptPrepared`, `keepPhaseCurrent` | |
| 10 | C44, C76, C62, C77, C58, C75 | `Runner.cpp`, `TreeCommands.cpp`, `UndoStep.cpp`, `AuthoringCommands.cpp` | The device that is two machines. C76 is one comparison |
| 11 | C42, C43, C40, C72, C74 | `clients/console`: `keys.js`, `inspector.js`, `press.js`, `time.js` | The web page. Small, with quick tests |
| 12 | C41, C45 | `ShowSettingsWindow.cpp:1150`; `EventQueue.cpp:46` | A line each |
| 13 | C37, C38 | One helper in `WholeFile.h`, and every place that writes or copies a file whole | A full disk |
| 14 | C36, C70 | `video/Displays.cpp`, `VideoHost.cpp` | |
| 15 | C39 | `video/render/Painter.cpp` | |
| 16 | C33, C35, C34 | `PortBinder.cpp`, `Console.cpp`, `BindingBridge.cpp` | C34 needs the author, and two like interfaces to see |
| 17 | C22, C56, C55, C52, C54 | `RunnerSeat.cpp` | |
| 18 | The other Lows | | |

## Building and testing

README § *Building* has the whole of it. While working on one thing: `wfg_tests --test-case="*B28*"`, `wfg_tests
--source-file="*FollowTests*"`, `node --test tests/console/press.test.mjs`; and before the end `python3
scripts/check-comments.py` and the `strict` preset.

**What this audit ran**, at `bb36ec93` on Linux: the Debug build, the unit files of each area, the page's 210 tests,
`blackbox.authoring-pair`, and some of the window's tests, which are Windows' in CI and do run on Linux under Xvfb. And the
whole unit suite in the C locale, built with AddressSanitizer and UndefinedBehaviorSanitizer, which CI does not do: no memory
error. UBSan names one line of Go.dot's own, `VideoRegion.h:744`, a copy of no bytes from an empty text, which does no harm,
and three in JUCE's reading of JSON and writing of JPEG. Nine cases did not pass there and are not faults: seven need the
allocation counter, which this build left out (`AudioTests.cpp`), one times a movie's first picture on a build several times
slower (`VideoHostTests.cpp:4325`), and one reads a patched JUCE file that this audit had put back while the suite ran
(`ToolchainTests.cpp:254`). Leaks were not looked for.

**What needs a particular machine to be seen:**

| Machine | Findings |
|---|---|
| Two MIDI interfaces of one model | C33, C34 |
| Two projectors of one model | C36, C70 (a Mac) |
| A controller with motor faders or lit rings | C35 |
| WFS-DIY as a main and a backup | C44, C62, C77 |
| Two machines running Go.dot | C20, C21, C23 (two processes on one machine show them too) |
| Live, to listen beside | C28 to C32 |
| A small or full disk | C37, C38 (Linux) |

---

## High

### Cues, stops and fades

#### C1: A movie given its GO again while its last run is still fading out plays to its end without its sound

*"§200.1 (cue-11 of 2026-12-27) misses this case"; the same gap is older for Esc, Doh! and a fade-out.* **High** (after Doh!
it is the corrected GO that is silent). `src/wfg/engine/cue/Runner.cpp:20961` (`fireLockedSounds`).

**Why.** A movie is fired as a new run. Its locked sound is looked for by cue: any unfinished run of it that is not an idle
arm is taken for "playing already, fired by name: left as it is". The run of the movie before, on its way out, is one. So no
sound is made for the new movie, and nothing asks again. A sound by itself has two guards here that a movie's sound has not:
`liveUntakenRunOf` (a run Doh! took back does not count, §24) and `beingKilled` (B101, and cue-11 of 2026-12-27 for scripts
and banks).

**To see it.** A movie with its sound locked to it. GO, a second later Doh!, and the corrected GO inside the panic fade (1 s
by default, up to 30 s). The picture plays and there is no sound, for the whole movie. The same with Esc, and with "stop
everything, play this" in one tick. The same when the movie is in a scene. It is also the gesture of the author's own bench
in §89: the standby back on the movie, Esc, GO.

**Evidence.** Run. `killAll` + `cue.fire` in one tick, "live sounds under the new movie: 0 (movie playing)" a second later;
Doh! then GO after 1, 5, 20 and 45 ticks: 0; after 80 ticks: 1. Esc then fire after 0 and 10 ticks: 0; after 60: 1. A 4 s
fade-out, fired again after 1 s: 0. A scene holding the movie: after Doh! or Esc, silent at 0, 200, 500 and 900 ms and with
its sound from 1.2 s on; after a double Esc, silent at 0 ms. Control: a sound by itself plays after Doh! and after a double
Esc. I looked for a decision: §37.5 says only that a sound fired by name plays alone; §89's AVG speaks of "a GO in the second
Esc takes to fade the run before it" as an ordinary gesture.

**Suggested fix.** In that branch, leave the sound alone only when its run is really playing on: not `stopping`, not
`takenBack`, not `beingKilled`, and not under another run of the same movie that is going out. Otherwise make a new one, as
the last branch does.

**Test.** `tests/VideoTests.cpp`, beside §89's case: GO, Doh!, GO; GO, Esc, GO; `killAll` + `cue.fire`; alone and in a scene.

## Medium

### Cues, stops and fades

#### C2: Doh! on a fade-out fired while the movie was in its pre-wait brings the sound back and leaves the picture half lit

*"§207.4 (BZI) misses this case"; for the picture alone since §198.5 (B92).* **Medium.** `Runner.cpp:24939`
(`startVideoFade`).

**Why.** What Doh! puts back of a picture is noted when the fade starts, and only if the picture is up (`shown->placed`). A
fade that waits for a picture still in its pre-wait notes nothing. BZI's mend gave the sound its note (`beginFade`), so the
two now part. §202's BYQ met the same gap for a picture due under its scene's fade, and writes the note when the picture is
placed (`advanceVideo`); the pre-wait's path does not.

**To see it.** A movie with a 1 s pre-wait, and after it a 2 s "Fade out and stop". GO, and a second GO by accident half a
second later; the movie comes up going down; Doh! one second after the second GO. This is the double GO that Doh! is for.

**Evidence.** Run: `[opacity:0] preWait=1 Doh after 1000 ms (1/0) 8 s later: ... movie playing 0 op=0.49; ... sound playing
0; report:` and nothing said. The same for the cue that names nothing and for a stop cue. Without the pre-wait, or when the
pictures are a scene's, it is back at 1. Pressed after the fade has ended, the same path leaves out "a picture the GO stopped
- not put back" (AG2), which is said without the pre-wait.

**Suggested fix.** When a picture is placed under a fade that was waiting for it, note the opacity (and the stop) as
`advanceVideo` does for `withScene`.

**Test.** `tests/VideoTests.cpp`, the BZI case with a Doh! in the middle and one after the end.

**Seen beside it, Low.** After a movie's fade-out has ended, Doh! also says "Clip sound: stopped by the GO inside a scene -
not started again" for a movie that is in no scene. The movie's own line is enough.

#### C3: A movie whose locked sound's cue has been deleted while it plays is not taken down by a fade-out: the cue fails and the picture stays up

*New with §202 (BYP) for the row menu's "Fade out and stop"; with §198.5 (BXS) for a stop cue's fade.* **Medium** (a stop
fails, after a rare edit). `Runner.cpp:24830` (`takeDownSoundsOf`) and `:8873` (`beginFade`).

**Why.** The sounds are faded by cue identifier. `beginFade` refuses an identifier the show does not hold with a job that
fails the run it works for, and that is the stop cue's. The run fails on the next tick, and `advanceVideoFades` drops the
picture's fade because its run is over. The sound's run plays on after its cue is deleted, so it is still among the movie's
children.

**To see it.** A movie playing with its sound. Delete the sound's cue (or Undo the edit that made it). Fire the movie's "Fade
out and stop".

**Evidence.** Run: with the cue deleted, "the fade's run: failed bad-target; the picture's opacity now 0.99, removed 0",
movie and sound still playing four seconds later, for the fade cue and for the stop cue. With the cue there: done, 0, removed
1. At c9c935af the menu's fade never touched the sounds, so it worked. A hard stop and Esc still work.

**Suggested fix.** Fade the sounds by run, not by cue: pass the child's run to `beginFade`. That also mends the case where
the newest run of that sound is another one, fired by name.

**Test.** `tests/VideoTests.cpp`, beside cue-2 of 2026-12-27.

#### C4: A scene on standby still goes silent at its GO when the sound it lacked was in its header, or when its missing file was put right by hand

*"§200.1 (cue-10 of 2026-12-27) and §207.4 (the render) miss this case".* **Medium.** `Runner.cpp:23755` (`beforeTick`),
`:6150` (`prepareStandby`).

**Why.** Both mends ask about `armablesFor (cue)`, the first members. (a) A header's sounds are armed by `beginPreparation`,
which is not asked again for a block that stands, and `armablesFor` leaves headers out: the failed bed stays the block's
child and the GO takes it for the cue already played. (b) The standby is made ready again after a render, or after a file the
disk was slow to answer for. A file the disk said was not there is neither: the cue relinked, or the file found by File >
*Find missing files in a folder...*, changes nothing at the standby.

**To see it.** (a) A scene with its bed in the header, the bed's edit still rendering when the pointer lands on it. Wait for
the render, GO. (b) The pointer on a scene whose first sound is marked missing; give the cue the right file, or copy it in;
GO. A sound by itself plays in both.

**Evidence.** Run. "In the header, render landed after the standby: at standby failed rendering; arms 0; GO: failed
rendering, voices playing 0"; the other three cases play. "In a scene, relinked to a file that is there: ... 5 s later armed
again 0; GO -> launches 0, scene done", the same for "the file copied in"; "by itself" launches 1 in both. Moving the pointer
away and back does make it ready again.

**Suggested fix.** At the GO, do not let an entry take a child that failed as `media-missing` or `rendering` before it: the
same `hadNoFile` rule, in `adoptPrepared`, for members and header alike. The sound is then armed cold, as a sound by itself
is. And ask about `preparableIn` beside `armablesFor` when a render lands.

**Test.** `tests/EditPlaybackTests.cpp` (the header) and `tests/GoTests.cpp` (the relink), beside the two cases.

#### C5: A slower fade-out of a scene holds up a picture that was already on its way to black, which is then cut off at half brightness

*§200.1 (cue-3 of 2026-12-27) brings it to the fade cue; since §198.5 (BXS) for a stop cue.* **Medium** (low end).
`Runner.cpp:8384` (`takeDownPicturesOf`).

**Why.** The scene's fade is laid on each picture as a fade of its own, and a fade takes what it moves from the fades before
it (BVG). The picture's own fade, or that of the scene inside, loses the opacity but keeps its stop, so the picture goes down
at the slower pace and is taken off when the faster one was to end. A sound in the same place composes: its own level and its
scene's are added, and it is at silence at its time. `goingDownWithItsScene` (BYQ) already takes the sooner of two; this does
not.

**To see it.** In a scene, a 4 s "fade out and stop" of a picture; a second later a 10 s "fade out and stop" of the scene.

**Evidence.** Run: alone, "2s:50% 3s:25% | taken off at 4.02 s, from 0.5%"; with the scene's fade a second in, "2s:68% 3s:60%
| taken off at 4.02 s, from 52.65%", by a stop cue and by a fade cue alike. An inner scene's 4 s stop under the outer's 10 s:
cut from 52.35%.

**Suggested fix.** In `takeDownPicturesOf`, pass over a picture that an unfinished fade is taking to nought sooner.

**Test.** `tests/VideoTests.cpp`, beside the case of cue-3 of 2026-12-27.

#### C6: An act whose last cue is switched off, or moved, while the act plays never ends, and its footer never runs

*Older; §198.5 (B9) and §200.1 (cue-9 of 2026-12-27) mended the same hang for a deleted cue.* **Medium.** `Runner.cpp:21428`
(`keepPhaseCurrent`), `:22316`.

**Why.** A manual act is over when the last cue of the round drawn at its start has been fired. A cue deleted leaves the
round; one switched off, or dragged out of the act, does not, though GO passes it by or fires it elsewhere. So the act waits
for a cue nobody can fire there.

**To see it.** An act of three cues. GO, GO, then switch the third off ("skip it tonight"), by hand or by a *Disable* cue.
The standby goes on to the cue after the act. The act reads playing until Esc, holding its channels.

**Evidence.** Run, in rounds 1 and 2: "last cue switched off by a Disable cue (applied 1 rejected 0), standby is the cue
after the act -> after 10 s: act playing, footer run NO | GO on the next cue, 4 s: act playing, footer NO"; the same switched
off by hand, moved out, and moved before the first. Deleted: done, footer yes. PQ (§27) says a member disabled while its
group loops is skipped from the next round; it does not say that the act waits for it, and in the last round there is no next
one.

**Suggested fix.** In a manual group, count a cue not yet reached as out of the round also when it does not run now
(`runsNow`) or is no longer among the group's members; switched on again before the act has ended, it is back. A cue moved
within the act keeps the round but should not stay its last.

**Test.** `tests/GoTests.cpp`, beside that of cue-9 of 2026-12-27.

#### C7: A movie with a pre-wait loses, at its GO, the sound the standby had made ready, and the sound plays behind the picture

*Older, met under BZI.* **Medium.** `Runner.cpp:1597` (`leftBehind`).

**Why.** A movie's sound is armed at standby with no parent and the mark "ready in case", and the movie takes it when it
fires. With a pre-wait the movie fires later; the GO moves the standby on, and the sound is then something the pointer left
behind, and is given back. It is armed cold when the pre-wait ends, and launched when its disk answers. The picture does not
wait for it, and nothing brings the two together again. A sound's own arm is the run that waits, and is kept.

**To see it.** A movie with its sound and a 2 s pre-wait at the top of a list. Standby on it, GO. The sound is behind by the
time its file takes to load.

**Evidence.** Run, each arm taking 300 ms: pre-wait 0: "arms at standby 1, after the GO 0 ... sound behind it by 0 ms";
pre-wait 2 s: "arms at standby 1, after the GO 1 ... sound behind it by 320 ms". A sound with the same pre-wait: after the GO
0. §11.8 measured about 400 ms for a local file; on real hardware the figure was not measured. Not found in the draft.

**Suggested fix.** In `leftBehind`, keep a sound whose movie has a run that is `waiting`.

**Test.** `tests/VideoTests.cpp`, beside "a movie on standby arms its locked sound, and its GO takes that run".

### Load to time, scrubbing and Doh!

#### C8: In an automatic sequence "song, vamp, next song", scrubbing or loading inside the song makes the next song start together with the vamp

*New with §207 (BZT).* **Medium** (two songs at once, from an ordinary scrub). `src/wfg/engine/cue/Runner.cpp:4213`, with
`Solver.cpp:1654-1720`.

**Why.** BZT places every member whose start is known, so the vamp (a sound that goes round for ever) is now seated as "due".
The member after it has no known start and is not seated. `seatPlan` then sets `nextMember` to one past the last member
seated, which is the next song, while the job still waits on the song that plays. When that song ends, the sequence fires the
next one beside the vamp. Before BZT the vamp was not seated, `nextMember` was the vamp, and it was right (a looping sequence
already had the fault, from K9).

**To see it.** An automatic sequence: Song (8 s), Vamp (range round for ever), Next. GO, scrub the scene to 3 s, wait.

**Evidence.** Run, ten seconds in: `vamp, played: WAITS(vamp)=playing` / `vamp, scrubbed: NEXT=playing; WAITS(vamp)=playing`.
The same when loaded, and with a still, a script or an act a person steps through in the vamp's place. Doh!'s put-back seats
the same plan (read only).

**Suggested fix.** In a sequence, wait on the last member seated that is not over, not on the one sounding, when the plan
stops short of the round's end.

**Test.** GoTests, beside "seek: an automatic sequence sought between two of its members".

#### C9: A load forgets what is running when the step that started it is not in the list's history: after a session begun with a load, or after 64 steps

*§207.4 (BZU) misses this case; the history's length is older.* **Medium**. `Solver.cpp:3155-3165` (`solveAim`),
`Runner.cpp:4484`, `ListState.h:405`.

**Why.** Once the aimed cue has a step, the plan is made from the steps alone. Two ways they are incomplete: (a) the GO after
a load in a show just opened writes one step, the loaded cue's, though it brought up everything the rows before would have
left; (b) the history keeps 64 steps, and every press of a sampler pad is one (`Runner.cpp:16668`). What the plan does not
name, the load ends.

**To see it.** (a) Open the show, load cue 12 at 0:30, GO: the bed and the backdrop of cue 5 come up. Load cue 12 again, GO:
they are gone. (b) A bed and a patch started at cues 1 and 2, 64 more steps or pad presses, then a load: both are ended, and
a load does not start a patch again.

**Evidence.** Run. "load twice in a show just opened": BED playing after the first load and GO, absent after the second; "A
still up from a load": the still up after the first, `removed 1` at the second load and not put up again. "more than
sixty-four steps": BED and PATCH playing before, both gone after. And "a stop skipped over and a value": BED and a lamp at
0.2 played, then a load past "BED out" and "lamp 0.8": the first load is right (no bed, 0.8 sent); the second brings the BED
back and sends 0.2 to the lamp. Disproof tried: §117 and §13.9 say the history is "the list of what is in force". Here it is
not.

**Suggested fix.** At the release of a plan read from the order, write a step for each cue the plan had going (and for what
it took as done), or start each history from what the last load solved. Never let a press push out a step whose cue is still
running.

**Test.** GoTests "load:", two loads running; and one with 65 steps.

#### C10: Doh! puts a stopped scene back with its sounds at full level, and a fade-out that was under way never finishes

*§207.4 misses this case (older).* **Medium**. `Runner.cpp:15745` (no trims handed to `seatPlan`), `Runner.cpp:3790` (a fade
under way made "done").

**Why.** `relaunchScene` has `plan.trims` and does not pass them, as the load, the scrub and the time group now do; only the
scene's own level is carried. And with a `resume`, a fade the second lands inside is marked over, with nothing to carry it on
(`carryOn` is filled on the other Doh! road only).

**To see it.** A scene whose bed is faded to -30 dB after a second; a GO on "Scene out" by mistake; Doh!.

**Evidence.** Run: before the stop `One ownLevel -30`, two seconds after the Doh! `One ownLevel 0`. With a 10 s
fade-out-and-stop under way (`-35.5`, stopping): put back at 0, no fade running, still playing at 0 sixteen seconds later.
Pictures are right, since their fades travel on the plan's runs.

**Suggested fix.** Hand in the trims, and turn a fade under way into the sound's `carryOn`, as `rootFor` does.

**Test.** GoTests, beside "go.doh: a timed scene the GO stopped comes back at its elapsed second".

#### C11: A curve or a MIDI fade started by an earlier GO jumps to its end when a later cue is loaded, and a looping curve is stopped for good

*§207.4 misses this case (older).* **Medium**. `Solver.cpp:2970`; `Solver.cpp:972` and `3055` for a scene.

**Why.** In the reading from the history, a fade or a stop still on its way at the second goes on, but an OSC or a MIDI cue
is "over by the instant": its end value is sent, and its run is ended by the load. A looping curve has no end value, so
nothing is sent and it is gone. In a scene, a looping curve has a start and no length, and the scene is called over when its
last sound is.

**To see it.** GO "Sunset" (a curve of 60 s). Ten seconds later GO a song. Load the song at 5 s.

**Evidence.** Run: the curve is 15 s in (0.25), the load sends `/lx/sun 1`, and no run carries it on. The looping one: no run
and no value after the GO. "a scene with an LFO": at 30 s only the LFO plays; loaded at 30 s the GO starts the scene from its
top. The same in the solver alone: the history plan of a later cue has neither the scene nor the LFO; the order plan has
both. PRD §3.13 asks for "partway if T lands inside a fade"; no decision says otherwise. MIDI fade: same line, read only.

**Suggested fix.** If `messageStillGoing`, place it sounding at its second through `planTarget`, as a fade; do not count an
untimed end as one in `reckonScene`/`layRound`.

**Test.** SolverTests, beside "a stop part way through its fade".

#### C12: Scrubbing forward over an inner scene with a header never sends the header's messages, and of one that is already over sends nothing

*§207.4 misses this case (older); a load does it right.* **Medium**. `Runner.cpp:5358` (walked scene), `Runner.cpp:5446-5496`
with `planRound` (any other).

**Why.** The plan has them (`placeSaidBefore`), but `seekGroup` keeps only values whose writer is a run it seats, and a
header's cue is not one, nor are the members of an inner scene with a header, rounds or a shuffle that is over. `solveRound`
does not call `placeSaidBefore` at all.

**To see it.** A scene with, at 5 s, an inner scene whose header opens the lamps. GO, and at 2 s scrub to 9 s.

**Evidence.** Run: loaded at 9 s: `sent /lx/head`, `/lx/member`; scrubbed to 9 s: `/lx/member` only. Past its end (20 s):
loaded sends both, scrubbed sends neither.

**Suggested fix.** Ask whether the writer is under the scene in the document.

**Test.** GoTests "seek:", with a mount.

#### C13: A scrub of a scene drops a member that an enable or disable cue elsewhere in the list names, and the scene then never ends

*Older.* **Medium** (a scrub silences a sound that plays, and a stall). `Runner.cpp:5340`.

**Why.** The scrub asks the order reading, which works the switches out from the rows before the scene, and not from what was
really fired. The round of the running scene holds the member, no run is made for it, and a timeline waits for ever for a
member it has no run for.

**To see it.** A cue "TWO off" above the scene, skipped: GO the scene from its own row (Two plays), scrub.

**Evidence.** Run: Two playing, gone after the scrub; a minute later the 30 s scene is still `playing`, empty. The same with
a member written off and switched on by a cue below the scene ("an act inside...").

**Suggested fix.** For a scrub and for Doh!'s put-back, read the live switches, or the round the run holds.

**Test.** GoTests "seek:".

#### C14: After a load, an act that had ended stands in the running list with nothing in it, and Esc runs its footer a second time

*Older.* **Medium**. `Solver.cpp:2717` (`end`).

**Why.** Reading the history, a stopped bed is taken out of the plan but the act it was in, added as its parent, stays. The
GO makes that act `playing`, and nothing in it can end it.

**To see it.** An act with an endless bed and a footer; GO the bed, GO "Bed out" (the act ends, its footer runs), GO a scene;
load the scene, GO, Esc.

**Evidence.** Run: played, `footers run 1` after Esc; loaded, ACT playing and `footers run 2`. And a GO on the act again
joins it: its header is not run (`header runs 1 -> 1`). Found again by the random nights (seeds 28, 153).

**Suggested fix.** When the last member of an act leaves the plan, drop the act if its last member had been fired.

**Test.** SolverTests, beside "a cue stopped at a step inside a running scene".

#### C15: Doh! on the GO after a load, then GO again: the beds the load was bringing back are gone

*§207.4 misses this case.* **Medium**. `Runner.cpp:13359` (`resumeStandby` seats the root alone).

**Why.** The release gives every run of the hold the GO's number, so the Doh! takes them all down; the corrected GO carries
on only the loaded cue. BCR says the hold is not rebuilt; it says nothing of what else the GO brought. A backdrop or a
microphone that stood through the load is not touched.

**To see it.** GO a bed; load the next scene at 3 s; GO; Doh!; GO.

**Evidence.** Run: BED and Scene playing; after the corrected GO the Scene at 3.94 s and no BED; the report is empty.

**Suggested fix.** Keep the release's other roots on the mark.

**Test.** GoTests "go.doh:".

#### C16: In a show just opened, what an earlier scene left comes up without its scene, so the cue that fades that scene out does nothing to it

*§207.4 (BZU) misses this case.* **Medium**. `Solver.cpp:2544`.

**Why.** The order reading plans the endless member with its scene as parent but never the scene, and `seatPlan` makes it a
run of its own. A later stop or fade of the scene finds no run. A scene that loops for ever with sounds that end (a pre-show
playlist) is not planned at all.

**To see it.** Scene 1 has an endless bed; cue 2 is a song; cue 3 fades Scene 1 out. Open, load cue 2, GO, GO.

**Evidence.** Run: played, the stop takes BED away; loaded, BED has no parent and plays on after the stop, until Esc. "the
playlist of an earlier GO": playing before the load, absent after.

**Suggested fix.** Plan the scene or act above it, with what of it is over.

**Test.** SolverTests, in "what an earlier step put up is up".

#### C17: An act loaded from its own row plays nothing at the GO, and an act started from its row loses its first cue at a later load

*Older.* **Medium** (the first press after a load is silent). `Solver.cpp`, `planTargetOnce`; `expandInnerRounds` starts a
first member only for an act inside a timed scene.

**Why.** A GO on an act's row plays its first member (decision M), but the step and the aim name the act, and the plan has
the act alone.

**Evidence.** Run: GO on the row: BED plays. Loaded at 0 and GO: ACT playing, BED only armed, standby on BED; a second press
is needed. GO on the row, GO the scene, load the scene: ACT playing, BED gone.

**Suggested fix.** Read an act's row as its first member (`positionOf`) in both readings.

**Test.** GoTests "load:".

#### C18: Doh! does not put a stopped scene back when a MIDI note cue stands anywhere above it in the list

*§207.4 misses this case (older).* **Medium**. `Runner.cpp:15667`.

**Why.** `relaunchScene` refuses on any doubt in the plan, and the plan of a list holds the doubts of every row above: a note
is "not sent again" each time, and an endless timecode cue "its start". None of that concerns the scene.

**Evidence.** Run: without the note, "Scene: put back where it would be now"; with one, "stopped by the GO - not started
again (where it would be is not known)".

**Suggested fix.** Count only doubts about the scene and what is in it, and not `event-kind`.

**Test.** GoTests, beside "go.doh: a timed scene the GO stopped".

#### C19: Scrubbing a scene brings a member back to full level when a later GO had dipped it

*Older.* **Medium** (a loud jump under dialogue). `Runner.cpp:5340-5390` and `5640`.

**Why.** The members are made again at their cue's level plus the scene's own fades; a fade fired from outside since is not
known. A scrub of that one sound keeps it (`seekMedia` uses the run's level), and so does the scene's own level. A microphone
that goes on is set back in the same way (read only).

**Evidence.** Run: `One ownLevel -30`; the scene scrubbed by a second: `One ownLevel 0`.

**Suggested fix.** Keep, for each member that was going, the part of its level its scene's fades do not explain.

**Test.** GoTests "seek:".

### Main and backup

#### C20: A backup started, or a main started again, while a song with ranges or a loop plays, leaves the song's first range many seconds after the main, and says "not in step"

*§203.1 and §207.5 miss this case; the fault itself is older (K8, 5ea965ba).* **Medium** (high in it).
`src/wfg/engine/cue/Runner.cpp:25949-25963`; read at 26603, 26640, 26830.

**Why.** The seat puts a sound into its slice with `sliceFrom`, all it has played of it, and `launchIfDue` dates the slice's
start back by that much on this machine's sample count. A machine just started has a count of a few seconds. The start would
fall before nought, `target - back < 1`, and it is then counted from the launch. The sound comes in at the right place, but
the playhead, the pass and the range's end are all counted from its in-point. So the next range comes late by as far as the
main was into this one. What §58 records is smaller: "a slice the leader has *looped* for longer ... counts its passes again
from the one it is in - the same sound". Here the one it is in is wrong too: a range played once is late, and an endless loop
reads as out of step while it sounds right. The tests never see it because the follower's ticks are always 5000 *ahead* of
the main's.

**To see it.** A song with a range 0-20 s and a range 20-60 s; GO on the main; start the backup 12 seconds in.

**Evidence.** Run, two hosted serves: joined at 13.7 s, "song: main 17.78 s, backup 3.86 s", `pair/differs` "cue 1 Bed's
playhead is 6080 ms apart" on both machines' screens; the main entered its second range at +6.26 s, **the backup at +20.17 s,
13.9 s late**, and it stayed 13.9 s behind until a Realign. A loop of 24 s beside it read 13.44 against 0. Run as a unit
probe: a loop for ever of 20 s "8160 ms apart" for good; one pass of 20 s, left 13.2 s late; four passes of 5 s, **in step
until the main left the range, then 15 s late**. If the main fails meanwhile, that is what the audience hears; and it is the
ordinary case of a main that crashed in a song, came back and follows. A Realign made once the machine has been up longer
than the sound has played mends it.

**Suggested fix.** Let `rangeStartedAtSample` be below nought: a flag, or `std::optional`, for "in a slice" in place of `> 0`
in the nine places that ask it. Then the two fallbacks go.

**Test.** SeatTests: `SeatPair` with the follower's ticks *behind* the main's (`apart = 5 - tick` at the join), for a range
played once, a counted one and an endless one; and a case of the existing ones run that way.

#### C21: "Take over" pressed on a machine that has run nothing since it started is taken back by itself: nobody sends for a second, and the other machine leads again

*§211 misses this case; the fault is older (§58, RD.7).* **Medium** (high in it). `src/wfg/engine/pair/Leadership.cpp:57-86,
239-263`; `Console.cpp:8397`.

**Why.** The machine takes the seat and tells the other to hold. One tick later the other's last hello still says "leading",
and a beat it sent before the order reached it has arrived since, so `peerHeardHere` is true. `peerSends`, and this machine
is fresh, so `yields`: it follows ("leader-found"). The other has meanwhile obeyed and follows too. Both hold until both
streams have been silent for the timeout. A machine that has run a cue goes to *both sending* for a tick instead, and comes
out right.

**To see it.** A main and a backup in step, nothing played since the backup started (or since the main came back). Press
*Take over*. It depends on where the two clocks' ticks fall, so start the pair again a few times.

**Evidence.** Run, two serves. The backup takes over from a live main: **5 of 22** undone on one machine, 5 of 10 with 5 ms
of network each way. The backup's log each time: `pair.lead "take-over"`, `pair.hold "leader-found"`, `pair.lead
"link-lost"`, `pair.hold "leader-found"`; both read `following` for 0.9 s; afterwards the main leads, with no alarm. And
where the main had crashed, was started again, follows, and its operator takes the show back between two cues: 2 of 16
undone, 1.0 s with nobody sending. A GO in that second is passed from each to the other and reaches no device (read, not
run). No black-box test sends `pair.takeOver`.

**Suggested fix.** After a move that tells the other `hold`, count it as sending only from a *hello* heard since the seat was
taken, not from any word (keep the hello's arrival in `Presence`), for as long as the link's timeout. Or an operator's
take-over ends "fresh".

**Test.** LeadershipTests beside §211's: the same Presence with a beat after the seat and the hello still "leading", `fresh`
true. And a `pair.takeOver` in `redundancy_failover.py`, before any GO.

#### C22: On a backup that joins, or is realigned, two pictures on one layer come up in another order: the backdrop covers the title

*§203.1 and §207.5 miss this case (and §207.4, which put the order right for a scrub on one machine); older (BYB, §198.14).*
**Medium**. `src/wfg/engine/cue/RunnerSeat.cpp:1241-1291`; `Runner.cpp:6814`; `video/Compositor.h:66`.

**Why.** Which of two pictures on one layer is on top is which came up later (`spec.order`). The position does not say it,
and the seat fires the pictures in the order their runs were *made*. A picture with a pre-wait was made before, and came up
after. And a picture made again at a Realign gets a new number, above everything that stood. `seatPlan` mends this for a
scrub; the seat has its own loop.

**To see it.** A timeline scene whose title (pre-wait 2 s) is listed above its backdrop; GO on the main, start the backup
after it. Or: a backdrop whose file the backup lacked, the title up over it, the file copied, *Realign* as the alarm asks.

**Evidence.** Run: "JOIN scene: main Title over Backdrop; backup BACKDROP OVER TITLE; the check says ''", the same for two
cues, and "REALIGN after: main Title over Backdrop; backup BACKDROP OVER TITLE; the check says ''". Found again by chance in
4 of 131 random shows. Nothing ever says it: both read in step. An operator who gave the two cues different layers is not
touched.

**Suggested fix.** Write the `pictures` lines in the order they are stacked (they are in the order of coming up already, but
for a scrub's; an older build reads them as well), and give `spec.order` again in that order to every picture up at the end
of the seat, kept or new.

**Test.** SeatTests: the three cases above, `FakeVideoSink::shown[].order`.

#### C23: On a backup started while clips play on the bar, the next clip on the bar starts seconds late, as many as the grid had been running

*Older (audit 2026-12-26, B121, §198.14), and its mend does nothing for a backup that is started late.* **Medium**.
`src/wfg/engine/pair/Position.cpp:254`; `src/wfg/engine/cue/Runner.cpp:10954, 25789, 11038`.

**Why.** The same as C20. The grid's anchor is a sample before the backup's count began, so below nought, and `anchorSample
<= 0` means "not placed yet". The seated first clip is the anchor, so its launch on the backup becomes bar one. The next
clip's beat is counted from the real bar one, and put on a sample that far too late. `clockState` has the plugins' tempo
clock wrong by the same.

**To see it.** Two sounds *on the bar*. GO the first on the main; ten seconds later start the backup; when it reads in step,
GO the second.

**Evidence.** Run, two hosted serves: joined "inStep true"; the second clip began 1.95 s after its GO on the main and **13.89
s on the backup**; `differs` "cue 2 Second's playhead is 8060 ms apart". Unit probe: a backup as old as the main 0 ms apart;
one started 20 s in, 23160 ms.

**Suggested fix.** A flag or `std::optional` for the anchor's sample, as in C20.

**Test.** SeatTests, the follower's ticks behind the main's, a second quantised clip after the seat.

### The document and Undo

#### C24: The operator cuts a movie twice, the agent takes one piece out, the operator presses Undo: Go.dot says "Undo did nothing", and has changed the sound's cuts so that the show no longer opens

*New with §207 (BZS).* **Medium**. `src/wfg/engine/document/ShowDocument.cpp:2821` (the way back), `ObjectUndo.cpp:81`, `:134`.

**Why.** A refused Undo is put back by JUCE's own Redo (`move (way == Move::undo ? Move::redo : Move::undo)`), and that is
not the reverse of the Undo when the agent has deleted something the step had made. `ChildAdded::undo` on a child that is in
no list does nothing; `ChildAdded::perform`, the Redo, then finds it with no parent and puts it *in*. So a piece the agent
had deleted comes back. Only values are written out and restored (`rows`), and only the agent's steps (`stood`); what is in
which list is not. The same of a refused Redo.

**To see it.** A movie with a sound cue locked to it. Cut the movie at 3 s and at 6 s. Ask the agent to remove the first or
the second piece. Ctrl+Z.

**Evidence.** Run: `OPERATOR undo: changed-since | ... the show would not open again - ...` / `the refused Undo left the show
CHANGED` / `movie [3-6] [6-10]   sound [6-10] [3-6] [6-10]   does not open`. Ctrl+Z once more is *applied*, and the show
still does not open (`problemsBefore` already counts the fault, so it is allowed). A save then replaces `show.xml` with one
that is refused at the next opening; it says so after writing. A backup is sent refused records too and repeats them, so the
pair goes wrong together. The fuzz found it 18 times in 1,655 short runs with cuts, for Undo and for Redo. I looked for a
guard (the refusal's own test compares the show before and after, `AgentHistoryTests.cpp`, but in cases where the agent
deleted nothing the step had made).

**Suggested fix.** Give the move back something exact: have `PutBackWatch` record every child really taken out or put in,
with its parent and its index, and undo that list backwards; or let `ChildAdded` and `ChildRemoved` remember whether their
last move did anything, and do nothing on the way back when it did not (which also mends C60's second half). And with a
locked sound in the way, try the movie's and its sounds' sections as one thing.

**Test.** `tests/AgentHistoryTests.cpp`, beside "nothing moves, and nothing of the agent's is lost": this case, and `CHECK
(write (document) == before)` after every refusal.

#### C25: The operator makes a group, asks the agent to put some cues in it, and presses Undo: the cues vanish with the group, and nothing says so

*§207.2 misses this case (the fault is older, since §159).* **Medium**. `src/wfg/engine/document/ShowDocument.cpp:2705`
(`bringBackItsPlace`), `ObjectUndo.cpp:140`.

**Why.** The Undo of a thing made takes that object out with whatever is inside it now. With one history that is only what
the same history had put in; with the agent's beside it, it can be the operator's own older cues. §207.2 mended the cue that
goes *back into* a group that is gone. This is the other half: a group that goes, with cues in it. `bringBackItsPlace` passes
over anything that has no parent, and the group is one; `validate` has nothing to say, since the show opens.

**To see it.** Five cues. *+ group*, "Act 2" (or wrap one cue). Ask the agent to move cues 2, 3 and 4 into it. Ctrl+Z, which
is what anyone presses to take the agent's work back.

**Evidence.** Run: `undo: undo applied`, `present after Undo: 1 0 0 0 1`, the show opens. The agent's steps are still listed
as standing and cannot be taken back (`changed-since ... was moved or deleted since`). Redo brings the cues back, until the
next edit: then `redo nothing-to-redo` and they are gone for good. The same for a cue list the operator made (three cues of
three gone), for `object.moveMany`, and for cues the agent *made* in the group, against BNR ("the operator's undo never takes
them back"). Nothing in the draft decides it: BNW speaks of a child added being removed "from wherever it is", not of what is
in it.

**Suggested fix.** In `moveHistory`, after the move, look in everything it took out of the show for cues whose last move
there was an agent's step: take those steps back first (as `takeBackWhatNoLongerFits` does), or refuse as BZS does, "the
agent has put cues in it since".

**Test.** `tests/AgentHistoryTests.cpp`: a group and a list, moved into and made in, one Undo; every cue from before is still
in exactly one list.

#### C26: The operator cuts a song, the agent cuts it again, the operator presses Undo: the song plays only the agent's last piece

*§200.7 (BYM) misses this case (older, since §159).* **Medium**. `src/wfg/engine/document/ShowDocument.cpp:2561`.

**Why.** The first cut makes two pieces, the whole song in two. A second makes one more out of them. Undo of the first takes
its two pieces away and leaves the third alone, which for a sound means "play this and nothing else". The show opens, so
nothing of the agent's is taken back and nothing is said. The other way round is right: `agent.undo` of the first cut is
refused `changed-since`.

**To see it.** A song of 10 s. Cut at 3 s. The agent cuts at 6 s. Ctrl+Z.

**Evidence.** Run: `[0-3] [3-6] [6-10]`, Undo applied, `[6-10]`. With the agent cutting out 6 to 8 s: `[8-10]`. With slices,
the operator's four and one split by the agent: `[3-4]`. With a middle piece removed by the agent after two cuts (no locked
sound): `[0-3]`, where the song went on to 10. Only looking at the waveform shows it. Two cuts both the operator's are undone
as they should.

**Suggested fix.** What a cue plays is its pieces together: an Undo that touches a cue's sections or slices when a later
agent's step touched the same cue's should take that step back with it, or be refused with the sentence. Ask `touchesThem` of
the cue, not only when the show does not open.

**Test.** `tests/AgentHistoryTests.cpp`: the four cases above; after Undo the pieces are those from before the operator's
cut, or the Undo is refused and nothing moved.

#### C27: The operator deletes an output, the agent adds or widens another, the operator presses Undo: two outputs are on the same channels of the interface

*§200.7 (BYM) misses this case (older, since §159).* **Medium**. `src/wfg/engine/document/ShowDocument.cpp:2803` (undo), `:1844`
(`undoAgentStep`), `:5145` (the layout writes).

**Why.** An output's first channel is worked out from all of them, and written on each when any changes. The Undo restores
those it had written and the agent's stands on the rest, so the list is half of one layout and half of the other. The reader
does not refuse that; `warnings()` calls it "the one that matters: the same interface channel summing two different mixes,
which nobody hears until the night", and believes the four layout commands can never make it.

**To see it.** Three stereo outputs. Delete the first. The agent adds a mix. Ctrl+Z.

**Evidence.** Run: `A:1-2 B:3-4 C:5-6 Mix 1:5-6`. Widened instead: `B:3-5 C:4-5`. By `agent.undo` too: the agent deletes an
output, the operator adds one, the agent's step is taken back from its list: `C:5-6 Mix 1:5-6`. Named inputs the same: `Input
3:2 Input 3:2`, two names on one microphone's channel. The warning is in `/godot/document/warnings`, which the window only
counts. Then the next edit of an output is refused, `bad-value`, *and has changed the show* (`changed: 1`): the patch is
written last and refuses the channel named twice.

**Suggested fix.** After any move of a history that touched an output or an input, work the layout out again (`applyLayout`'s
repacking, on no history), or count an overlap among the problems a move may not add to. And ask the patch before the first
write in `applyLayout`.

**Test.** `tests/AgentHistoryTests.cpp`: five orders of it (the operator deletes, widens or makes one, the agent makes,
widens or deletes one), no two outputs on one channel after Undo, Redo and `agent.undo`.

### Importing a Live set

#### C28: A song whose clip fades it out at its very end is silenced for good, or stopped, by the next GO that touches its bus, minutes before that end, and the report says nothing

*§206 and §207 miss this case (BZA). With a fader: older. With a switch: new with §207. That a send ends the sound without a
word: new with §207.* **Medium, and the first to mend.** `src/wfg/engine/import/AlsWalk.cpp:4441` (`settle`), `:3180`
(`place`), `:4083` (`shutByAFader`), `:4014`.

**Why.** After the scene that launches a sound, `settle` leaves the sound's own fader and sends where its clip's curve ENDS.
A later scene reads the mixer from there. A curve that ends at the bottom is then a shut fader (`place` sets `faderShut`), so
the sound is taken for silent: its level is faded to -120, or the way is not counted and the sound is stopped as the last
other way goes down. But the curve is a lane on the file, and the song is only a minute in. Nothing undoes it: the level row
stays at -120.

Shapes that do it, each run:
- a fade-in and a fade-out drawn on the song's own fader, the commonest drawing there is; a bus clip a minute in takes the
  bus 6 dB down: Live -6.0 dB, the show **-120** from that GO on;
- the same song, its bus or its track switched off for four seconds: silent for good, and the report says *"song" is faded
  back to its level* (both right at §206);
- the song's own send fades at its end, and the bus beside it is faded out: the sound is **stopped**, where Live plays on at
  0 dB. §206 said *ends in silence, as its clip draws it: no fade can lift that*; §207 says nothing;
- a fade-out on the fader and a send before the fader, a reverb opened on its bus: the GO is a memo, the reverb never comes;
- a loop that swells and dies at every pass (bottom, 0, bottom), its bus 6 dB down: silent for good. And one that pulses only
  its send into the reverb is stopped when its bus goes.

**To see it.** Any set with a clip whose volume envelope ends at the bottom at the clip's end, into a "track in" or a group,
and a scene that moves that bus while the clip plays.

**Evidence.** Run. In the model, of 2,000 sets where the sounds carry such curves, 104 wrong with nothing said (114 of 2,000
with groups and MIDI clips). And end to end with the product, on a set written for it: `wfg import-als` says *0 approximated,
0 not imported*, and `show.xml` holds in GO 2 `<Fade duration="0.05" name="bus down 6 - bus in" target="..."/>`, whose level
is the default, -120. To disprove it I looked for the older guard: the note *its lane ends in silence and this clip brings it
back* (`:3903`) cannot be reached this way, as `wanted` is silence too. The general line *each scene is read as fired once
the curves of the one before it are over* is not written either, since a lane makes no fade (`curvesSeen`).

**Suggested fix.** What a sound's own clip draws is on the cue's lane already, and where it ends is not where it is. For a
clip that does not loop, a move that lasts to the clip's end is only ever over when the sound is: leave its fader, for the
scenes after, where the curve rests before that last move. For a loop, at the value it holds longest. And whatever is chosen,
never silence or stop a sound because of its own curve's end without a line in the report. (I tried the short way in a copy,
reading such a term as 0 dB whenever it ends at the bottom: it mends these and breaks 3 to 12 in 1,500 of the sets whose
curve was over long before, so where the last move lies has to be asked.)

**Test.** `tests/AlsWalkTests.cpp`: the song above, and a kind in the six hundred sets whose sound fades at its clip's end
with scenes before it.

#### C29: A microphone or a bus that its clip switches off (or on) some seconds after the GO stays open (or silent) for good when the next GO comes before that second

*New with §207 (c9c935a, §200 and §206 get the end right).* **Medium.** `AlsWalk.cpp:3880`, with `:3829`, `:3859` and
`callOff` at `:3743`.

**Why.** The next scene's clip on that track ends the first one, so `callOff` stops the waiting *Mute* (BZB, right). If the
new clip holds the switch where the first was to leave it, `offBefore` already says off, `itTurns` is false, and the level is
not looked at: no fade is written. The rule that mends this for a fader (`isCutShort`, "a curve called off was taken for
finished, so the next clip wrote nothing") is inside the same `if` and never asked. Where the sound has another way out it is
right, since the sends are asked.

**To see it.** A mic track's first clip: activator on, off at second 8. Its second clip: activator off from the start. GO,
and GO again after five seconds.

**Evidence.** Run (a GO every five seconds): *Live -120.0, show 0.0* from the second GO to the end: GO 2 holds only `stop
fade:100:1:in`. The other way round, on at second 8 and held on by the next clip: *Live 0.0, show -120.0*, for a microphone
and for a file through a bus. The same sets with the fader in place of the switch are right, and a bus switched beside a dry
send is right. An open microphone nobody closes is the worse half.

**Suggested fix.** Open that `if` also when a flight of the level (`what` empty) or an unsettled level row is of one of the
switches pulled here, and let `forced` carry it.

**Test.** Beside "206 read again, 4" in `tests/AlsWalkTests.cpp`, with `Parameter::active`.

#### C30: A sound or a microphone with speakers of its own stays at full on them when its fader is taken down, if the other way out is a send before the fader, or is further up the chain

*§200.8 (import-1 of 2026-12-27) and §206's B4 miss these cases; the silence about it is new with §207.* **Medium.**
`AlsWalk.cpp:632` (`movedApart`), `:4008`.

**Why.** A direct out plays at the cue's level, so a fader that only the direct way crosses cannot be moved. `movedApart`
makes such a bus a mix, but asks only whether a track that feeds it *directly* has a send. Not asked: the track's own output
and its own send before the fader; the bus's own send before its fader; a track two buses or groups further down that has the
send. The note then says it is not there, but only `! launched`: for what comes with the GO that launches the sound, nothing
is written. Until §206 that microphone had the line *its own output to the interface carries 0 dB beside the cue's level*;
since §207 its curve is "loose" and the line is gone.

**To see it.** (a) A microphone wired to outputs 11/12, a reverb send before the fader, the clip it is fired with closes its
fader in four seconds. (b) A track with a reverb send, in a group, in a group wired to the distant speakers, and that outer
group faded out.

**Evidence.** Run ("direct"): (a) *Live -120.0, show 0.0*, no line in the report; (b) the same, said in a later GO (*this
move of its fader is not there*) and, in the GO that launches it, as *carries 0 dB beside the cue's level*; also with the
bus's own send before its fader. A bus between them switched off in the launching GO: nothing said. In the model, 175 of
3,000 sets with direct outs are wrong, nearly all said; 295 of 3,000 with groups, direct outs and a microphone, 14 of them
not.

**Suggested fix.** In `movedApart`, ask of every sound that goes through the bus (`waysFrom`), the track itself among them,
whether some way of it does not cross the moved fader or switch. And drop `! launched` from the note.

**Test.** The three sets, beside the case of import-1 of 2026-12-27.

#### C31: A clip whose gain and faders come to more than +12 dB is imported at +12 and every later move is reckoned from there, so it is up to 12 dB too quiet all night, and nothing is said

*§206.3 ("a send that would have to go over +12 dB is said") and §207's comment "what the cue cannot give is said, not hidden
by the clamp" cover the fades; the GO that launches the sound is not. Older.* **Medium.** `AlsWalk.cpp:2586`, `:2590`,
`:2600`, and for a send `:2785`.

Live's clip gain goes to +24 dB, and a quiet recording at +18 under a fader drawn down is an ordinary clip. `sound.levelDb`
is clamped without a note, and `stand.baseDb` is taken from the clamped number.

**To see it.** Clip gain +18, and the clip draws its own fader from -18 to -12: Live is at +6, well inside what a cue can do.

**Evidence.** Run : *Live 6.0, show 0.0* (level 12, lane -18 to -12), no line in the report. Gain +18, the bus later at -12:
*Live 6.0, show 0.0*. Two paths summed into one send over +12 are cut the same way in silence (13.9 heard as 12).

**Suggested fix.** Keep the level unclamped in `stand.baseDb`; where the lane is never at 0, put the difference on the lane
(level +6, lane -6 to 0); and write the line the fades write when it does not fit.

**Test.** `tests/AlsWalkTests.cpp`, and a gain over 0 dB in the six hundred sets, which have none.

#### C32: A sound whose bus is faded out is stopped for good though a later clip brings the bus back, when that rise is drawn past the clip's end

*§206's BZC and §207's BZX miss each other.* **Medium** (a sound lost, from a rarer shape). `AlsWalk.cpp:1369`
(`peakWithin`).

`peakWithin` looks at the points up to the clip's end and not at where the end cuts the slope between two. A bus clip of 16
beats whose curve goes from the bottom at beat 0 to 0 dB at beat 20 is at -14 dB when it ends, and is taken for one that
never rises. So `opens` and `comesBack` do not see it. It is the shape the draft itself met in Lazzi (a clip that ends at
beat 18, its curve drawn to beat 36).

**To see it.** Scene 1 a bed in a bus, scene 2 the bus to the bottom, scene 3 that rise.

**Evidence.** Run: GO 2's fade has *stop when done*, GO 3 moves a cue that has ended: *Live -14.0, show -120.0*, nothing
said. With the last point on the clip's end it is right. Also: the same rise on a bus saved shut is heard, but the report
says the sound *reaches no output ... silent*; and one set of 3,000 had a level 19 dB low for it.

**Suggested fix.** In `peakWithin`, when the last point lies past `end`, count the value at `end` too.

**Test.** Beside "206 read again, 10".

### MIDI, surfaces and the network

#### C33: Two like MIDI interfaces chosen in Show settings, the show saved, and one of them off at the next start: the other port's interface is taken without a word, and both ports stay on it for good

*§204.1 and §207.6 miss this case (the cause is older).* **Medium.** `src/wfg/engine/midi/PortBinder.h:41` (the identifier is
not written down during a session), `src/wfg/engine/Console.cpp:6242-6263` (it is, at the start only),
`src/wfg/engine/midi/PortBinder.cpp:335` (`lookedForBy` returns at once for a side with no identifier).

**Why.** A device picked in the window clears the identifier (`ShowSettingsWindow.cpp`, `commitDevice`) and the binder keeps
the one it matched in memory. §207.6 made that memory hold for the session. It is not in the show, so the next start goes by
the name alone, and "X" is whichever unit is listed first: Windows numbers two of a make anew at each look, which is §204.1's
own finding. What that start then writes down as P1's identifier is P2's unit. A side with no identifier is not held to
"never a device another port has" either, so P2 joins it. The comment in `commitDevice` says the engine writes a fresh
identifier "as soon as it binds"; it does not.

**To see it (Windows).** Two interfaces of one make. Show settings, MIDI: Port 1 on "X", Port 2 on "X-2". Both bound, right.
Save, quit. Unplug or switch off Port 1's. Start Go.dot, then plug it in. Start again any day after.

**Evidence.** Run on the model of the binder, u0 being Port 1's unit and u1 Port 2's:
```
before the restart:  P1 dead, '"X" is not here: the one this machine has is another of the same name, and the port "P2" is on it'   P2 on u1
restart, u0 out:     P1 on u1, bound, no problem, and u1's identifier written into the show    P2 'no MIDI device called "X-2"'
u0 plugged in:       P1 on u1   P2 on u1      both bound, no problem; nobody on u0
restart, both in:    P1 on u1   P2 on u1      and both identifiers now u1's
```
**On a Mac or Linux** the same cause gives a dead port: one interface, chosen today; a spare of the same model plugged in;
restart: `this machine has 2 devices called "X" and nothing says which one is meant`, where the port had played all day, and
the menu has two lines "X" that say the same thing. With everything plugged in at the first start after the choice, on
Windows, it goes right and the identifier is written. I looked for a write of the identifier on any other path (save, close,
autosave, an engine command): there is none. §207.6 records the case beside it as still so (an interface moved to another
socket while Go.dot runs: the show keeps the old place until it is chosen again); this is the choosing.

**Suggested fix.** Write the identifier when the tick thread takes what the binder matched (Console.cpp:10170), as an
engine's machine-local write of the two state rows (on no history, not dirtying), and take it into `handed`/`applied` as
`bindAll` does, so that it is not read as another wish. And hold a side with no identifier to the rule "never one that
another port is on by its identifier", unless somebody picked it.

**Test.** MidiTests, beside "TWO PORTS LOOKED FOR IN ONE PASS": a wish with a name and no identifier, another port on that
unit by its identifier. The written row: a served case, or the binder's own hand-over.

#### C34: A hub or a dock with two like MIDI interfaces moved to another USB socket: each port takes whichever unit comes up first, and the two can change places with nothing said

*§204.1 (BYY) misses this case; §207.6's "first port's" rule makes it.* **Medium.** `src/wfg/engine/midi/PortBinder.cpp:354`
(the name alone) and `:359-381` (the one of its make).

**Why.** BYY: "With two such, neither is guessed at" - counted for one port and two units. With two ports out, and the units
arriving one at a time, there is one candidate at each look, so the first port in the show's list takes it, and the second
the other. In one look on Windows, the name decides ("X" is not taken by anybody), and the names are numbered anew.
PortTable.h's own law is the other way: "A MIDI cue arriving at the wrong desk is worse than one that does not arrive".

**To see it.** Two like interfaces without serial numbers on a hub, a port on each, Go.dot running. Move the hub's plug to
another socket of the computer. The lighting port is on the synth's interface, or not, by the order in which they came up. Or
unplug both and put Port 2's back first, in another socket, then Port 1's in its own.

**Evidence.** Run on the model of the binder, under Windows' rules and a Mac's:
```
win, one at a time, P2's first:       P1 on u1 (P2's)   P2 on u0 (P1's)   both bound, no problem; still so after a restart, and written down
mac, the same:                        P1 on u1          P2 on u0          bound, no problem; after a restart both dead
mac, both in one look:                both dead, "2 devices called X and nothing says which one is meant" - so the answer hangs on whether they came in one look or in two
win, both in one look (5,1,0):        crossed, when the new numbering is the other way round
win/mac, P2's moved, P1's then back in its own socket (0,1,1 0,0,0):  P1 stays on P2's unit although the identifier the show has for it is here; P2 dead, its unit taken. Only a restart mends it
```
Both back in their own sockets, in any order: right, on both. The test "TWO PORTS LOOKED FOR IN ONE PASS" pins the first step
(one unit for two ports is the first port's), for a start with one of two on; no written decision says so, and it was asked
only that they should not both open it. On Linux two like units behind a hub cannot be told apart at all, which the header
says.

**Suggested fix.** Where more than one port of the show is without its own device and asks for that make, guess for none of
them, and say so ("two ports could be this one's: pick it in each port's menu"); on Windows, count by make and not by the
name. And a port that is on a unit by a guess goes back when the identifier the show has for it is listed again.

**Test.** MidiTests, same case, with the places passed in: two ports out, one unit, then the other.

#### C35: A MIDI controller with feedback switched on after Go.dot, or whose cable was out, is never sent where its values are

*Older; the neighbour of §207.6's "a bound fader whose cable was out picks its value up again".* **Medium** (a motor fader
with pickup off pulls its level to where it stands at the first touch). `src/wfg/engine/Console.cpp:10180-10200`,
`src/wfg/engine/binding/BindingBridge.cpp:546` (`sendFeedback`).

**Why.** (a) `sendFeedback` notes a value as sent before it knows, and does not read what the sink answers. A port with no
device takes nothing, and the value is never sent again until it changes. When the port is open again serve tells the
surfaces, which are painted whole, and the tree; the bindings are told only when an input has *gone*. ARC: a control "is sent
its target's value ... once more when it comes alive". (b) The same place, the other way: a port put on another device in
Show settings is closed and opened in one pass and comes back with its input open, so `inputClosed` is not called, and
§200.5's and §207.6's mends do not happen.

**To see it.** (a) A BCF2000 or the like, a binding with *Feedback* on for a level. Start Go.dot, then switch the controller
on: its faders stay where they fell and its rings dark. Or pull its USB cable, move the level in the window, plug it in. (b)
Put the port on another controller while the show runs, and touch its fader.

**Evidence.** Run (the bridge with a sink that refuses while "unplugged", as MidiSender does):
```
cable out and back, level moved to -20 meanwhile:  lost 1, sent in five seconds after the cable is back: 0
cable out and back, nothing moved:                 sent after: 0
switched on after Go.dot:                          lost 1, sent after it came on: 0
another device on the open port, fader standing low, touched once:  level 0.03 dB -> -96.4 dB   (told `inputClosed`: stays at 0.03)
a pedal that latches, left at 127, then the other device's first press: no command (a GO missed in the same way)
```
That serve tells the bridge nothing else is read: `bindingBridge` has no other call about ports in Console.cpp.

**Suggested fix.** One call from the same loop for every port that was opened again, `portReopened (id)`: what `inputClosed`
does, and `sent.reset()` of each binding on that port. Called only when the side was really reopened, so a kept side is left
alone.

**Test.** BindingTests, beside "feedback sends a control where its value is".

### Pictures, sound files and plugins

#### C36: The only output switched on, its projector gone and a spare of the model there: "to use it, switch this output off and on" does nothing, however often it is done. And an output switched off because it covered the desktop covers it again

*New with §207.3 (BZG, BZH).* **Medium**. `src/wfg/engine/video/Displays.cpp:392` (`remember`), `:654` (the sentence);
`src/wfg/engine/video/VideoHost.cpp:204` and `:822`; `src/wfg/engine/video/VideoRenderChild.cpp:4746-4753`.

**Why.** With no output, input or insert switched on, and the Video monitor window shut, `wantRenderer` is false and the host
stops the renderer within 50 ms. Switched on again, a new renderer is started. Since BZH it is told by `remember` which
display the output had, and nothing else: that it was dark and then switched off (`askedAgain`), that it had opened over the
desktop (`overDesktop`), that it was a guess (`guessed`) were all in the renderer that stopped. So:
- dark, off, on: it remembers the display that is gone, takes the spare for one that was beside it, and stays dark with the
  same advice. Before §207 the new renderer went by the name and the picture came up.
- over the desktop, because its own monitor was off and the desk's is of the same model: switched off to uncover GO, its own
  switched on, and the output on again. It goes back over the desktop, and BYX no longer moves it.

**To see it.** One output on "EPSON PJ", two EPSON plugged in (a main and a spare). Unplug the main. The output goes dark
with the advice. Switch it off and on: dark, the same sentence. Picking "EPSON PJ" in the Display list does nothing either,
the value being the same (`sameOutputs`). What works: choosing *(none)* and then EPSON PJ, or opening the Video monitor
first. With a second output switched on, the advice works.

**Evidence.** Run, in two halves. `DisplaySeats` told what `bind` tells it:
```
its projector goes        : dark | its display is gone; the EPSON PJ that is here is another one - to use it, switch this output off and on
off, on, renderer kept    : s2 called EPSON PJ
off, on, renderer anew 1  : dark | (the same sentence)      ... 2, 3: the same
opened (own monitor off)  : d2 called DELL (MAIN)
kept renderer, on again   : d1 called DELL
renderer anew, on again   : d2 called DELL #2 (MAIN) | it is on the DELL #2 now; choose that one for it ...
```
and a real `VideoHost` with the fixture's one output: "the only output off: renderer 'stopped' after 80 ms", then 'starting'
when it is on again. In the model check (the stop of the renderer included) the advice failed about 27 700 times in 44 800;
with the renderer kept, 6 times in 43 000. Not seen with real displays: here JUCE gives every Linux display a name of its
own. Checked for a guard: none; the existing test of the advice (A9) and the one of `remember` never meet.

**Suggested fix.** A renderer stopped because nothing is on is not one that died: when `wanted` falls for that reason, the
host clears `display` and `unit` in the region of an output that is dark or that was found over the desktop, so that the next
renderer goes by the name. Or carry the three flags in the region beside `unit`.

**Test.** `tests/VideoHostTests.cpp`, beside "left dark, switched off and on, it takes the one that is there (A9)": the same
with `remember` between the off and the on; and the over-the-desktop case.

#### C37: A change made in a plugin's window on a full disk is said to be kept, in a file of nought bytes; and once there is room, the same change is still not written

*§200.4 (audio-7) and §207.6 miss this case.* **Medium**. `src/wfg/engine/plugin/PluginEditorChild.cpp:772-787` (`writeState`).

**Why.** `writeState` believes `juce::File::replaceWithData`. In the pinned JUCE that function throws the result of its own
write away and answers whether the temporary file could be moved (`juce_File.cpp:777-786`). On a full disk the file is made,
nothing goes into it, it is moved, and the answer is yes, on every system. So there is no warning in the title, nothing is
owed, and the cue is given the name of an empty file. The name is the hash of the state, and `writeState` takes a file that
exists for written: it is never mended. The next time the cue is armed or picked, the plugin is given an empty state.
§200.4's mends cover a folder that cannot be written, not the disk that fills, which audio-7 named as a cause.

**To see it.** The show on a disk with no room. Load an impulse response in cue A's reverb window, wait two seconds. No "Not
kept". Pick another cue and come back: it is gone.

**Evidence.** Run with the real helper process on a full 1 MB disk:
```
said KEPT for FX000001 as state/PG7N0001-bea579caa9c26d01.state: 0 bytes on the disk
with room again, the same change again: kept as state/PG7N0001-bea579caa9c26d01.state: 0 bytes
```

**Suggested fix.** In `writeState`: write through a `FileOutputStream`, flush, and ask the file's size, as `WholeFile.h`
does; and take a file that exists for written only when its size is the state's. The other users of `replaceWithData`
(`process/ScriptEditing.cpp:114`, `tree/MountFetcher.cpp:218`, `tree/PresetScanner.cpp:128`, `audio/MediaAnalyser.cpp:95`)
have the same hole.

**Test.** `tests/EditorHelperTests.cpp`, beside audio-7's: a file of nought bytes already there under the state's name is
written again. (A full disk needs a mount, which CI on Linux can have.)

#### C38: On Linux, "Save as" with its sounds, a frozen edit, an imported set's files and the missing files found again are cut short by a full disk, or by a stick that takes no file over 4 GB, and said to be copied

*§207.6 misses this case (04-sound 4: "a render of an edit, and a file copied in").* **Medium**, Linux only.
`src/wfg/engine/document/Bundle.cpp:1467` (`carryMedia`); `src/wfg/engine/audio/EditRenderer.cpp:916` (the freeze);
`src/wfg/engine/import/ImportCommon.cpp:376`; `src/wfg/client/ui/Client.cpp:6562`;
`src/wfg/engine/video/ShowFonts.cpp:154,474`.

**Why.** All of them believe `juce::File::copyFileTo`. macOS and Windows ask the system to copy, and it says. On Linux JUCE
copies in a loop that looks at no write, and compares what it READ with the size of the source
(`juce_CommonFile_linux.cpp:38`, `OutputStream::writeFromInputStream`): always equal. The mend went into the render and the
window's own copier, and not the copies beside them. The importer even deletes a file "cut short, on a full disk say" (B148),
which never happens there. After a freeze the cue's file is swapped to the short copy.

**To see it.** On Linux, File > Save as with its sounds, onto a stick with less room than the sounds need. No problem is
said. At the venue the last sounds stop part of the way.

**Evidence.** Run, a 1 MB disk and a file of 3 000 000 bytes:
```
Save as with its sounds: 0 problem(s) said; rain.wav is 1048576 bytes of 3000000 in the copy
juce::File::copyFileTo says done; the file has 1048576 bytes
```
The freeze, the importer and the found files: read only, the same call and no look at the size after it.

**Suggested fix.** One `copyWhole (from, to)` beside `holdsFrames` in `WholeFile.h`: `copyFileTo`, and then `to.getSize() ==
from.getSize()`, else delete it and say no. Used by the six.

**Test.** `tests/` beside `carryMedia`'s, on Linux, with a small tmpfs or `RLIMIT_FSIZE` in a process of its own.

#### C39: One looped HAP movie shown by two cues on two canvases: at every loop point the first cue's projector goes black

*§200.3 (gpu-1) misses this case.* **Medium**. `src/wfg/engine/video/render/Painter.cpp:632` (`HeldMovie::lastLayer`),
`:687-711`.

**Why.** What a layer goes on showing at the jump back to a Range's in point is kept once per FILE, with the layer it was
last drawn for. Two cues on the same movie are drawn one after the other in every refresh, so the slot always names the
second. At the jump the first finds another's name and draws nothing until the in point's frame has been read: a refresh or
more, at each loop. The monitor's own mend (`LastFrames`, §207.6) keeps one per layer and shows both, so the projector and
the monitor differ.

**To see it.** Two canvases, a projector each. Two video cues on the same HAP file, each with a Range from 2 to 4 s and
endless passes, fired together by a scene. The first canvas flashes black every two seconds.

**Evidence.** Run on llvmpipe with the real `Painter`:
```
playing                            projector 1 FF0000, projector 2 FF0000 | the monitor: picture, picture
the in point's frame not read yet  projector 1 000000, projector 2 FF0000 | the monitor: picture, picture
```
A loop over the whole file is not touched: the store reads ahead round its end. Two cues on one file at different places
share one playhead, which is written down (§91) and not this.

**Suggested fix.** Whose it was: a set of the layers drawn from the frame on the device, in place of one name. Both showed
that frame, so both may go on showing it. Cleared when a layer is not drawn in a pass.

**Test.** `tests/VideoGpuTests.cpp`, in the case for gpu-1: a second layer of the same file on a second canvas.

### The window and the web page

#### C40: On the page, somebody typing a cue's name is thrown out of the box when that cue changes elsewhere, and the next space they type is GO

*Older. §207.8's second reading mended this in the window and not on the page.* **Medium.**
`clients/console/views/inspector.js:1152` (signature), `:1169` (`pane.innerHTML`), also `:994`, `:1076`, `:1119` and `:1140`.

**Why.** The panel is rebuilt whole when its signature changes, and a group's `mode` and every field's address are in the
signature; or when the cue is deleted. The box with the keyboard is destroyed, the focus falls to the page, and there Space
is GO and F flags. The window carries its open box over the same rebuild (`InspectorComponent::openBox` / `openAgain`, whose
comment names exactly this: "a Space is GO").

**To see it.** Two pages on one show. In the first, pick a group and start typing its name, "The end of it all". While it is
being typed, in the second choose another mode for that group.

**Evidence.** Run on the real engine: `mode now timeline focus: BODY`; after typing on, the name is "The end", the standby
went B3N8R5TW -> E4GP6QSC, a sound started, and the group was flagged by the "f" of "of". With the cue deleted elsewhere
instead: standby E4GP6QSC -> MEMAAAA1. To disprove: no guard keeps a pane holding the focus from being rebuilt; the draft
records no decision.

**Limits.** It needs a second hand on the same cue (window, page, agent, surface).

**Suggested fix.** Before `innerHTML`, keep the focused box's address, text, caret and `dirty`/`before`, and put them back on
the same address; where the address is gone, leave the keyboard on something that takes no keys until the next click.

**Test.** `tests/console/views.test.mjs`.

#### C41: An output's trim typed or pasted with a real minus sign (−6, or –6) is written as +6 dB

*Older. 0.2.17's mend ("a typed level that lost its minus", spatcore's `typed::number`) misses this reader.* **Medium** (an
output 12 dB louder than asked; the entry is uncommon). `src/wfg/client/ui/ShowSettingsWindow.cpp:1150-1151`.

**Why.** The trim cell does not use `spatcore::ui::typed::number`, as the faders beside it do, but `retainCharacters
("+-.0123456789")`, which throws away U+2212 and U+2013 and keeps the 6. Every other reader met accepts them or refuses them
(`withPoint`/`typedNumber`, `levelFrom`, `gainTyped`, the page's `typedNumber`). The matrix's per-output trims go through the
same line.

**To see it.** Show settings > Outputs, click a trim, paste "−6" from a document (or type Option+hyphen on a Mac), Return.

**Evidence.** Run: `-6 -> -6`, `−6 -> node.set .../trim 6`, `–6 -> 6`, `- 6 -> -6`, `-3,5 dB -> -3.5`. The row's range is
-120..12, so the engine takes +6.

**Suggested fix.** Read it with `spatcore::ui::typed::number`, and write nothing when it reads none.

**Test.** `TypedBoxUiTests` or `ShowSettingsUiTests`.

#### C42: On the page, a time typed in a playing cue's seek box and then Space: GO goes, and the seek is sent later, when the box is next left, so the sound jumps then

*§207.9 misses this case ("What is typed is written before a GO from the space bar, as it is before one from a finger").*
**Medium.** `clients/console/gestures/keys.js:266` and `:279`, `clients/console/gestures/fields.js:40`.

**Why.** A seek box says `data-time`, so Space in it is GO. But what goes first is asked of `dataset.dirty`, which the
`input` listener sets only on boxes with `data-set`; a seek box has `data-seek`. Nothing is written, the text stays, and the
browser's `change` sends it as the focus leaves. By finger or mouse the order is right: the box is left before the GO.

**To see it.** Play a long sound, type `1:30` in its seek box, press Space, and two seconds (or two minutes) later click any
row.

**Evidence.** Run on the real engine: position 0.66 before, 1.36 after the GO, then `a row clicked 2 s later: position 90.4`.
The packets: Space: `go` alone; the row: `run/seek R1 90`, then the aim.

**Suggested fix.** On Space, a seek box holding something is settled too: sent before the GO as a finger's is (or emptied, if
a seek nobody confirmed should not go).

**Test.** `tests/console/keys.test.mjs`.

#### C43: On the page, Doh! (F9) and Pause (F8) do nothing while a box has the keyboard, and a GO from a number box leaves it there

*Older (A74, BDF), made easier to meet by §207.9, whose GO from a number box keeps the keyboard in it.* **Medium** (Doh! has
a time window, and the key does nothing with nothing said). `clients/console/gestures/keys.js:274` returns before `:287` (F8)
and `:301` (F9).

**Why.** `wantsTheKeys(held) && !menuAccelerator && !spaceIsGo` returns for every other key. No text box has a use for F8 or
F9 (the draft says of F9 "no text editing reaches it"), and the window answers both from an open box.

**To see it.** Type a level, press Space (GO), see it was too early, press F9.

**Evidence.** Run on the real engine: `F9 in the box: standby E4GP6QSC (no refusal)`, `F8 in the box: paused false`; after
Esc, `F8 outside: paused true`, `F9 outside: standby B3N8R5TW`. The window: `box open: F9 -> 1 Doh!, F8 -> 1 pause, box still
open 1`. The page's hint line names Space and Esc, and says nothing of these two. The buttons still work.

**Suggested fix.** Answer F8 and F9 before the guard (not during a composition).

**Test.** `tests/console/keys.test.mjs`.

### A device that is two machines

#### C44: A cue that waits to be verified when a processor's backup takes over goes on asking the machine that died, and fails

*New with §208: CAB says what is asked is the leader.* **Medium** (the list is held for the cue's whole patience, five
seconds unless it says otherwise, at the moment of a takeover). `src/wfg/engine/cue/Runner.cpp:18007` and `:17841` (the host
is copied as the cue fires), `:20186` and `:20000` (the copy is asked every tick).

**Why.** The job keeps the address it was given when the message left, and every later question is put there. `MountLeaders`
turns the declaration in the mount table, which these questions do not read again. A device asked by a message (`get`,
`notify`) is right: that road takes its destination anew each time. The second line is a scene on standby reading what the
desk holds before a pre-send: it times out too and the scene reads `partial`.

**To see it.** WFS-DIY as a main and a backup, a cue on it with *Wait: verified*. GO, and the main dies in that second. The
backup, which heard the write, holds the value and would say so.

**Evidence.** Run, with the rig of `VerifiedCueTests` and two scripted devices: the cue waiting when the second host began to
lead: `failed timeout` after the whole of its patience (3,002 ticks for 60 s); the same cue fired again after: `done` in 4
ticks.

**Suggested fix.** Ask `mounts->declarationOf (job.mountId)` for the address at each question, and drop `OscJob::host` and
`queryPort`. The same then holds for a device whose address is retyped while a cue waits.

**Test.** `tests/VerifiedCueTests.cpp`: the case above, and a pre-send.

## Low

### Cues, stops and fades

#### C45: A cue's own key is still pushed out by a flood of messages

*§207.4 does not do what it says.* **Low.** `src/wfg/engine/command/EventQueue.cpp:46`.

**Why.** The mend keeps `go.from`. That is what a MIDI or OSC binding sends. A key given to a cue sends `trigger.fire`, from
the window (`client/ui/Client.cpp:1124`) and from a Stream Deck (`client/model/DeckPresses.cpp:58`,
`engine/surface/DeckBridge.cpp:787`); that command's own text says a key's is "a GO from its cue". It is not in the list, and
nor are `cue.fire`, which A5's case was about, or `run.stop` and `run.kill`, the pane's stops, though the comment says "the
stops".

**To see it.** A network sender floods while the tick is late (4,096 waiting); press the cue's key before or during it.

**Evidence.** Run, the real queue: "go ... kept", "go.from ... kept", "trigger.fire from the window, then a flood of 4106:
LOST", "cue.fire ... LOST", "run.stop ... LOST", "run.kill ... LOST".

**Suggested fix.** Keep `trigger.fire`, `run.stop` and `run.kill` too; the bound of twice the cap still holds a sender
flooding those.

**Test.** `tests/CommandTests.cpp`, the flood case, with the event `gesture::fireTrigger` makes.

#### C46: On a following backup, a cue sent ahead to a slow device fails as "disagreed" where the main's is verified

*New with §207.4's second reading (the questions counted).* **Low.** `Runner.cpp:20134` and `:19998`.

**Why.** Asked again every half second, a device slower than that gives its old value twice. The main passes over as many
such answers as it has questions out. A following backup asks nothing (`askTarget` is false under the hold), so its count
stays at nought, and both of the main's answers reach it in the stream. It takes the second for the device's answer to the
write.

**Evidence.** Run, the mend's own test with the runner held and following: "the main: ... second answer (old value again):
cue playing; third answer: cue done"; "the following backup: ... second answer (old value again): cue failed disagreed". The
engine's own records are applied on a backup and its hooks run (`pair/Follow.cpp:65`). Two whole machines were not run. Only
a device answering in more than half a second shows it; the message itself is the main's and is right.

**Suggested fix.** On a machine that is answered from elsewhere, pass over an answer equal to what was there before the write
while the main's may still be coming (for one `askAgain` period), or count a question for each half second waited as the main
does.

**Test.** `tests/NetworkCueTests.cpp`, that case, held.

### Load to time, scrubbing and Doh!

#### C47: A song that starts on the bar is off the beat grid after a load, and after a Doh! once it was heard

*§200.1 (cue-6 of 2026-12-27) misses this case.* **Low**. `Runner.cpp:10960` (`quantiseLaunch`, called by a fire and never by
a seat).

**Evidence.** Run: played, the next "bar" cue lands 1.00 bar after the song's top; loaded, `grid live 0`, it starts at once
(1.91 bars); Doh! after the song was heard and GO, the bars are counted from the resume (1.54 bars).

**Test.** GoTests "beat grid:".

#### C48: A movie whose ranges come back to the same piece, loaded in the last one, plays the whole list again

*New with §207 (`seatMovie`).* **Low**. `Runner.cpp:4328`, `landingAmong` (`Runner.cpp:131`).

**Why.** The plan's range is written on the job, then `seekMovie` looks for the first range holding that second.

**Evidence.** Run: ranges 0-10, 20-30, 0-10, loaded at 25 s: the plan says range 2, the movie plays range 0, and is in range
1 nine seconds on; it should have ended at five. A sound is placed right.

**Test.** VideoTests.

#### C49: A movie an earlier GO left up (last frame held, or going round for ever) goes black at the load, until the GO

*§207.4 (BZU) misses this case.* **Low**. `Runner.cpp:3267`. A still stays up.

**Evidence.** Run: loaded, `removed 1`; back at the GO.

**Suggested fix.** Keep it up where the plan has it at the same place.

**Test.** VideoTests, beside "a load leaves a picture from an earlier step up".

#### C50: Small differences in where a scene is

*Older, but for the second.* **Low**. All run.
- A switched-off member's pre-wait and post-wait are counted in an automatic sequence (`ShowWalk.h:571`): Song C came 4 s
  after the GO when played, and 9 s when scrubbed.
- A stop cue that fades, aimed at something already over, takes no time when played and its whole fade in the walk
  (`ShowWalk.h:790`, new with 01-cues 16): what follows is up to that much out.
- In a scene that plays once, the post-wait of the last member is lost by a scrub or a load into it (the rounds have it,
  `Solver.cpp:2099`): the scene ended 1.7 s early.
- A stop fired while its target is still in its pre-wait cancels it when played; loaded, the bed is back (`endedIn`).

#### C51: Two ways a loaded cue does not play from where it says

*Older (§117).* **Low**. Run.
- Fired by name or by a trigger instead of GO, a loaded scene starts from its top with its sounds armed at the loaded second
  (One from 30 s, Two two seconds later from 28 s); a GO then launches them again.
- A cue fired tonight and loaded past its end: the panel has "loaded at 30", nothing is held, and the GO plays it from its
  top. Never fired, it is over.

### Main and backup

#### C52: A scene running twice on the main runs once on the backup, for good

*Older.* **Low**. `src/wfg/engine/cue/RunnerSeat.cpp:1026-1030` (`runFor` by cue) and `seatPlan`'s.

A scene may be fired again while it runs, and both runs play. The seat names the runs by their cue, so the second is not
made, with its sounds and pictures. It is said ("cue Group 17 is running on the main, not here", on both screens), but the
*Realign* the alarm asks for does not mend it.

**Evidence.** Run: 11 of the first 170 random shows, all with one scene, or a film in it, going twice; none once the
generator stopped doing that.

**Suggested fix.** In `seatPlan` for a seat, key by run and not by cue; or say that Realign will not do it.

**Test.** SeatTests, a timeline scene fired twice, then a seat.

#### C53: Both machines sending, one of them loses its sound interface or has its audio settings applied: from then on the other's GO and Esc reach it that much later

*§200.2 (drift) and BZK miss this case; older.* **Low** (rare state, and the alarm already asks to choose).
`src/wfg/engine/Console.cpp:8258-8283`; `pair/Follow.cpp`, `tickOffsetMapped`.

**Why.** An outage holds the tick count, and the slot offset was measured before it. For a follower the clock map moves the
offset; the map is made only when the seat is `following`. With both sending nothing moves it, and a command of the other's
waits for a slot that is as far off as the outage was long.

**Evidence.** Run (`pair::Follower` alone): before, a GO went in after 1 tick; after five seconds of outage here, a GO and an
Esc each **after 251 ticks**. The serve's part is read only.

**Suggested fix.** With both sending, after a frozen stretch, measure the offset again (`provisional`), or submit at once
what is more than a second ahead of its slot.

**Test.** FollowTests, beside 02-pair F8's.

#### C54: A list loaded to a time, then any seat of the backup (Realign, or the one it asks for by itself): the next GO plays under another name there

*§200.2's own realign (BYC) and BZJ miss this case; older (§117).* **Low**. `src/wfg/engine/cue/RunnerSeat.cpp:880-895`
(`holdings` not touched); `Runner.cpp:4353`.

The seat removes the runs the load had made ready and keeps the record of the load. The GO then makes the sound afresh at the
right second, under a name of its own. What is later said of the main's run by its name, a stop or a level, finds nothing on
the backup (read, not run). That a *joining* backup does not know of the load is written down (BCR); this is one that did.

**Evidence.** Run: left alone, both play the same run and agree; realigned while loaded, "main playing W3KV6JNM at 31.12,
backup playing JSKMDN6D at 31.10, check 'cue Solo is running on the main, not here'". One more Realign mends it.

**Suggested fix.** Keep the held runs (they are this machine's own, as the standby's are), or rebuild the hold from the plan
after the seat.

**Test.** SeatTests.

#### C55: A backup that joins while a microphone is being faded out has it open at full until the fade is over, and then cuts it

*§207.5 misses this case.* **Low**. `src/wfg/engine/cue/RunnerSeat.cpp:1694-1712`; `Runner.cpp:9001-9013, 10690-10698`.

A microphone is faded at its gate, by `shutLive`, and its level stays. The seat carries the level's job alone, and the
microphone is opened afresh.

**Evidence.** Run (the mic fixture): an 8 s fade, joined 2 s in: the main's gate closed once "over 8 s"; the backup's opened
once and never closed, `ownLevel` 0, state `stopping`, check ''.

**Suggested fix.** After the launch of a seated mic whose job stops it, `shutLive` for what is left.

**Test.** SeatTests with a player that records the gate.

#### C56: A scene scrubbed into its own closing fade, a backup joins, and the hand moves out of the fade again: the scene plays on at -90 dB on the backup

*New with §207.4 (its `levelBeforeOwnFade` is not in the position).* **Low** (rare). `src/wfg/engine/cue/Runner.cpp:5676,
5736`; `RunnerSeat.cpp`, the runs' fields.

**Evidence.** Run: there from the start, "out of it main playing 0 dB, backup playing 0 dB"; joined inside the fade, "main
playing 0 dB, **backup playing -90 dB**; check ''". Nobody is told, since the check does not compare levels.

**Suggested fix.** In the seat, a scene's level before its own fade from the fade job's `fromDb`, or nought, as `seatPlan`
has it after a load.

**Test.** SeatTests.

#### C57: A main on 0.2.12 and a backup on 0.2.13 or later: the backup says "taking the other machine's position" for the whole evening

*Older; §207.5's two-second mend knows it and says nothing.* **Low**. `src/wfg/engine/pair/Follow.cpp:583-588`
(`seatsDropped()` is read by nobody); `Console.cpp:10014`.

A position of another format is dropped before it is a record, so §58's "a position that cannot be read is said" does not
happen; nothing is seated and nothing compared.

**Evidence.** Run: format 4 handed to a follower, a minute later: seats 0, dropped 1, `differs` '', alarm "Following, and
taking the other machine's position." Not run with a real 0.2.12.

**Suggested fix.** `inStep.recordDiffered` and clear `seatAsked` when `seatsDropped()` moves, saying the two are not the same
version.

**Test.** FollowTests and the alarm.

#### C58: A backup that has just joined does not know which of a device's two machines leads, for up to ten seconds

*§208 misses this case.* **Low**. `src/wfg/engine/pair/Position.h` (no line for it); `tree/Mount.h:455`.

`MountLeaders` is outside the show and outside the position, so a joining backup, or a main started again, asks the first
host. Writes go to both, so no cue is lost. The processor says `mount.pair` every ten seconds and the record is streamed,
which puts it right. Only a take-over inside that time, with the processor's first machine dead, has a *verified* cue ask the
dead one. Read only.

**Suggested fix.** Nothing, or a `count` line of a cause nobody uses, as the agent's steps ride, which older builds pass
over. A new word would be refused by them with the whole position.

### The document and Undo

#### C59: The operator undoes their own value under the agent's, then takes the agent's back from its list: the value the operator had undone comes back

*§200.7 (BYL) misses this case.* **Low**. `src/wfg/engine/document/ShowDocument.cpp:1813` (`moveAgentStep`).

**Why.** An agent's step puts back what it found when it was made. The operator's value that it found has been undone since
(or was not there and has been redone), and nothing tells the step.

**To see it.** A send at 0 dB. The operator sets -20. The agent sets -6. Ctrl+Z: still -6, as BNR wants. So the operator
takes the agent's step back in its list.

**Evidence.** Run: `-20`, with `Undo left: 0`. Everything has been undone and the send is at -20. The other order (set, Undo,
the agent sets, Redo, the agent's taken back) gives 0 where the operator's redone -20 should stand. The fuzz found it (`VALUE
after agent.undo`).

**Suggested fix.** When an operator's Undo or Redo passes under a standing value of the agent's (`standingThrough` already
finds them), note what the row would have held, and have `agent.undo` put that back.

**Test.** `tests/AgentHistoryTests.cpp`, the case "an undo or a redo of what the operator wrote", with `undoAgentStep` at the
end of each.

#### C60: A cue the operator had dragged out of a group vanishes at Undo once the agent has made a hundred steps since it deleted that group; and a cue the agent deleted comes back at Undo, then Redo

*§207.2 (BZS) misses this case; the second half older.* **Low**. `src/wfg/engine/document/ShowDocument.cpp:2722` (`if (step ==
agentHistory.rend()) continue;`).

**Why.** BZS says such an Undo does nothing when the step that took the group away "is off the list of a hundred". The code
takes a missing step for "not the agent's doing" and lets the Undo stand, with the cue in a group that is nowhere. The second
half is `ChildAdded` and `ChildRemoved` again (C24).

**Evidence.** Run: `inner in the show before Undo: 1`, `undo applied`, `inner in the show after Undo: 0`, no word. Redo
brings it back. And a cue the operator dragged and the agent then deleted is in the show again after Undo; one the operator
made and the agent deleted is back after Undo, Redo; the agent's deletion is still listed as standing and can no longer be
taken back.

**Suggested fix.** If a child was in the show before the move and is under a parent that is not after it, refuse, whoever did
it, unless the same move took that parent out.

**Test.** `tests/AgentHistoryTests.cpp`: the existing "dragged out of a group the agent has deleted since", with 101 notes
after the deletion.

#### C61: On a pair, a value typed again at its default after the backup took the main's show makes the next Undo do two different things

*Older (RD.10).* **Low**. `src/wfg/engine/document/ShowDocument.cpp:3699`.

**Why.** A value at its default is left out of the text. On the main it is there, written; on a backup that read the text it
is absent. Writing the default again is no change on the main and "a property added" on the backup, so a step of undo exists
there and not here. Both steps can have one name, `node.set`, so the record does not tell them apart.

**Evidence.** Run: level -3, then 0; the backup takes the show; 0 typed again; Undo: `main -3  backup 0`, both recorded
`node.set`. Also `bus.width` to the width it has. With the rows copied as they stand, and not by text, the fuzz found no
difference. `pair/showDiffers` will say that the shows differ.

**Suggested fix.** In `setAttribute` and `writeOwned`, a value that is the row's present one, an absent default included, is
no write.

**Test.** `tests/SameShowTests.cpp` or `tests/UndoTests.cpp`.

#### C62: With a WFS-DIY pair on the network, a fader dragged while it says every ten seconds that it is one of two takes two Undos

*New with §208.* **Low**. `src/wfg/engine/cue/UndoStep.cpp:129`, `src/wfg/engine/tree/AuthoringCommands.cpp:570`.

**Why.** `mount.pair` is applied as an edit by somebody: it begins a step, and the drag in progress is cut there, though it
writes nothing. RD.6 mended just this for what the engine says by itself (`beginEngineEdit`: nothing begun until something is
written). A declare came on a reconnection; this comes every ten seconds all evening. A hold of two hands is cut the same
way.

**Evidence.** Run: a drag to -20 with one `mount.pair` in it that moves nothing: `Undo gives -11, steps left 1`; without it,
0.

**Suggested fix.** Send `mount.pair` and `mount.declare` the way `beginEngineEdit` goes.

**Test.** `tests/UndoTests.cpp`, beside the RD.6 cases.

#### C63: A pool whose member has been locked to a movie since cannot be dissolved, and the refusal leaves it half dissolved

*Older (§168).* **Low**. `src/wfg/engine/document/ShowDocument.cpp:9019` (`unpoolCue`, `dissolvePool`).

**Why.** The members are moved out one at a time and the second is refused (a sound locked to a movie that is not in the
bank), with the first already out. Locking a pool's member is not refused.

**Evidence.** Run, no agent in it: `unpool the pool: bad-address, changed 1`, B out, a pool of one left with A in it. Opens.
The refusal reads as if nothing had happened.

**Suggested fix.** Ask `samplerRefuses` of every member before the first moves, or put back what moved.

**Test.** `tests/UndoTests.cpp`, beside the pools.

### Importing a Live set

#### C64: A ramp cut by its clip's end is a jump on an EQ, and is never sent at all on a controller that goes outside

*§206's BZC misses these two.* **Low.** `AlsWalk.cpp:1724` (EQ), `:4793` (controller).

The value of an EQ move cut by the clip's end was mended in §207, and not its time: `lastOfEq` is the last point *before* the
end. And a MIDI clip's curve on a controller the set maps nowhere leaves out any stretch whose second point lies past the
end.

**Evidence.** Run. EQ gain 0 to -12 dB over 36 beats in a clip of 18: *-6.000 over 0.05 s*, where Live takes nine seconds. CC
30 from 0 to 127 over 36 beats in a clip of 18: one cue, *0->0*, where Live sends 0 to 63 in nine seconds; the report says it
is *sent out as a MIDI cue*.

**Suggested fix.** `lastOfEq = end` where `cut`; and send the piece as far as `lastBeat`, with `envelopeValue (envelope,
lastBeat)`.

**Test.** `tests/AlsWalkTests.cpp`.

#### C65: A scene that sets a bus before anything plays through it makes no GO, so every press after it is one early

*§207's BZW ("so the night keeps its press") misses this case. Older.* **Low.** `AlsWalk.cpp:5013`.

`step.still` is set only where a sound playing goes through what the clip moves. A scene whose clips change nothing heard
because nothing is playing there is left out. In Live it has a press; in the show that press starts the next scene's sound.

**Evidence.** Run: scene 1 sets the bus to -12, scene 2 launches the bed: the show's first GO is scene 2. The report has an
*info* line, *where it leaves the mixer is kept for what comes after*, and does not say that the scene makes no GO (it does
for a scene that holds only a name). I found no test or decision that means it.

**Suggested fix.** `still` wherever a clip that moves something is launched, or say there is no GO.

#### C66: A microphone whose own send a later clip raises is heard then, and the report and the cue's flag say it is silent

*§206.3 (B6) mended this for its fader and its bus.* **Low.** `AlsWalk.cpp:2797`.

**Evidence.** Run: GO 2 raises the send and it is heard as in Live, while the report says under *not imported*: *"Mic"
reaches no output of the interface: imported with no send, silent*, and the cue is flagged to be checked. `toCome` holds the
way that answers the question and is not asked.

**Suggested fix.** Not said where `toCome` is not empty, or said as "silent until scene n".

### MIDI, surfaces and the network

#### C67: With Rx off, a base station that closes each connection after its answer is not noticed when it goes; one that takes a connection and drops it is dialled eighteen times a second

*§207.6 (05-network 7) misses the first; the second is new with it.* **Low.** `src/wfg/engine/net/SscV2.cpp:399`
(`stayReachable`), `:370` (`head->closes`).

**Why.** After an answer with `Connection: close` the worker has no connection (`requests == nullptr`), and `stayReachable`
then only waits: the state reads `open` until the next command, which is taken, reported sent and lost - the very case the
mend is for. And when the connection is there and ends, it is dialled again at once with no pause: a station at its limit of
sessions, or one starting up, that accepts and closes is dialled for ever, and reads `open`. B53 had put a pause between
tries for that reason, and with Rx on there is one.

**Evidence.** Run against a TLS server on this machine:
```
close-each:  the station switched off at 2.0 s; at 14.0 s asked B -> taken (reported sent); 14.04 state retrying, error "nothing answered"
closes:      Rx off: state open throughout; connections 1, 19, 37, 55, 73 after 1 to 5 s     Rx on: retrying, 4 in five seconds
```
Whether a Spectera does either is not known here.

**Suggested fix.** With no connection for some seconds (ten, say), make one; a connection that ends within a second of being
made counts as not reached and waits `pause`.

**Test.** WireTests, if a TLS server in the test is acceptable; otherwise the rule taken out of the worker and tested alone.

### Pictures, sound files and plugins

#### C68: A 25 fps timecode whose frame 23 cannot be read in its first second still makes two false locates, a second apart

*§200.4 (audio-1) misses this case; its test says "whichever it is" and loses a frame in the sixth second alone.* **Low**.
`src/wfg/engine/timecode/CodeWatch.cpp:271-276` (`noteField`).

**Why.** A number is believed beside its neighbour. With 23 missing, 24 has none and is not (`largestField` stays 22). Then
24 to nought is a wrap with nothing missing at it, and the count is worked out as `min (24, max (22, 23)) + 1`: 24. The code
is numbered at 24, a `jumped` is written, and a second later the next whole second puts it back to 25 with another. Each
stops what chases it. Once a second has been heard whole the count is known and the same loss does nothing. The first second
is where a tape or a generator coming up to speed loses frames.

**To see it.** A show at 25 with a scene chasing LTC. Start the code at a whole second; the 24th frame is unreadable.

**Evidence.** Run, 25 in a show of 25, 500 runs with one frame lost: 495 with one jump, and the 5 with frame 23 of the first
second lost: `0.10s@25 1.10s@24 2.06s@25`. In a show of 30 as well. Codes of 24 and of 30 at the show's own rate, and 29.97
drop, are never wrong with one frame lost or with two.

**Suggested fix.** At the wrap, believe the 24 by its own time: it began two frames after the 22 (`begins - previousStart`),
so a frame was missing between them and the number fits. Or set no count at a wrap whose larger number was not believed, and
wait for the next second.

**Test.** `tests/CodeWatchTests.cpp`, audio-1's case with the frame lost in the first second too.

#### C69: An MP3 that begins in the middle of a frame comes in at the wrong speed once in 65, and is refused once in 20, though its frames were counted right

*Older; BZE names this very kind of file ("cut out of a stream or a recorder") and misses it.* **Low**.
`src/wfg/engine/audio/CompressedSound.cpp:118-133`.

**Why.** JUCE's decoder takes the first four bytes that look like a header, in the piece of a frame the file begins with, and
its rate and its channels for the whole file. `mpegLengthOf` asks for a second frame behind the first and finds the true one.
Where the two disagree on the rate, the count is dropped without a word and the guess is used: of 7.5 s of sound, 5.0 s are
written, at 32 000 Hz for 44 100. The same with more than 32 KB of anything in front that is not one ID3v2 tag: 20 s came in
as 4.4 s, and said to be converted; a good file with a second tag holding a large cover was refused at 0.1 s.

**Evidence.** Run, 400 pieces of a 128 kb/s file cut at random bytes: 374 right; 20 refused ("reading it stopped at 0.5 s of
12.7 s"); 6 brought in wrong (one counted 7.471 s at 44100, written 4.968 s at 32000 Hz; another with one channel for two).
The count had all 400 right.

**Suggested fix.** `mpegLengthOf` knows where the first true frame is: give the reader a `SubregionStream` from there. Where
it cannot, refuse as unreadable, which sends the file to FFmpeg, and never fall back to the guess.

**Test.** `tests/CompressedSoundTests.cpp`: a file whose first bytes are the end of a frame that holds a header of another
rate.

#### C70: On a Mac, a second projector of the model plugged in leaves the show's output dark at its next opening, and nobody is told before

*§207.3 (BZH) misses this case.* **Low**. `src/wfg/engine/video/Displays.cpp:676-679`.

**Why.** The sentence is said when another display has the name the show asks for. On Windows the first of two keeps the
plain name. On a Mac neither does: they become "EPSON PJ (1)" and "EPSON PJ (2)". So nothing is said while the output goes
on, lit, on its own. The next time the show is opened there is no "EPSON PJ", and the output is dark.

**Evidence.** Run with the names the code itself expects of a Mac (`modelOf`): "second plugged in: CG:4:9:0 called EPSON PJ
(1)", no sentence; "the show opened again: dark | no display called EPSON PJ on this machine". Not seen on a Mac.

**Suggested fix.** Say it as well when nothing here has the name asked for while two of the model are plugged in: "it is on
the EPSON PJ (1) now; choose that one for it, or it is dark the next time the show is opened".

**Test.** `tests/VideoHostTests.cpp`, the Mac case of the displays.

#### C71: A hole of less than 32 KB in an MP3 with no table is closed up, and the sound comes in up to eight seconds short with nothing said

*§207.1 says otherwise.* **Low**. `src/wfg/engine/audio/MpegLength.cpp:107-125`.

**Why.** The decoder jumps a hole that small, and the walk counts the frames either side of it. Nothing counts what was
jumped. With a Xing or Info table the same hole is found, when it is over a fiftieth.

**Evidence.** Run, two minutes of speech at 32 kb/s with 32 000 bytes of noughts in the middle: "counted 112.039 s", "WAV
112.039 s", done. At 128 kb/s the same hole is 2 s, and 16 KB is 1 s. Holes of 60 000 bytes and more are refused with their
second.

**Suggested fix.** `measure` adds up the bytes it skipped between two frames and turns them into samples at the rate of the
sound around them: promised length, and the rule of a fiftieth applies. Or say "done, with a hole at 60.0 s".

**Test.** `tests/CompressedSoundTests.cpp`, beside the 40 000-byte hole.

### The window and the web page

#### C72: On the page, two fingers land on GO and the second rolls off its edge: no GO is sent, though the first lifts on it

*§200.8 (BYO) misses this case; the window's §207.8 (BZN) has it.* **Low** (press again).
`clients/console/gestures/press.js:102` and `:111-114`. Doh! and Pause the same; PANIC is not touched, it acts as the finger
comes down.

**Why.** `pointer` is the last finger to land, and only its release counts. `PressButton.h` says it follows "the page's own
rule: made by the first of its fingers to lift still on the button", which the page does not do.

**Evidence.** Run on the real engine: `second rolled off GO: standby B3N8R5TW -> B3N8R5TW`, then one finger: the GO goes. The
same for Doh! and Pause. The window: the press is made, 4 of 4.

**Suggested fix.** Let any finger of the hand that lifts inside make the press, once a hand.

**Test.** `tests/console/press.test.mjs`.

#### C73: In the window, two Esc a second apart, both pressed while it is busy, are read as Esc Esc: everything is cut and the footers are skipped

*§207.9 mends the page; the window has the same and was not mended.* **Low** (it needs the window held for a moment).
`src/wfg/client/ui/Client.cpp:4800`.

**Why.** `panic()` reads the clock when the key is handled, not when it was pressed. Two presses waiting behind one long
piece of work get the same time. Such work exists on that thread: opening Show settings > Audio interface and *Rescan
interfaces* call `scanForDevices()` there (`ShowSettingsWindow.cpp:11338`, `:11938`). And a frozen window is when a hand
presses Esc again.

**Evidence.** Read only for the window. The page under the same test sends two `stopAll`. Nothing in `src/wfg/client` reads
an event's own time; no record of a decision found.

**Suggested fix.** PANIC by mouse or finger has `MouseEvent::eventTime`. JUCE's `KeyPress` has no time: on Windows
`GetMessageTime()`, or read a second level only when the message thread has been idle between the two.

**Test.** `Panic` is already tested with given times; what is missing is the time handed to it.

#### C74: On the page, -0:05 typed as a time is five seconds

*§207.8 (W13) mends the window's reader; the page's twin was missed.* **Low.** `clients/console/model/time.js:129`.

**Why.** `Number("-0") < 0` is false. `TimeText.cpp:285` tests the sign bit for this.

**Evidence.** Run on the real engine: `preWait "-0:05" -> 5`; in a seek box, `run/seek R1 5`. `-5` and `-1:30` are refused,
as they should be.

**Suggested fix.** Refuse a minus in front of any part.

**Test.** `tests/console/time.test.mjs`.

#### C75: A device that is two machines, put on a TCP connection, still shows both addresses though only one is sent to, and the menu no longer offers the second

*New with §208.* **Low.** `src/wfg/client/ui/ShowSettingsWindow.cpp:3828-3834` and `:4093`,
`src/wfg/client/model/Devices.cpp:478`.

**Why.** The cell shows `+ .11` for any network device with a second host; the sender uses the second for `udp` alone
(`MountSender.cpp:941`). Changing the way writes `transport` and keeps `secondHost`, and the line that says and empties it is
drawn for `udp` only. An operator reads that the backup is fed.

**Evidence.** Run on the real engine: after `transport tcp`, `secondHost` is still 127.0.0.2, no problem and no warning. The
drawing: read only.

**Suggested fix.** Show the second only where it is sent to, and keep the menu's line (to empty it) whenever there is one.

### A device that is two machines

#### C76: While the backup processor leads, every edit of the show makes the tree of every device again

*New with §208.* **Low** (a cost, on the tick thread). `src/wfg/engine/tree/TreeCommands.cpp:531`.

**Why.** After each edit `refreshMountDeclarations` compares what the table holds with what the rows say, and updates only a
device that differs. The table holds the declaration turned to the leader, the rows never do, so the two always differ:
`updateDeclaration` runs each time, moves the table's revision, and the mounted half of the tree is rebuilt.
`ParameterTree.cpp` has the measure of that, from M9: 3.13 ms in Release for WFS-DIY's 2,487 nodes, sixteen hundredths of a
tick, which is why it was made a part of its own. It lasts as long as the backup leads, and a fader dragged in the window is
an edit fifty times a second.

**Evidence.** Run: ten passes after edits that touch no device: 0 rebuilds with the first host leading, 10 with the second.

**Suggested fix.** Compare with `asReached (*wanted, held->secondLeads)`.

**Test.** `tests/AuthoringTests.cpp`, beside "a device with two hosts": the table's revision does not move.

#### C77: With the main processor on Go.dot's own computer, its backup's first word writes another address over the main's, and in a show locked since then the main cannot lead again

*New with §208.* **Low** (it needs Go.dot and the main processor on one computer).
`src/wfg/engine/tree/AuthoringCommands.cpp:637` (the second's `peerHost` is written as the first).

**Why.** A processor beside Go.dot sends from 127.0.0.1, and that is the host the device gets. Its backup knows it by its
address on the network, and says that one in `mount.pair`; it differs, and is written over the first. When the main comes
back it declares from 127.0.0.1, which the device now has at neither host: in an unlocked show that is one more edit, and
each takeover two; in a locked one it is refused, `mount.pair` is refused too, and Go.dot goes on asking and hearing the
backup, which says nothing while it follows.

**To see it.** Go.dot and WFS-DIY's main on one machine, the backup on another. Stop the main; once the backup leads, lock
the show; start the main again.

**Evidence.** Run, with the rig of `AuthoringTests`: after the backup's pair `host=192.0.2.22 second=192.0.2.21
leads=second`; locked, the main's declare and its pair: `rejected`, and the second still leads. What address WFS-DIY names
was not seen: its repository is not here. If the takeover comes with the show locked already, the pair is refused `locked`
every ten seconds and the rest works.

**Suggested fix.** Take one of this computer's own addresses for the same host as 127.0.0.1, in `mount.pair` and in
`mount.declare`.

**Test.** `tests/AuthoringTests.cpp`, beside the lock's cases.

---

## Every mend, and whether it holds

By the sections of the namespace draft. *Holds*: it does what its line says, on the paths that reach it. *A neighbour
missed*: it does, and the case beside it is the finding named. *Fault*: it does not do all that its line says. Much of the
list was checked by reading the code; the last column says what was run. Labels such as `cue-1` in the second column are
those of 2026-12-27.

| Section | The mend | | Finding, or what was checked |
|---|---|---|---|
| 200.1 | A second fade-out on a movie whose sound is already going down takes it down (cue-1) | Holds, a neighbour missed | C3. `resolveTakeover`, `takeDownSoundsOf`, `advanceVideoFades` read for: same cue twice, sooner over later, later over sooner, two locked sounds, the scene's stop over the movie's and the reverse, the stop's own run killed. All end, and the cue's run with them |
| 200.1 | "Fade out and stop" on a scene takes its pictures down (cue-3) | Holds, a neighbour missed | C5. Also read: pictures of inner scenes, a pool and a bank (both are groups), a hard stop, a fade of no length. Doh! during and after it run: level, opacity and scene come back |
| 200.1 | The next cue of a sequence deleted once made ready (cue-8) | Holds | `giveBackAhead` read from its four callers: run there, not there yet, already over, the round's wrap, "stop after this member" in the spawn's own tick. Gapless, Crossfade, Let play |
| 200.1 | The last cue of a looping act deleted in round two (cue-9) | Holds, a neighbour missed | C6. Deleting run in rounds 1 and 2: the act ends, footer run |
| 200.1 | A scene on standby made ready again when a sound it lacked turns up (cue-10) | Holds, a neighbour missed | C4 |
| 200.1 | A script, a process or a sampler fired straight after a double Esc starts (cue-11) | Holds, a neighbour missed | C1. Bank and bank with a pool run in one tick with `run.killAll`: a new bank, every pad armed on its strip |
| 200.1 | Load to time reads a stop inside a scene in the scene's own time | Holds, a neighbour missed | `endedIn`, `wasStopped`, `stopTakes` read; 99 random scenes loaded and scrubbed. A stop fired while its target is still in its pre-wait is not counted: C50 |
| 200.1 | A scene inside a scene that goes round for ever is played on by the load | Holds, a neighbour missed | `expandInnerRounds`. Once its sounds are over, a scene kept going by a looping curve is taken for finished: C11 |
| 200.1 | After Doh! on a scene that starts on the bar, the corrected GO waits, and the grid stops with the scene | Holds, a neighbour missed | `unadopt` clears the grid fields. A song that was heard, or that is loaded, is off the grid: C47 |
| 200.2 | pair-1: a main started again says its commands by a path taken as new | Holds | `Dialler::setOnOpened` -> `Stream::opened` erases the lateness before the path is used; the server side has a new name for each connection; seen working (the restarted main's commands are taken) |
| 200.2 | pair-drift, pair-3: records stay in their slot under drift, moved from 3/4 of a tick | Holds, a neighbour missed | Following: read, unit cases run. With **both sending** nothing moves the slot: C53 |
| 200.2 | BYC: the leader asked where it is when the moves add up | Holds | `wantsSeat`, settled by a seat, no loop. But any seat on a loaded list meets C54 |
| 200.2 | pair-2: the backup's own realign moves a film as a sound, its sounds on their sample | Holds | read `isOut`, `filmSecondOf`, `soundsPlacedApart`; fuzz: films, locked sounds and fades in 161 random shows, no difference |
| 200.2 | pair-4: taken over in a pause, leaves the pause with its main | Holds | `fixForNow` in a frozen pass, measured again after; Play goes in at once |
| 200.2 | pair-5, pair-7: commands keep to their path; a path taken out is closed aside | Holds | both ends (dialler's `relayPath`, `Presence::relayVia`); closers joined at stop |
| 200.3 | The frame before is held at a loop point (gpu-1), at the size it had (gpu-9) | Holds, a neighbour missed | C39. One layer alone: run on llvmpipe, holds on the canvas and through an insert |
| 200.3 | A HAP file's black of its own is black on the projector (gpu-5) | Holds | `movieGrade` is used by `composite` and `drawAlone`; existing GPU test |
| 200.3 | BYD: a still over 16384 a side is made smaller as it is read (gpu-6) | Holds | `PictureStore::run`, on its own thread; no Fit uses the picture's own pixel size, so its place does not move |
| 200.3 | Two displays with one identifier told apart by name (gpu-3) | Holds | `findDisplay`; model check, no wrong pick |
| 200.3 | A read inside a write goes on with the last whole one; a moved display is remembered (gpu-7) | Holds | the timer's `goodConfig` and `displaysMoved`; the two drawing threads have theirs |
| 200.3 | BYE: a cue outside the part kept stays on the original; an edited movie's used part is its sections (gpu-8) | Holds | read: both ends, `kept` passed by Console and absent in old logs, sections shifted and ranges not. A dissolve's material past a section's edge is inside the ten seconds either side |
| 200.4 | One lost LTC frame names no other rate; an MTC full frame never says it runs (audio-1, -4) | **Fault** | C68. 96 000 runs, every rate in a show of every rate, forwards and backwards, one frame or two lost. MTC half: read, holds |
| 200.4 | A bare AAC stream is brought in whole (audio-2) | Holds | read: `parseSoundProbe`, every bare format FFmpeg names |
| 200.4 | BYF: one patience for every file asked for (audio-3) | Holds | pictures are recorded as left (§207.4) |
| 200.4 | A disk that fills in the last seconds is found out: compressed sound, take, recording (audio-6) | Holds | run for a conversion on a full 1 MB disk: refused, and said. Take and recording read |
| 200.4 | A plugin window's change is kept trying while another cue is picked; the title says so (audio-7) | **Fault** | C37: on a full disk it is said to be kept |
| 200.4 | A whole state written on a cue waiting for its copy reaches it (audio-8) | Holds | read: `tellWaiting` covers the switch, the values, the shape and the state; the handover passes on the last of them |
| 200.5 | BYG: a client is given up when nothing of four thousand goes for 3 s, or at 64 MB | Holds | Read `sendCounted`, every way in and out of the counters; OscQueryTests |
| 200.5 | A CC footswitch whose cable went while down starts from up | Holds, a neighbour missed | C35 (b): a port put on another device while open is not told |
| 200.5 | Spectera, Rx off: reached before a command is taken, refused while away | Holds, a neighbour missed | C67 |
| 200.5 | A desk gone without a word is found out in some ten seconds | Holds (Linux by reading; macOS and Windows options read only) | `watchFarEnd` is on every TCP and TLS link |
| 200.5 | A network whose cable was out is asked and told again | Holds | `join` and its two callers in Discovery.cpp; `osc-5` test |
| 200.5 | Rate cap: turns among one cue's messages, newest last, remembered 10 s | Holds | Read `flush`, alone and bundled, with a query and a `perTick`; ten rate cap tests |
| 200.5 | BYH: a silent device is passed over for ten seconds | Holds | Read; a verify is never behind an observation, and a lone silent device is still asked |
| 200.5 | A scene made ready asks again when the answer was lost | Holds | Runner.cpp:19997, `wentUnanswered` is cleared on each asking |
| 200.5 | BYI: a MIDI port keeps to its own device, and says why it is dead | Holds, neighbours missed | C33, C34 |
| 200.6 | BYJ: a line goes and comes back, the others do not notice | Holds | Read `portsRebound`, `declare`, `oweLine`, `paint`. A small thing: an extension that is not 0x15 (a second X-Touch, 0x14) says so each time it is back, and `heardId` (SurfaceBridge.cpp:2553) paints the whole surface, master too. Nothing held is let go of |
| 200.6 | A pad held on a surface of two ports is let go of when either goes | Holds | Test, and read |
| 200.6 | A unit that introduces itself unasked is painted, alone | Holds | Test, and read |
| 200.6 | A pad held while a trigger takes another's note plays on | Holds | Read `noteOf`, lists of unequal length too |
| 200.6 | BYK: a script's mistake after an `await` is printed | Holds | `process-8` test; read the patch: values freed on every way out, a rejection heard later is taken off |
| 200.6 | A Mac whose log folder is root's | Not checkable here | launch.sh read: right by the standard |
| 200.6 | Licence texts in a download | Holds | `scripts/check-pins.py` run: 30 entries, 44 texts, ok |
| 200.7 BYL | Undo/Redo of the operator's own step on a value is the operator's; an older one leaves the agent's | Holds, a neighbour missed | C59 (the agent's step taken back afterwards). Names, notes, away and back, joined writes: fuzz and the three unit cases |
| 200.7 BYM | An Undo leaves a show that opens; the agent's step that no longer fits goes with it, its line says so | Holds, neighbours missed | C24, C25, C26, C27: "opens" is the only question asked |
| 200.7 BYM, the other way | Taking back an agent's step that what came since needs is refused, `changed-since` | Holds, a neighbour missed | C27 (outputs on one another) |
| 200.7 BYN | A slice's or a pool's name worked out from the show alone; a twin brought back takes a new one | Holds | fuzz with cuts, slices and pools, on a main and a backup: same names, never two of one |
| 200.7 | A sound pasted or made locked to a movie takes the movie's cuts | Holds | paste, paste with its movie, born locked, `node.set`, `node.setMany`: fuzz |
| 200.7 | A template takes the plugins' files and the fonts, both ways | Holds | read, TemplateTests, ShowFontsTests; rows that name a file are `media/file`, `video/file`, `fx/stateFile`, `plugin/preset`, `video/font` and no other |
| 200.7 | A save nobody asked for makes no folder | Holds | the one unattended save is the autosave's (Bundle.cpp:1854); its failure is said as an autosave's |
| 200.7 | A save deletes no manifest that differs by its capitals | Holds | Bundle.cpp:1175, read only (needs a stick) |
| 200.7 | A Mac's twin beside a font is no font | Holds | one list (`fontFilesIn`) for the fingerprint, the template and the drawing |
| 200.8, 1 (import-1) | A bus with its own speakers is a mix for a sound with another send | Holds for the shape of the report; neighbours missed | C30 |
| 200.8, 2 (import-2) | A mono mic on half of a pair another track uses opens | Holds | Read: `inputFor` gives back the width, the cue, its rack channel and its sends are all made with it, and the keys too. The QLab import gives a mic cue no input, and says so |
| 200.8, 2 (import-3) | A mic's own fader counted once | Holds | Model, 9,000 sets with a microphone: none wrong in silence once every curve is over. See C29 for a GO pressed sooner |
| 200.8, 3 (import-4) | EQ and compressor of the ways it is heard by | Holds | Read. An open bus's EQ on the dry sound is the older limit the audit recorded |
| 200.8, 4 (import-5) | A curve on a bus, one fade a stretch, each at its second | Holds | Model at moments in the middle of the curves too, 10,500 sets: within 2 dB wherever it is above -25 dB, but for the ends of a slope to the bottom under a return that is itself down |
| 200.8, 4 (import-6) | A bus fade beside a new clip moves the bus's other sounds | Holds | Model, two and three sources, new clips and stops |
| 200.8, 4 (import-7) | A group opened by a later MIDI clip is kept, silent, until then | Holds; one way of opening is not seen | Model with two nested groups and MIDI clips. C32 (a rise cut by its clip's end), C66 (a send) |
| 200.8, 4 (import-9) | What a switched-off return or bus leaves out is said once | Holds | Seen in the model's notes |
| 200.8 (import-8) | A bus's curve under an unwarped clip | Holds | Model with own markers at 90 and 120 and -12, 0, +12 semitones |
| 200.8 | Ctrl+S in a Pure Data box writes and leaves it open | Holds | `PatchCanvasComponent::writeTyping`; its UI case run on Linux; an empty new box is left alone |
| 200.8 BYO | Two fingers on PANIC are one press; one finger twice is two | Holds on PANIC; a neighbour missed on GO, Doh! and Pause | C72. PANIC run with CDP touches: tap, two fingers in either order, one slid off, held, a hand resting, two quick taps |
| 200.8 | A tree that stops halfway is silence: only stops go, and it is said | Holds | `arriving.js`, `silence.js`, `poll.js`; run with an engine that hangs: GO refused and said, PANIC sent |
| 200.8 | A mouse that slid off GO has let go of it; a greyed button does nothing | Holds | run: slid off, then a right click on GO: nothing. Middle and right click on PANIC: nothing |
| 200.8 | Load to time: below nought is before the cue | Holds | `model::typedAim`, its unit cases run |
| 200.8 | A canvas's level takes a comma | Holds in that table; the output trim beside it loses a minus | C41 |
| 200.8 | A thousand missing files cost a look-up each | Holds | `Problems.cpp` `cueOf`, filled in the same order as the old search; read only |
| 201, and the pins to d87e4e8 | spatcore | Holds | read: the changed text of each header Go.dot includes. C41 is a reader of typed levels that does not use spatcore's |
| 202 BYP | A fade that stops a movie takes its own sound down | Holds, a neighbour missed | C3. `opacity:0`, `scale`, nothing named, a stop cue: run with Doh! at 0 s, 1 s and after the end |
| 202 BYQ | A picture due while its scene fades to its stop comes up as far down | Holds | `goingDownWithItsScene`, its placement and its Doh! note read: inner scenes, two fades at once (the sooner is taken), a fade-in, a level ridden up meanwhile, a picture held back (*Delay*), a picture fired in the fade's own tick |
| 202 BYS | A show opens though a cue waits for an answer nobody can give; the cue is marked; fired, it fails at once; the door still refuses | Holds | run: root retyped, opens, warned, wait set back to `sent`; both places of the Runner (at GO and at a curve's end) |
| 202 BYR | An output whose projector is gone stays dark and says so (gpu-2) | Holds | model check: 400 000 random evenings, never two outputs of different names on one projector |
| 202 BYT | The uninstaller leaves the example shows | Not checkable here | read |
| 203.1 | A movie's own sound is under its movie (parents first) | Holds | fuzz, with both older-to-newer and newer-to-older tick bases |
| 203.1 | Its sounds have the main's names; one that is over is not made | Holds | as above |
| 203.1 | Held back (*Delay*) counted; "the pass of a range is the main's too" | Fault for a sound | True of films. A **sound's** slice is not where the main's is when the backup was started while it played: C20 |
| 203.1 | A fade of an aux under way goes on | Holds | key read back for level, send, EQ and plugin entries; a DCA's has its own field |
| 203.2 | A cue fading a scene out ends when the scene is taken from it (A4) | Holds | `endsWithItsPictures` read: taken by a plain fade, by a stop, by Doh!, ended by a kill |
| 203.2 BYV | A stop over a fade-out takes the movie's sound with the picture | Holds | `endLockedSounds`: asked to stop, against its own end; under Esc; a speed or an EQ fade carrying the stop |
| 203.2 | A member skipped "for this round" while armed plays in the next | Holds | `giveBackAhead` marks it taken; the wrap's `abandon` goes the same way |
| 203.2 BYU | A scene with a picture, patch or script with no end is left alone by a scrub | Replaced by BZT | §207.4 |
| 203.3 | One moved to another socket is found there, the other stays | Holds | model check |
| 203.3 | A second projector given to a new output is that output's; two on one go together | Holds | model check |
| 203.3 BYX | Opened over the desktop, it goes to its own when that is on | Holds, a neighbour missed | C36, second half: not when the renderer was stopped in between |
| 203.4 | What is typed is written before GO, Save, Undo; nothing waits in front of PANIC | Holds | run by mouse and key: value then GO, Save, Doh!, Pause; PANIC then value. `letGoOfTheField` read for touch |
| 204.1 | A port whose interface is pulled out does not go onto the other | Holds | Model, three platforms: never while the other was seen beside it in the same run |
| 204.1 | BYY: moved to another socket, found though its twin is there; with two, no guess | Holds, a neighbour missed | C34: two ports and both units moved |
| 204.1 | BYZ: pick the name again to use the one that is here | Holds | Model: every "pick it again" tried, and each put the port on the unit |
| 204.2 | Joining a second time is no refusal, on Windows too | Holds (Windows read only) | As osc-5 |
| 205 | An extension's cable takes nothing of the master's hands | Holds | Read both halves as serve calls them (Console.cpp:10170-10205); test |
| 206.1 BZA | A send is the sum of all its paths, all clips read together | Holds, but for a sound's own curve still to come | C28 |
| 206.1, B1 | A clip that sets a level, or begins elsewhere | Holds | Model |
| 206.1, B2 | A fader and a send together, two buses in a chain | Holds | Model |
| 206.1, B3 | A switch silences the sends before the fader too, brings all back | Holds once it is over; not if the next GO comes first | C29 |
| 206.1, B7 | A send from and to the bottom | Holds | Model |
| 206.1, B4 | A bus with outputs of its own that a clip switches is a mix | Neighbours missed | C30 |
| 206.1, last | A return only a fade reaches is made | Holds | Read, and its test |
| 206.2 BZB | The rest of a curve is called off | Holds for faders and sends; loses a mute | C29. Model with a GO every five seconds, 24,000 sets, the ones where Live cuts a curve half way and nothing takes it over left out (the report's general line says those). And run in the engine: a hard stop on a fade waiting for its second does cancel it, the level stays |
| 206.2 | A fade of sends alone leaves the level | Holds | Model |
| 206.2 BZC | A clip leaves a fader where its end cuts the curve | Holds for faders and sends; three readers beside them miss it | C32, C64 |
| 206.2 BZD | More than twelve turns is one move, said | Holds | Read. A level has a drawing and needs no limit; neither list of points has one in the document |
| 206.3, B6 | A mic whose fader or bus is down is heard once brought up | Holds | Model. Its send: heard too, and said not to be, C66 |
| 206.3 | Bus under an unwarped clip on the room's beats | Holds | Model |
| 206.3 | The EQ Eight of a bus is not the track's | Holds | Read, and its tests |
| 206.3 | A bus fed by another bus is fed | Holds | Model (S into B1 into B2 into a group) |
| 206.3 | A send over +12 dB is said | Holds for a fade; not for the level or send a sound starts with | C31 |
| 206.3 | `wfg validate` and a fade of sends, an EQ, a plugin, a picture | Holds | Read `SpeedFades`: sends, places, eq, dyn, fx, video; an aux fade names its aux |
| 206.4 | The author's 23 sets | Not checkable here |  |
| 207.1 BZE | An MP3 is as long as its own frames say | Holds, a neighbour missed | 72 encodings (nine rates of MPEG-1, 2 and 2.5, mono and stereo, CBR and VBR, with a table and without), two of layer II, and ID3v2 with a cover, a footer, padding, twice, ID3v1, APEv2 behind and in front, Lyrics3, VBRI: every length right. C69: a file that begins in the middle of a frame |
| 207.1 | A hole or a missing end is refused with its second; a fiftieth, two seconds at most | Holds, a neighbour missed | C71: a hole under 32 KB in a file with no table. Larger holes and missing ends: refused, run |
| 207.1 | Bytes after the last frame are no part of the sound | Holds | run: 60 000 random, 0x00 and 0xFF bytes, a 300 KB APEv2 cover |
| 207.1 | Bounds, hostile input | Holds | run: 60 MB of 0xFF after ten frames counted in 3.8 s in Debug; a tag that lies about its size, a tag alone, 300 bytes, nothing: refused at once |
| 207.2 BZF | The agent's steps with nothing to stand on are taken back together, the others stay | Holds, neighbours missed | C24, C25. What it costs is said below |
| 207.2 BZS | An Undo or Redo that would leave a show that does not open does nothing and says so | **Fault** | C24: it says so, and has changed the show into one that does not open |
| 207.2 | A cue dragged out of, or deleted from, a group the agent deleted comes back in its group | Holds, neighbours missed | C25 (the group the operator made), C60 (past a hundred steps) |
| 207.2 | Taken back by hand, newest first; no cue put back into a group deleted since | Holds | unit cases, fuzz |
| 207.2 | A gesture that ended where it began; a Redo after two hands | Holds | unit cases, fuzz with joined writes |
| 207.2 | `agent.undo` on a backup that joined late takes the step named | Holds | fuzz's second mode, the numbers compared after every command |
| 207.3 BZG | Switched off and on, its own display again; the advice only where it does something | **Fault** | C36 |
| 207.3 | Not moved off its projector because the desk's monitor went off | Holds | model check |
| 207.3 BZH | An output says when its display has another's name; a renderer started again goes on where the one before was | Holds, a neighbour missed | C70 (a Mac). Where it is said, what it says of the next opening was true 39 000 times in 39 000 |
| 207.3 | The note about the main display goes by what the renderer has done | Holds | read: `landsOnMainDisplay` |
| 207.4 | A fade-out aimed at a pool goes down over its fade | Holds | `advancePools` with `fadingToItsStop`: a stop above it, Esc, a double Esc, the fade's own run killed (cut at once, as a scene is). The pool's tests cover Doh! |
| 207.4 BZV | A press on a pool going down does nothing and keeps its turn | Holds | Every press goes through `pressableHolder`: pad, `cue.press`, `cue.fire` on a member, a sound trigger |
| 207.4 BZI | A movie faded out in its pre-wait comes up with its sound as far down | Holds, a neighbour missed | C2, C7 |
| 207.4 | A scene on standby whose first sound was still being rendered | Holds, a neighbour missed | C4. Beside it, the branch for a file the disk had not answered for does not ask whether the scene is held by Load to time; run (`go1`, H): harmless, nothing is made beside the hold |
| 207.4 | A cue with a curve that waits for a device nobody can ask fails as its curve ends | Holds | Both places that set the wait up (`writeOscNow`, `advanceCurves`), and a prepared cue, which is never made for such a device (`isPreparable`) |
| 207.4 | A value sent ahead is asked for again every half second | Holds, a neighbour missed | C46 |
| 207.4 | A GO given by a cue's own key is not pushed out by a flood | Fault: the key does not use the command protected | C45 |
| 207.4 | A performance's sounds are found on a slow disk | Holds | `requestArmOn` is the one place an arm is made (GO, standby, scene, pad, seek, seat, device rebuilt) and carries the name; `HostPlayer` looks where it opens. Pictures are recorded as left |
| 207.4 | Load, scrub and Doh! put back what a run from the top has (the headline) | Holds, neighbours missed | C9 (load), C12 and C19 (scrub), C10 and C18 (Doh!) |
| 207.4 BZT | Pictures, movies, endless sounds and microphones are there at the second; the GO after a Doh! brings the pictures back | **Fault** | It holds for what is there at the second. But what it seats ahead of time breaks an automatic sequence: C8. Movie with a repeated range: C48 |
| 207.4 | What the scene has stopped is stopped; a stop or a fade under way goes on | Holds for load and scrub, a neighbour missed | Not when Doh! puts the scene back: C10. Not a curve or a MIDI fade of an earlier GO: C11 |
| 207.4 | A scene loaded with another scene inside it ends | Holds | No hang in 99 random scenes up to two deep. One hang by another road: C13 |
| 207.4 | An inner scene is moved to its second by a scrub, its messages not sent again | Holds, a neighbour missed | Messages the hand passes for the first time are not sent at all: C12 |
| 207.4 BZU | A load leaves up what an earlier GO put there; in a show just opened the GO brings it up; a running patch goes on | Holds the first time, neighbours missed | C9, C15, C16, C17, C49. Patch and script: holds, but C9 ends one |
| 207.4 | A scene scrubbed into its own closing fade goes down, and comes back | Holds | Read `seekGroup` and `levelBeforeOwnFade`; the two tests drive it twice, by scrub and by load |
| 207.4 | "Still so" (endless range from its start; speed, send, EQ, DCA fades; Esc) | As written | Not reported |
| 207.5 | BZJ: Realign moves what the check calls out, leaves the rest | Holds, a neighbour missed | C22 (a picture made again at a Realign comes up over the one that was above it), C54 |
| 207.5 | Seated in the last two seconds of a song: the next not played twice; passes one it cannot play | Holds | read `aheadIn`; unit cases; fuzz |
| 207.5 | A pad's clip and a pool are played by the joining backup; Realign brings in a missed press | Holds | read `ontoItsStrip`; unit cases. Not fuzzed |
| 207.5 | A sound fading out there is fading out here | Holds, a neighbour missed | C55: not a microphone |
| 207.5 | A picture that came up in its scene's fade goes on rising | Holds | unit case; read `risesFrom` |
| 207.5 | A film backwards or round a range is where the main's is; one in its *Delay* comes up after it | Holds | films only; sounds: C20 |
| 207.5 | BZK: both sending and one paused, a command reaches the other at once | Holds, a neighbour missed | C53: after an outage or an Apply on one, the other's commands come late by its length |
| 207.5 | A position lost on the way is asked for again every two seconds | Holds | `seatOverdue`; but one that came and cannot be read is never said: C57 |
| 207.5 | The position on the wire unchanged: 0.2.14 and 0.2.15 follow each other | Holds | `format` is 5 in 0.2.13 to 0.2.17, no new word since c9c935a, the run order kept for older readers, the agent's steps ride as a `count` line |
| 207.6 | BZL: "pick it again" only when that works; names the port that has it; not the service | Holds | Model; `stuckFor` read (ParameterTree.cpp) |
| 207.6 | What one port opens is taken for the next, in one look | Holds | Model; but see C33, where a port that has a name and no identifier passes by the rule |
| 207.6 | A port whose device was chosen since the show opened stays off its twin | Holds until Go.dot is started again | C33 |
| 207.6 | On Linux the name has to agree with the place | Holds | Model with two makes, 3767 sequences: nothing wrong |
| 207.6 | Two cues on one capped address take turns | Holds | Tests and read |
| 207.6 | A timecode parked on a frame has stopped | Holds | Read for LTC and MTC, parked before it is locked, running again, one frame said twice; CodeWatchTests |
| 207.6 | A fader held while another surface pages the sends moves nothing | Holds | Read `followTouches`, `touch`, a flip on, off, and lane to lane |
| 207.6 | A bound fader whose cable was out picks its value up again | Holds, a neighbour missed | C35 |
| 207.6 | A Spectera that has gone is noticed with Rx off | Holds, a neighbour missed | C67 |
| 207.6 | A plugin's change that could not be kept survives a rename, leaving, and picking the cue again | Holds, a neighbour missed | read: all three. C37 for the full disk |
| 207.6 | A render of an edit, and a file copied in, are checked against the disk | Holds, a neighbour missed | `EditRenderer`'s render and `MediaCopier` hold. C38: the copies beside them |
| 207.6 | A picture is not lost while its colour or place is dragged; the monitor holds a movie's last frame | Holds | read: `LayerKeeper`, on the three threads and the tile; a slot let go has no identifier. The monitor is right where the projector is not (C39) |
| 207.7, 1 | Level and sends by one reckoning | Holds, but for a sound's own curve still to come | C28 |
| 207.7, what 206 had brought | Silent sound came up; a fade then a switch; two clips, one key; a curve called off taken for finished; an empty fade cue | First three and the last hold. "Called off taken for finished" holds for a fader, not for a switch | C29 |
| 207.7 BZW | A GO that changes nothing heard is a memo | Holds where something plays; not where nothing does | C65 |
| 207.7 BZX | A sound faded out is not stopped where a later clip brings it back | Holds but for one shape of rise | C32 |
| 207.7 | A MIDI clip's curve launched with a sound is a fade; a send under a loop too; a send ends at -70 | Holds | Model. And in the engine: a fade fired in one GO with a sound still being armed, 0 to 60 ticks late, reaches it |
| 207.7 | Two clips on one thing, a looping bus clip, a return's fader are said | Holds | Seen in the notes |
| 207.7 | "0 to 9 of 400 wrong, and the report says so of all but one" | True of the eight kinds tried | Mine, 3,000 of a kind, without the shapes below: 0 to 1 unsaid (9 where the sound loops). With them, up to 8 in a hundred unsaid |
| 207.7 | What an import costs | Holds | 500 scenes, 60 tracks, every bus moved in every scene: 20 s at -O2, where c9c935a took 34. But 121,000 fades where it made 32,000 |
| 207.7 | Hostile sets | Holds | `fuzz_als`, built by itself, 60,000 mutations on each of the seeds 11, 7070, 99173 and 20270102, and `fuzz_qlab` on 11 and 7070: no failure. No returns, no scenes, no slots, twelve groups deep, a ring of buses: all return |
| 207.8 BZM | Ctrl/Cmd+S writes what is typed in whichever box, saves, leaves it open | Holds | every `Label`, `TextEditor` and `CodeEditorComponent` of `client/ui` listed: each has `stay`, `onFocusLost` or a `commitTyping`. The one left out (Load to time) is written down as meant |
| 207.8 BZN | A hand on GO, PANIC, Doh! or Pause is one press | Holds | run, also with the second finger slid off: the press is made |
| 207.8 | A Space held in a plugin's window is one GO | Not checkable here | `PluginEditorChild.cpp` `spaceHeld` read, sound; no plugin window run |
| 207.8 | -1:30 in Load to time; the test signal's comma | Holds; the page's twin missed | C74 |
| 207.8 | A MIDI cue is not "no port" when only the input is away | Holds | `port:` and `portIn:` followed for midi, process, script, timecode and time group cues; read only |
| 207.9 BZO | Comma or point; arrows and drag still step; 12,000 is twelve | Holds | run in en-GB and fr-FR and on the real engine: `-3,5`, U+2212, `12,000`, `.5`, `1e1`, arrows at the end of a range. What does not read is refused and said, never changed |
| 207.9 | What is typed is written before a GO from Space | Holds for the show's values; a neighbour missed | C42 (seek box), C43 (F8, F9 from the same box) |
| 207.9 BZP | What could not be sent is said | Holds | run: closed socket, dead engine, hung engine, reconnected: PANIC, Esc, GO, a sheet's Stop, Save, a level |
| 207.9 | Two Esc a second apart are two stops, on a busy page too | Holds on the page; the window missed | C73. Page run: 1.1 s apart, page blocked 2.5 s: two `stopAll` |
| 207.9 | Enter held is one press; a busy page does not double a tap; a sheet works with a hand on the glass | Holds | busy page run (1.5 s between lift and click: one GO); Enter and the sheet by their own cases and by reading |
| 207.9 | The time left of a cue played backwards | Holds | `gogo.js` and `didi.js` read; its case run |
| 207.10 | A text cue brought into the template brings its font; *Make this the show's template* counts the sounds left | Holds | read, TemplateTests |
| 207.10 BZQ | An input made wider keeps the gains of what feeds it | Holds | run: 1, 2, 3, 1, 1024, 0, -2, 1025 wide, several feeds, in a set, in a refused set, undone: always opens, undone as it was |
| 207.10 | The agent is told of every cue that is marked | Holds | read, AgentModelTests |
| 207.10 | A folder gone and back takes its message with it; a Mac's twin files | Holds | read, DocumentWriterTests |
| 207.10 BZR | A scene holding a cue that waits for nobody can be pasted, marked; setting one is refused | Holds | run: pasted, both cues warned, opens, a new one refused |
| 208 | Does a following or joining Go.dot learn which of a device's two hosts leads? | Following: yes. Joining: up to ten seconds late | C58. A follower applies the main's `mount.declare` and `mount.pair` under `main:udp:...`, which `originHost` reads through, refused-under-lock ones included |
| 208.1 BZY | The three rows: schema, save, open, Undo, template, fingerprint, older file, odd values | Holds | run: absent in an old file; written only when set; in the fingerprint; undone to the byte; 70000, -1 and `abc` refused at the door and in a file, as `port` is; a name or nonsense in `secondHost` opens and is no second host; `mount/leader` is never written. The Devices container is one piece of a template, so they travel whole. C62 beside it |
| 208.1 BZY | A device may have a second host; every message goes to both | Holds | every road into `MountSender` takes its destination from `destinationFor`: a cue, its further messages, a curve, a put-back, a subscription, a question by message. The three rows are document's |
| 208.1 BZZ | Who leads is not in the show, and is read at `mount/leader` | Holds, a neighbour missed | C76 |
| 208.1 CAA | A declare from the second host makes it lead, and changes nothing of the show | Holds | read; `blackbox.authoring-pair` run |
| 208.1 CAB | Asked, fetched and heard: the leader | **Fault** | C44: a question already waiting. The fetch, the listening session and the answers follow |
| 208.2 | `mount.pair`, its refusals and the lock | Holds, neighbours missed | C77, C62 |
| 208.4 | Show settings > Network shows and edits the other machine | Holds for a UDP device; a neighbour missed | C75 |
| 208.4 | `blackbox.authoring-pair`, and the unit cases | Holds | the blackbox run: ok |
| 209 | The OSC port is not shared; closing, it is let go before the web port | Holds | read: the other sockets that bind; no child of Go.dot inherits the port, so a crash does not leave it held; the ways out of `serve` |
| 210.1 | The nap, the kernel's warning answered, `realtimeBy`, and what a real-time thread starts is ordinary | Holds | read against the kernel's rule for `RLIMIT_RTTIME`; the sound's and the clock's threads are the two that take the class |
| 210.2 | curl or wget, else the window says to install FFmpeg | Holds | `canDownload`, `askToDownloadFfmpeg` read |
| 210.2 | A show that will not load is said where it was asked; CAE; CAF | Holds | `Console.cpp`, `StartupReport.cpp` read; the alerts not seen on a desktop |
| 210.2 | Two saves within a second; FFmpeg through curl or wget; a show that will not load; messages in a file; ports after a quit | Holds | read: both editors use `savedAt`; every program the window starts is preceded by `inheritNothing` |
| 210.3 | `--device-type` with no name | Holds | read: a show's own settings took that road already |
| 211 | CAG: once seated, the other counts as sending only when heard since | Holds, a neighbour missed | The Mac's case holds, for a fresh backup too. An operator's **Take over** has the same double reading with the other machine alive: C21 |
| 211 | Lost while both sent, a backup's main is said lost | Holds | `alarm`; "a main whose backup went goes on with nothing said" is a decision |

**What Undo beside the agent costs** (§207.2), since it asks whether the show still opens. All of it is on the tick thread,
so a GO in the same tick waits for it. With the document compiled for speed, at 500 cues: an Undo 3.5 ms (0.3 with no step of
the agent's), the worst found 78 ms, four ticks; at 2,000 cues 15 and 350 ms. Nothing for the ordinary case, and a locked
show refuses it: not made a finding.

## How it was done, and what was not covered

Eight readers took one area each and the ninth, who wrote this, took §208 to §210 and the packages. Each was asked to check
every mend of its sections, then what stands beside it, and to try to disprove what it found before writing it down. Nearly
everything was then run: in programs of one test case over the engine, with a real server and a real browser for the page,
with pairs of real servers, and with random shows, random evenings of projectors, random sequences of Undo, and random Live
sets against a model of Live's mixer. **The High and every Medium were run a second time** before they were put here. What
was only read says so in its *Evidence*.

- **Nothing was run on Windows, macOS, a real graphics card, a real interface or a real device.** What is said of them comes
  from shared code run with made-up equipment, and from reading.
- **Nothing was compared with Live itself.** Live's rules are those the draft states. The author's own sets are not in the
  repository.
- **Not covered**: timecode members and time groups under a load; scripts and patches on a backup that joins; a machine that
  was asleep; builds 0.2.13 to 0.2.16 beside this one as real processes; a plugin's own window; Safari and a real touch
  screen; the setup program.
- **Left out on purpose**: what the draft already records as left. One thing found again is among them: in a performance on a
  slow disk, a picture not placed in time stays black for its whole cue (§207.4).
- **No fault was found** in spatcore's changes as far as Go.dot compiles them, in the OSC port's mend, in the Linux clock's,
  or by the fuzzers of the Live and QLab importers (360,000 mutations on six new seeds).

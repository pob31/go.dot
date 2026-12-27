# Code audit, 2026-12-27

Audited: what changed from `d678e828` (v0.2.12) to `c9c935af` (`main` on 2026-12-27). That is the fixes for the audit of
2026-12-26 (namespace draft §198), 0.2.13, and two submodules: spatcore 3aba869 to b5172c6, and juce_simpleweb f13214a to
5cbd735. Nothing in the product was changed.

This file is written for the session that will fix these. Each finding says where it is, why it happens, how to see it,
what would fix it and where its test belongs.

| | High | Medium | Low | Unsettled |
|---|---|---|---|---|
| From these changes | 0 | 34 | 43 | 3 |
| Older, met on the way | 0 | 0 | 3 | 0 |

Of the 34 Mediums, 18 are new since 0.2.12 and 16 are §198 fixes that miss a case or do not take effect. The commonest
shape is the last audit's: a rule put on one path and not on the one beside it.

spatcore and juce_simpleweb account for two of the Lows, `gpu-4` and `osc-9`, both in code Go.dot does not compile.

*High*: the show stops, or GO or a stop fails, from an ordinary gesture. *Medium*: wrong output, a stall or lost work in a
plausible situation, or something worse that needs a rare one. *Low*: minor, or rare and recoverable.

## Before you start

- **Reproduce first.** Write the test, see it fail, then fix. The suggested fixes were not tried, except the one under
  `pair-drift`.
- **Line numbers are those of `c9c935af`.** They move as you go, so search for the function when one does not match.
- **Look at the neighbours.** For each fix, ask which other cue kinds, entry paths and platforms have the same code.
- **Labels** such as `cue-1` are this audit's. B and A numbers are those of the audits of 2026-12-26 and 2026-12-24. In
  comments and commit messages: "(audit 2026-12-27, cue-1)".
- **The record.** Earlier rounds wrote their fixes up in the namespace draft, and its last section is §199.
- **Ask the author first** about these, because the fix changes a decision already written down or needs a new one:
  `cue-2`, `cue-7`, `document-6`, `gpu-2`, `process-10`, and `window-3` if its fix uses a time gap.

## An order to work in

Findings in one row share code, so take them together.

| | Findings | Code | Why here |
|---|---|---|---|
| 1 | `window-3`, `window-4`, `window-2`, `window-5` | `clients/console/gestures/press.js`, `clients/console/plumbing/poll.js` | PANIC skips the footers, and GO fires unasked or late. Small, with quick tests |
| 2 | `pair-1` | `src/wfg/engine/pair/PeerLink.cpp` | The main's GO and Esc are refused in silence |
| 3 | `pair-drift`, `pair-3`, `pair-6` | `src/wfg/engine/pair/Follow.cpp`, `Console.cpp` | One function. Fixing `pair-drift` alone makes `pair-3` last longer |
| 4 | `cue-1`, `cue-2`, `cue-3`, `cue-7` | `src/wfg/engine/cue/Runner.cpp`: `takeDownPicture`, `fireFade`, `fireStop` | Fading out movies and scenes |
| 5 | `gpu-1`, `gpu-5`, `gpu-9` | `src/wfg/engine/video/render/Painter.cpp` | One helper, used by `composite` and `drawAlone` |
| 6 | `window-1` | `src/wfg/client/ui/PatchCanvasComponent.cpp` | A GO from typing |
| 7 | `process-1`, `process-2`, `process-3` | `src/wfg/engine/midi/PortBinder.cpp` | One rule about names and identifiers |
| 8 | `pair-2`, `pair-4` | `src/wfg/engine/cue/RunnerSeat.cpp`, `Follow.cpp` | |
| 9 | `document-1`, `document-2` | `ShowDocument.cpp`: `putAgentValuesBack` | One function |
| 10 | `document-3`, `document-7` | `ShowDocument.cpp`: `derivedIdFor`, `keepSoundsWith` | One derivation. B103 must stay fixed |
| 11 | `document-4`, `document-5` | `ShowDocument.cpp`: `paste`; `Template.cpp` | |
| 12 | `audio-1`, `audio-4` | `src/wfg/engine/timecode/CodeWatch.cpp` | |
| 13 | `cue-4`, `cue-5` | `src/wfg/engine/cue/Solver.cpp`, `ShowWalk.h` | |
| 14 | `osc-3`, `osc-4`, `audio-2` | `SscV2.cpp`, `TcpLink.cpp`, `FfmpegSound.cpp` | |
| 15 | `gpu-2`, `gpu-3` | `VideoRenderChild.cpp`: `bind`; `Displays.cpp` | Needs the author, and two like projectors to see |
| 16 | `import-1`, `import-3`, `import-5` | `src/wfg/engine/import/AlsWalk.cpp`: `fadesFor`, `crossingOf` | One branch, `partly` |
| 17 | `import-4`, `import-7`, `import-9`, `import-6`, `import-2`, `import-8` | `AlsWalk.cpp`, `AlsImport.cpp` | |
| 18 | The other Lows | | |

## Building and testing

README § *Building* has the whole of it. In short:

```bash
cmake --preset dev
cmake --build --preset dev-debug
ctest --test-dir build/dev -C Debug --output-on-failure -j 8
```

On Windows from a plain PowerShell:

```powershell
cmake --preset vs
cmake --build --preset vs-debug
ctest --preset vs-debug
```

While working on one thing:

- one unit case: `wfg_tests --test-case="*B28*"`, or a whole file with `--source-file="*FollowTests*"`;
- the web page: `node --test tests/console/press.test.mjs`;
- before the end: `python3 scripts/check-comments.py`, and the `strict` preset, which CI runs too.

**What this audit ran**, at `c9c935af` on Linux with AddressSanitizer and UBSan, C locale only: 10 of the 12 unit entries
passed, the page's tests among them. The other two are not faults of these changes:

- `unit.C.audio-3`: three checks at `tests/AudioTests.cpp:1909`, `:1945` and `:1946` fail, because the sanitizers replace the
  allocation counter. The last audit saw the same.
- `unit.C.rest`: all 2,123 cases pass, then the leak checker reports 720 kB at exit, mostly Pure Data's, about 2 kB for each
  patch opened. That code did not change.

**What it did not run, and a local run should**: the `fr_FR` entries, the black-box drivers as a suite, the Windows window
tests (`ui.*`), a real graphics card (`video.gpu`), and the `rtsan` preset. Because of `audio-3`, nothing here checked by
machine that the audio thread allocates nothing.

**What needs a particular machine:**

| Machine | Findings |
|---|---|
| Windows | `gpu-2`, `window-1`, `window-7`, `process-10`, `document-10` |
| A Mac | `gpu-3`, `audio-5`, `process-4` |
| Linux | `osc-4`, `osc-5`, `audio-6`, `document-9` |
| A tablet | `window-2`, `window-3` |
| Two linked machines on their own interfaces, left for two hours | `pair-drift` |

---

## Medium

### Cues

#### cue-1: A movie with its own sound, stopped twice by a fade-out, is never taken down: it stays on the stage half lit while the stop cue reads done

*New since 0.2.12; see B7, B8 (BXS).* `src/wfg/engine/cue/Runner.cpp:23935`

takeDownPicture starts a fade on each locked sound under the stop cue's run and marks it `reportsSelf = false` only when `running.size() > before`. When the sound already has a level fade, beginFade's resolveTakeover erases the old job before it pushes the new one, so the size does not grow and the new job keeps `reportsSelf = true`. If that older fade carried a stop, the new job inherits the sooner `stopsAtTick`. The sound therefore lands early and submits `run.ended` for the whole stop cue. advanceVideoFades then finds `fade.self` finished, drops the picture's fade part-way and its stop with it. The first stop's own picture fade is lost too, because its run was ended by the takeover of its sound.

**To see it.** A movie with a locked sound. (a) Fire its 4 s 'fade out and stop' cue, and fire it, or another stop on that movie, again 1 s later. (b) Fire a 2 s 'fade out and stop' on the movie's sound, and 1 s later the 4 s stop on the movie. In both, the stop cue goes to done and the movie plays on at a fixed part-opacity until Esc or the end of its file.

**Suggested fix.** Mark the job found by self and target (the last in `running` whose self is this cue's run and whose target is that sound's run) as not reporting, whatever the size did. Also, do not let a sound's takeover end the run of a cue whose picture fade is still going.

**Test.** `tests/VideoTests.cpp`, beside the B7/B8 case: a movie with a locked sound, its stop cue fired twice a second apart.

**Note.** It happens only when the second stop would land later than the first. A quicker second stop works, and so does a plain level fade already on the sound.

#### cue-2: 'Fade out and stop' made from the row menu on a movie fades the picture but leaves its sound at full level until the end, then cuts it

*The §198 fix misses this case; see B7 (BXS).* `src/wfg/engine/cue/Runner.cpp:23894`; `src/wfg/client/ui/Client.cpp:2975`

The locked sounds are faded only by takeDownPicture, which fireVideoFade enters when `job.to.empty()`. The same round made the menu write `video = opacity:0` on the cue it creates (client/ui/Client.cpp:2972). The cue the menu makes therefore always names a value and never takes that path. Its picture fades and the locked sounds are left alone until the movie's run is stopped. The cue that 'names nothing', the only one whose sounds go down, is the one the menu no longer makes.

**To see it.** A movie with its converted sound locked to it. Right-click it, choose 'Fade out and stop', GO the movie, GO the fade (3 s). The picture goes to black over 3 s, the sound stays at 0 dB the whole time and is cut when the picture is gone.

**Suggested fix.** Fade the locked sounds whenever a stopping fade takes the opacity to 0, not only when it names nothing; or have the menu leave `video` empty.

**Test.** `tests/VideoTests.cpp`, beside the B7/B8 case: the fade cue exactly as the menu makes it (`video = opacity:0`), on a movie with a locked sound.

**Note.** §36 (VS) says a picture's fade moves nothing of a sound's, and a hand-written `opacity:0` stopping fade already behaved this way. Fading the sounds for every such cue changes that; having the menu leave `video` empty does not, but undoes the reason B7 gave for writing it. **The author's call.**

#### cue-3: 'Fade out and stop' on a scene leaves its pictures at full brightness for the whole fade and then cuts them

*The §198 fix misses this case; see B8 (BXS).* `src/wfg/engine/cue/Runner.cpp:7727`

B8's mend is in fireStop only. The row menu offers 'Fade out and stop' on groups too (RowMenu.cpp aimFits: `row.isGroup`), and it makes a Fade cue with `stopWhenDone`. fireVideoFade returns false when the target is not a Video cue, so fireFade goes on to beginFade, which moves the group's sound level. No picture follows that level. §198.5 says that in a scene the pictures go down beside the sounds; that holds for the transport cue and not for the fade cue.

**To see it.** A timeline scene holding a picture. Make 'Fade out and stop' on the scene from the menu (2 s), GO the scene, GO the fade: the picture stays at 100 % and disappears when the scene ends.

**Suggested fix.** Do in fireFade, for a stopping fade aimed at a group, what fireStop does: collect the pictures under the target's run and give each a non-reporting takeDownPicture job.

**Test.** `tests/VideoTests.cpp`: a stopping *fade* cue aimed at a scene. The B8 case uses a transport cue only.

#### cue-4: Load to time to a cue inside a scene drops the ambience bed when the scene has a 'fade out and stop' of it that is not due yet

*New since 0.2.12; see B6.* `src/wfg/engine/cue/Solver.cpp:1672`

The order solver now counts a stopping fade as a stop, and takes it as arrived when `entry.row < target->row`. Inside a timeline, or an automatic sequence, row order is not time order: a fade written on an earlier row may be due, or finish, long after the second aimed at. The comment covers only the target's own row. The bed is then counted as stopped and left out of the plan. The same second reached by aiming at the scene itself keeps the bed, so the two answers disagree.

**To see it.** A looping bed at the top of the list, then a timeline scene: row 1 a 5 s 'fade out and stop' on the bed, due at 20 s; row 3 a sound due at 2 s. Load to time on that sound + 1 s (3 s into the scene) and GO: the bed is not playing, 17 s before its fade even starts. A 10 s fade already begun drops the bed at once in the same way.

**Suggested fix.** For an entry in the target's own chain, judge arrival by time: count the fade only when target.from + offset >= entry.from + its duration. Keep the row test for everything outside the chain.

**Test.** `tests/SolverTests.cpp`: a fade on an earlier row that is due after the second aimed at. Aim at the member and at the scene, and expect the same plan.

**Note.** A hard stop cue on an earlier row, due later, has always dropped the bed in the same way. Judging arrival by time mends both.

#### cue-5: Scrubbing or loading into a scene drops any scene inside it that holds a looping OSC curve: its sounds stop and do not come back

*New since 0.2.12; see B91.* `src/wfg/engine/cue/ShowWalk.h:716`

lengthOf now returns nothing for an OSC cue whose curves loop, so groupLength of the scene holding it is unknown too. `place` keeps such an Osc cue timed by the `loops` exception, but that exception is for `element == "Osc"` only. The group around it becomes untimed, leaves the outer chain, and its members start a chain of their own. planTargetOnce passes over an entry that is not timed in the target's chain, so the inner scene and everything in it is missing from the plan. The seek ends the running ones and never makes them again.

**To see it.** A timeline scene holding a long sound and an inner timeline scene (a sound, and an OSC cue whose curve loops, an LFO). GO it and scrub it to 6 s: the outer sound carries on and the inner scene's sound stops and never returns. The same with load to time.

**Suggested fix.** Keep a member with a known start and no end placed in its parent's chain for the solver - a group as well as an Osc cue - and end only the sum that follows it in a sequence.

**Test.** `tests/SolverTests.cpp`: an inner scene holding a looping OSC curve. Nothing in the suite covers B91.

**Note.** An inner scene holding a sound that loops for ever is dropped by a scrub in the same way, and that is older.

### Main and backup

#### pair-1: After the main computer has rebooted and follows the backup that took over, every GO, Esc and edit made on the main is refused, while both machines read "in step" with no alarm

*New since 0.2.12; see B118.* `src/wfg/engine/pair/PeerLink.cpp:656`; `src/wfg/engine/Console.cpp:7206`; `src/wfg/engine/pair/PeerLink.cpp:661` (runningLate's silence test); `src/wfg/engine/pair/PeerLink.cpp:811` (Stream::closed leaves the entry)

The B118 mend makes a leader that dials (a backup that took over) judge a relay's lateness by the pongs it receives: notePong -> notePing under the channel's name (Console.cpp:7206-7208). For a connection the server took, that name is new each time (`ws:...`). For a dialled path it is the peer's address (`route (self->peer, ...)`), the same at every redial, and nothing erases the `lateness` entry when the path closes (Stream::closed does not touch it; the 60 s purge only runs when a new name arrives). The entry holds a floor of `arrival - left`, where `left` is the other machine's steady clock. That clock restarts when the other machine reboots, so `gap - floor` becomes about its old uptime. The floor rises by only 1/2000 of elapsed time, so `runningLate` stays true for hours and Stream::received refuses every relay. For the same reason, a relay arriving after any redial and before the first new pong is refused as `silent > patience`. Before this change no lateness was kept for dialled channels and these commands were played.

**To see it.** Main and backup linked, a cue playing. The main computer loses power and the backup leads. The main reboots, Go.dot is started and it follows the backup, seated and in step. The operator presses GO (or Esc, double Esc, or moves the standby) in the main's window. The command is passed to the backup and dropped there as late. Nothing plays and no alarm shows. Only the log and pair/unconfirmed say so. The same happens if a replacement machine with a shorter uptime takes the main's address.

**Suggested fix.** Forget a channel's lateness when its connection closes or is redialled (erase it in Stream::closed, and have the Dialler report a path's close or open), or key it by connection instead of by address. Also start again from the new gap when it jumps by far more than a queue could hold.

**Test.** `tests/PeerLinkTests.cpp` or `tests/FollowTests.cpp`, beside the B118 case: the same channel name, with a clock that restarts.

**Note.** Restarting Go.dot alone, without a reboot, is safe. Until it is mended, *Take over* on the main is the way out.

#### pair-drift: After an hour or two, a main and backup whose interfaces share no clock can say "not in step" for good, and Realign does not clear it

*New since 0.2.12; see B28.* `src/wfg/engine/pair/Follow.cpp:344`

Two interfaces with no common word clock drift apart by some parts per million. `tickOffsetMapped` waits until the map has
moved by more than 1.5 ticks, then moves the offset by `llround` of that, which is 2, and sets `mappedAt` to the measured value
instead of adding the 2 it applied. Each correction is half a tick too large and the error adds up. In one direction the margin
is used up after a few corrections, and everything the main says then arrives after its moment on the backup. In the other the
backup applies commands later and later: about 160 ms late after three hours at 40 parts per million.

0.2.12 never moved the offset, so it raised no such alarm. It did not follow the drift either, which was B28.

**To see it.** Link two machines whose interfaces are not on a common clock and leave them. The backup says "it cannot be
compared: what the main says arrives after its moment here", the main asks for a realign, and Realign changes nothing. In a test:
feed a `Follower` beats and `tickOffsetMapped` values for a leader whose tick T arrives at `T * (1 + ppm) + 1000 + phase`, for
three hours of ticks, with an `InStep` beside it. With the main's words arriving ever earlier, it goes out of step after 37 to 50
minutes at 40 parts per million, 75 to 100 at 20, and 100 to 133 at 15.

**Suggested fix, tried in a copy together with `pair-3`'s.** In `tickOffsetMapped`:

```cpp
constexpr auto apart = 0.75;                    // was 1.5: below the smallest margin, which is one tick (pair-3)
...
*mappedAt += static_cast<double> (shift);       // was: mappedAt = clocksNow;
```

With both, three simulated hours at 20 and 40 parts per million, each way and at three arrival phases, never went out of step,
and `pair-3`'s twenty cases all stayed in step. The 18 cases of `tests/FollowTests.cpp` pass against it.

With the second line alone, `pair-3` gets *worse*: at +20 parts per million and the latest arrival phase it was out of step for 33
minutes of three hours, against 7 as shipped. Make both changes or neither.

**Test.** `tests/FollowTests.cpp`, beside the B28 case at line 537.

**Note.** The second reviewer of this area met it while testing `pair-3`, and it was checked once more after that. It was not
seen on two real interfaces. The offset now moves one tick at a time, so a playing sound is put right only if the moves are
added up: see `pair-6`.

#### pair-2: After a sound clock has stood for a moment, the realign the backup now does by itself moves the sounds and not the movies: a film's picture stays out for the rest of the film, and comes out of step with its own sound

*The §198 fix misses this case; see B28.* `src/wfg/engine/cue/RunnerSeat.cpp:702`; `src/wfg/engine/cue/RunnerSeat.cpp:225` (pictureStands); `src/wfg/engine/Console.cpp:8282`; an OSC cue's curves that stand are not sought either (read, same loop)

BXU's mend of B28 asks for a new seat when the tick offset moves by 3 or more (Console.cpp:8292), commented `so what plays already is put right too`. In seatAt a video run that has the same name, state, fades and values is kept (pictureStands, lines 225-286, compares opacity, geometry, speed and fades but never a movie's playhead). The correction loop for kept runs seeks only `media` (line 1153) and `timecode` (line 1175). A kept movie is therefore never moved. Its locked sound is a kept `media` run and is sought to the leader's playhead, so picture and sound part. Each later Realign does the same.

**To see it.** A movie with its sound is playing on both machines. The main's interface drops for half a second. The backup's film is then half a second ahead, picture and sound together. BXU moves the offset and realigns by itself: the sound is put right and the picture is not. The backup shows the film 480 ms out of lip sync, both machines say `playhead is 480 ms apart`, pressing Realign changes nothing, and a changeover puts that film on the screen.

**Suggested fix.** In the kept-run loop, seek a kept movie with seekMovie (and kept curves with seekCurves) when it is more than playheadToleranceTicks out, before its locked sounds are judged. Or have pictureStands refuse a movie whose playhead is out, so it comes up again at the leader's.

**Test.** `tests/SeatTests.cpp`: a movie and its locked sound, the leader's clock standing for half a second.

**Note.** Realign pressed by hand always had this gap. It matters more now that the backup realigns by itself: a film that was late but in lip sync goes out of it.

#### pair-3: When the two clocks move apart, by a step of between one and one and a half ticks or by slow drift, the main's words can keep arriving after their slot. The backup then says "not in step: it cannot be compared" and Realign cannot clear it

*The §198 fix misses this case; see B28, B29.* `src/wfg/engine/pair/Follow.cpp:322`; `src/wfg/engine/pair/Summary.cpp:262`; `src/wfg/engine/pair/ShowCheck.cpp:811`

The offset is fixed at ceil(latest arrival) + 1 (Follow.cpp:420), so a record or summary has between one and two ticks to spare, depending on phase. tickOffsetMapped moves the offset only when the map has moved by more than 1.5 ticks (`apart`). A move of s ticks with margin < s <= 1.5 makes everything the leader says arrive after its slot with no correction. The B29 mend now turns that into `matched = false` with the sentence `it cannot be compared: what the main says arrives after its moment here` (Summary.cpp:262), shown on both machines with `Realign ...`. A realign seats the runs but does not measure the offset again, so it returns. Records also go in a tick late meanwhile. One Pause and Play, one dropped buffer, or slow crystal drift passing through 1.0 to 1.5 ticks is enough. For drift it lasts minutes.

**To see it.** Backup in step. The main is paused and played once, and its count stands about 25 ms longer than the backup's. From then on the backup reads not in step and the main's alarm says to realign the backup. Realign is pressed and the same sentence comes back.

**Suggested fix.** Make the correction threshold smaller than the smallest margin (move the offset once the map has moved by about 0.75 tick for the half second), or move it whenever summaries keep arriving after their slot. Or have a realign measure the offset again.

**Test.** `tests/FollowTests.cpp`, beside the B28 case at line 537: a move of 1.45 ticks with the beats arriving 0.6 of a tick on, then ten minutes.

**Note.** Do it together with `pair-drift`; see there.

#### pair-4: If the backup takes over while both machines are paused, the old main stays paused and never takes the new leader's position. When it leads again, by Take over or because the backup is lost, it plays on from where the pause was

*The §198 fix misses this case; see B32.* `src/wfg/engine/pair/Follow.cpp:386`; `src/wfg/engine/Console.cpp:8278` (beforeTick called with held)

B32's mend counts passes with a standing leader (`standingPasses`) and fixes a provisional offset, but that code is below the `if (frozen)` branch, which returns after submitting only `if (fixed)`. A machine that begins to follow while its own tick is frozen by the pause never fixes an offset. Its leader's position and then the leader's `run.playAll` wait in `held`, and only that record could unfreeze it. It stays `following, paused` until the link is lost or it takes the lead.

**To see it.** Interval: the show is paused on a linked pair and the operator presses Take over on the backup. The show restarts with Play on the backup. The main stays paused at the old moment and shows only `Taking the other machine's position`. If the backup dies ten minutes later, the main takes over and plays on from the pause point.

**Suggested fix.** Count standing passes and take the provisional offset in the frozen branch too when a position is held and nothing is fixed, or fix provisionally at once when a follow begins while this machine is itself paused.

**Test.** `tests/FollowTests.cpp`, beside the B32 case at line 584: `frozen` true on the follower as the follow begins.

**Note.** Pressing *Take over* on the main to hand the show back meets it too: the sound then jumps back to where the pause was.

### Pictures

#### gpu-1: A HAP movie looped over a Range still flashes black at nearly every loop point on the projector: the mend was made only for pictures sent through a video insert

*The §198 fix does not take effect; see B35.* `src/wfg/engine/video/render/Painter.cpp:1212`; `src/wfg/engine/video/VideoRenderChild.cpp:1207`

B35's 'a frame late rather than black' (HeldMovie::lastLayer, and the fallback to the last frame shown) was written into Impl::drawAlone (Painter.cpp:841-882), whose only caller is Painter::drawInsertPicture. Every ordinary movie layer is drawn by Impl::composite (1207-1231). It still says `if (frame == nullptr || ! frame->drawable() ...) continue;` and never looks at the held frame, and nothing there sets lastLayer. The movie store was not changed either: it still returns nothing when no frame it holds is at or before the wanted one.

**To see it.** Video cue on a HAP movie, one Range from 2 to 4 s, endless passes, over a black canvas, no insert. At the jump back to 2 s the store holds only later frames, movieFrame returns null, composite skips the layer, and the projector shows black for a pass or more until the frame is read.

**Suggested fix.** Move the 'last frame this layer showed' fallback into one function used by both composite() and drawAlone(), and set lastLayer in both. Add a VideoGpuTests case through Painter::canvas in which movieFrame returns null on the second pass.

**Test.** `tests/VideoGpuTests.cpp`, through `Painter::canvas`, with `movieFrame` returning nothing on the second pass. No test covers B35.

#### gpu-2: On Windows with two projectors of one model, switching the first off and on, or starting Go.dot before it, leaves both outputs on the second projector and the first dark, with no problem shown

*The §198 fix misses this case; see B36.* `src/wfg/engine/video/VideoRenderChild.cpp:4757`; `src/wfg/engine/video/Displays.cpp:298`

tellTwinsApart names the first twin present '<name>' and the next '<name> #2', so a twin left alone takes the plain name. bind() looks the output's last identifier up first. When that identifier is gone, findDisplay falls back to the name, which now belongs to the other projector. bind() then stores that projector's identifier in lastOn (4759-4760), so when the first projector returns the output stays on the wrong one. Nothing checks that another output already has the display, and both outputs report bound with no problem.

**To see it.** O1 on 'EPSON PJ' (projector A), O2 on 'EPSON PJ #2' (projector B). A is powered off or its extender drops, so its display leaves Windows: O1 opens over O2 on B. A comes back: both outputs stay on B and A shows nothing. The same end state follows when Go.dot starts with only B on and A is switched on later. Putting the outputs away and back does not help. With two identical monitors, one the desktop and one an output, switching off the output's monitor puts the output over the desktop and the GO button.

**Suggested fix.** When an output's last identifier is not present, leave it dark and say so rather than taking another display by a name that may be a twin's, and keep the remembered identifier until its display returns or the output is given another. Give outputs found by identifier their display first, and never give one display to two outputs by the name fallback.

**Test.** `tests/VideoHostTests.cpp`: a rebind with one twin away, then back. The B36 case checks naming and look-up, never a rebind. Then on Windows with two projectors or monitors of one model.

**Note.** Only the twin that sorts first by identifier sets it off. While it is away the other projector normally keeps its own picture; the lasting harm is that the first stays dark after it returns. With two identical *monitors*, one of them the desktop's, switching off the output's monitor puts the output over the desktop. Leaving an output dark rather than on a namesake is **the author's call** (BXY).

#### gpu-3: On a Mac, two projectors of one model whose serial number reads the same both show on the first projector from the second time the outputs are opened, for example when the show is unlocked and locked again

*New since 0.2.12; see B36.* `src/wfg/engine/video/VideoRenderChild.cpp:4755`; `src/wfg/engine/video/Displays.cpp:323`

bind() now passes the last display's identifier to findDisplay, which returns the first display with that identifier before looking at the name. On macOS the identifier is 'CG:vendor:model:serial' (Displays_mac.mm:66), and CGDisplaySerialNumber is 0, or one constant, when the projector's EDID carries no real serial. Two units of a model then share an identifier. At d678e82 displayId was always empty, because nothing writes it back, so the search went by name, which macOS keeps distinct ('... (1)', '... (2)').

**To see it.** Mac, two identical projectors with serial 0, O1 on 'EPSON PJ (1)' and O2 on 'EPSON PJ (2)'. The first binding goes by name and is right. Unlocking puts the outputs away and locking brings them back, or any output's setting changes: both outputs are now searched by the same identifier and both get projector 1. Projector 2 is dark and both outputs read as working.

**Suggested fix.** In findDisplay, when several displays carry the identifier, choose the one whose name matches too, or fall through to the name. Better, add something unique to the Mac identifier, such as the display's UUID.

**Test.** `tests/VideoHostTests.cpp`: two displays with equal identifiers and different names, bound twice.

**Note.** Read and simulated, not seen on a Mac. Real serial numbers do not have the fault. Any second bind sets it off, such as adding an output.

### Sound and timecode

#### audio-1: One lost LTC frame numbered 24 in 25 fps code makes Go.dot read the code as 24 fps for a second: two false `jumped`, a second apart; chasing scenes go silent for 150 to 335 ms each time, and jump chasers skip

*New since 0.2.12; see B26.* `src/wfg/engine/timecode/CodeWatch.cpp:242`; src/wfg/engine/pair/Follow.cpp uses the same watcher

The B26 mend sets the count exactly when a second is heard 'whole': `if (framesSinceWrap == top + 1) { knownNominal = top + 1; largestField = top; }`, where top = max(field, previousField) at the wrap. In 25 fps code, when frame 24 alone is not read, the wrap is seen as 23 -> 0. Then top = 23 and framesSinceWrap = 24 (frames 0 to 23 were all heard), so the test passes and the count goes DOWN to 24. `ltcCounting` returns fps24, `restartCounting` drops the line, and a `jumped` is written at rate 24, speed 1.04167. One second later frame 24 follows 23, the count goes back to 25, and a second `jumped` is written. At d678e82 knownNominal could only go up, so the same lost frame was invisible. The design says a dropout shorter than four frames is invisible.

**To see it.** Show at 25 fps, a time group on LTC, chasing sounds playing. One LTC frame numbered xx:24 is unreadable (a click on the line). Two `jumped` records follow, about 0.1 s and 1 s later. Each stops every chasing run and arms it again: a scene's chasing sounds go silent for 150 to 335 ms, twice within a second. In between, the code is numbered at 24, so the map reaches the next whole second one frame (40 ms) early.

**Suggested fix.** Let one whole second lower the count only when two seconds running say so, or when the timing agrees: the frame after the wrap must begin one frame period after the one before it (a lost frame leaves two periods). Add a test that drops frame 24 once from steady 25 fps code and expects one `jumped`.

**Test.** `tests/CodeWatchTests.cpp`, beside the B26 case: frame 24 dropped once from steady 25 fps code; expect one `jumped`.

**Note.** Only 25 fps, and only the last frame of a second. Not every chaser is cut: a scene that chases goes silent, a varispeed chaser does not.

#### audio-2: On Windows and Linux most raw .aac files that begin with a tenth of a second of silence or more can no longer be brought into a show: decoded whole, then deleted and reported as unreadable

*New since 0.2.12; see B37.* `src/wfg/engine/video/FfmpegSound.cpp:213`; `src/wfg/engine/import/ImportCommon.cpp:366`; `src/wfg/client/ui/MediaCopier.cpp:200`-211

The B37 follow-up compares the decoded length with ffprobe's `duration` and gives up when it is more than 2 s and 2 % short. For a raw stream with no length of its own (ADTS .aac), ffprobe's duration is only file size divided by the bit rate of the first frames, so a quiet or simple opening makes it far too long. The complete WAV is then deleted. `giveUp` returns a SoundTaken with no codec, so `bringInAsWav` sets `unreadable = true`, and a drop on the window says only 'X could not be read', without the reason. At d678e82 the same files came in whole.

**To see it.** On Windows or Linux (JUCE reads .aac itself only on macOS), drop a 64 s .aac that begins with 4 s of near silence, or import a QLab or Live show that uses one. The sound is refused and the cue has no file, although FFmpeg decoded all 64 s.

**Suggested fix.** Trust the length only when the container states it, and skip the test for raw streams (format names aac, ac3, eac3, dts, truehd, mp3) or when ffprobe reports an estimate from the bit rate. Otherwise keep the WAV and say the doubt beside it, as Conversion.cpp does. Keep the codec in the failure so the reason reaches the user.

**Test.** `tests/FfmpegSoundTests.cpp`: an `.aac` that begins with 100 ms or more of digital silence.

**Note.** 100 ms of digital silence at the start is enough. `.ac3`, `.dts`, `.opus`, `.ogg` and `.wma` all came in.

### OSC and network

#### osc-3: Commands to a Sennheiser Spectera that is away are still reported as sent, and can still be carried out when it comes back, in two cases: with Rx off (a preset's default), and with Rx on for up to a minute when the station goes without closing its connection (power or cable)

*The §198 fix misses this case; see B53.* `src/wfg/engine/net/SscV2.cpp:563`; `src/wfg/engine/net/SscV2.cpp:419` (state said open with no connection)

The refusal added for B53 only applies when wanted.rx is on, since only then is there a stream whose state says whether the station is there. With Rx off the worker's state is set to 'open' without any connection, request() answers true, and up to 512 commands wait while each one in turn spends up to 3 s failing to connect. forgetOutgoing is only called on the Rx paths. mount/rx defaults to false and a preset's device leaves it unwritten.

**To see it.** Spectera device, certificate trusted, Tx on, Rx off. The station leaves the network; cues or a curve send 20 commands. All are taken and reported sent, the link reads 'open'. The station returns 20 s later and 16 of the old commands are carried out at once: old gains, names or sleep commands over what a hand has set since.

**Suggested fix.** With Rx off, take the first failed connection as 'away': set the state to retrying with the problem, clear the queue, refuse requests until a connection succeeds again, and try on the same growing pause.

**Test.** `tests/WireTests.cpp`: Rx off and no station; `request` must answer no.

**Note.** Commands are tried at once and dropped after 3 to 5 s each, so what lands late is a short burst, in the wrong order. With Rx *on*, a station that loses power without closing still reads "open" for up to a minute.

#### osc-4: On Linux, a TCP desk that loses power still reads 'open', with every message reported sent, for up to a minute or more after it is back, if anything was written to it before the eight-second check finished. For an ETC Eos with Rx on, Go.dot's own subscription every nine seconds is enough

*The §198 fix misses this case; see B52.* `src/wfg/engine/serial/TcpLink.cpp:154`

The mend of B52 is TCP keepalive only. Linux sends no keepalive probes while written data is unacknowledged; it retransmits instead, at intervals that double up to two minutes, for some fifteen minutes. So one message written before the probes have finished turns the check off, and the comment's 'eight seconds on it reads as gone' no longer holds. Nothing bounds the unacknowledged time (TCP_USER_TIMEOUT on Linux). An idle link is mended.

**To see it.** Yamaha RCP, OSC over TCP, telnet or Shure device. The desk loses power while a fade runs or a cue fires in the next seconds. The link reads open; every later message is taken and reported sent. The desk is back a minute later, and what is sent to it is still lost until the next retransmission happens to be answered.

**Suggested fix.** Also set TCP_USER_TIMEOUT to about 8000 ms on Linux (TCP_RXT_CONNDROPTIME on macOS, TCP_MAXRT on Windows). Add a test: no case covers B52.

**Test.** No test covers B52. Linux only: drop the traffic with a firewall rule after one unanswered write.

**Note.** It needs no cue: Go.dot writes to a device with readback `subscribe` every nine seconds (`src/wfg/engine/Console.cpp`), and the ETC Eos preset is one.

### Scripts, surfaces, MIDI ports and packaging

#### process-1: After a MIDI cable is pulled out, or 'rescan' is pressed, the port no longer says why it is dead, and it drops off the list of problems

*New since 0.2.12; see B48.* `src/wfg/engine/midi/PortBinder.cpp:438`; `src/wfg/engine/midi/PortBinder.cpp:394` (the `half` branch: input unplugged, output kept, reads bound with no sentence); `src/wfg/engine/midi/PortBinder.cpp:43` and :62 (bindOne tests the name only); `src/wfg/client/model/Problems.cpp:849`

The B48 mend stops a port going onto its twin by clearing the device name of a side whose own device is away and whose identifier is known (`own.inputDevice.clear()` / `own.outputDevice.clear()`, and `half.*` at 394-398). It then calls bindOne. But bindOne tries a side only when its NAME is not empty (lines 43 and 62), so neither side is asked for, `troubles` stays empty and the result is bound=false with problem="". The old code answered 'this machine has no MIDI device called ...'. Every port that has once found its device has an identifier, because bindAll writes it down. So this is the ordinary case of an unplugged interface, reached through devicesChanged() and midi.rescan. Problems.cpp:849 lists a port only when its sentence is not empty, so the window's problem list loses it. When only the input side is away, the port reads bound=true with no sentence at all.

**To see it.** A show with a MIDI port on a keyboard or lighting interface, its identifier recorded from an earlier start. The cable comes out during the show, or the interface is off and somebody opens the device menu in Show settings, which rescans. Expected: the port says its device is not there and the problem list shows it. Result: /godot/port/<id>/problem is empty and nothing is listed, while MIDI cues on that port fail.

**Suggested fix.** In bindOne, try a side when its name or its identifier is not empty; PortTable::match already answers 'the device it was bound to is not on this machine any more' for an identifier alone. Better still, keep the name for the sentence. Add a rescan test with an identifier set.

**Test.** `tests/MidiTests.cpp`: the rescan case near line 1194 again with an identifier set. As it stands its wish has none, which is why it passes.

#### process-2: A show opened while one of two identical MIDI interfaces is off puts that interface's port on the other one, writes that down, and never puts it right when the first comes back

*The §198 fix misses this case; see B48.* `src/wfg/engine/midi/PortBinder.cpp:104`; `src/wfg/engine/midi/PortBinder.cpp:210` (rebind); `src/wfg/engine/Console.cpp:6219`

The rule 'a port that knows its identifier is never put on the twin' was added to rescanWith only. bindAll (at start) and rebind (after an edit) still call bindOne with the name, and PortTable::match falls back to the name when the identifier is absent and exactly one device has that name. With one twin away that one is the other port's device. bindAll then overwrites the wish's identifier with the twin's, and Console.cpp:6219-6223 writes it into the show's state. Both ports now name the same device by identifier, so portsToRetry sees both as bound and there. The right interface is not looked for when it is switched on, nor at the next start.

**To see it.** Two interfaces or controllers of one make, ports A (usb#1) and B (usb#2). The show is opened with the first one still switched off. Port A is bound to usb#2 and its identifier is saved as usb#2. MIDI cues for A go to the wrong unit, or on Windows the second opening of one device fails. The first unit is switched on: nothing changes, Rescan does nothing, and the next start is wrong as well, until somebody chooses the device again.

**Suggested fix.** In bindAll and rebind, when a wish's identifier is not in the list, do not accept by name a device whose identifier another wish holds. Say the device is away, and leave the stored identifier alone.

**Test.** `tests/MidiTests.cpp`: `bindAll` with one twin away, then back.

**Note.** Older than §198, but the rule "never onto the twin" was put on one door only. Finding a device by its name when its identifier is gone is a documented decision, for a cable moved to another socket: keep that where no other port holds the device.

### Window and web page

#### window-1: Pressing Ctrl+S while typing in a Pure Data box closes the box, so the next space typed fires GO and Backspace deletes the box

*New since 0.2.12; see B21.* `src/wfg/client/ui/FootPanelComponent.cpp:652`; `src/wfg/client/ui/Client.cpp:6849`; `src/wfg/client/ui/PatchCanvasComponent.cpp:137`

The mend of B21 made save() call FootPanelComponent::commitTyping (Client.cpp:6849), which calls PatchCanvasComponent::commitTyping (PatchCanvasComponent.cpp:137-146). That function writes the words, but it also ends the edit: typing.reset() and editor.setVisible(false). JUCE then moves the keyboard focus from the hidden text box to the canvas. The canvas uses no Space and no letters, so they go up to the Shell: Space is GO, F flags the picked cue. A box just placed is also still picked, so Backspace deletes it and the arrows move it. The neighbours touched by the same mend (the picture's words box, the script editor, the inspector's notes) write and leave the box open. PicturePanelComponent.h even says 'the box left as it is'. Before the change Ctrl+S left the PD box open.

**To see it.** Pick a process cue with its patch open in the foot, press Ctrl+1 (new object), type 'osc~', press Ctrl+S out of habit, go on typing ' 440'. The space fires GO on the standby cue. The digits are lost, and a Backspace deletes the object just made.

**Suggested fix.** On a save, write the words without ending the edit. Give the canvas a separate method that writes patchTyped(...) and keeps `typing`, the editor and the focus, or reopen the editor at the same caret after the write.

**Test.** A window test (`tests/RunPaneUiTests.cpp` or a neighbour, Windows only): type in a box, save, type on, and expect no GO.

#### window-2: On the web page, a GO pressed while the network is silent still fires seconds later when the silence began during the download of the tree

*The §198 fix misses this case; see B82.* `clients/console/plumbing/poll.js:117`; `clients/console/model/silence.js:44`

The mend of B82 refuses a GO after two seconds without an answer. Silence.answered() is called as soon as the headers arrive (poll.js, right after `await fetch`), and nothing counts again until the next poll starts. While `await reply.json()` waits for a stalled body, silence.since is null, lasting() is 0 and takes('go') is always true, for as long as the outage lasts. The body is by far the larger part of a poll cycle on a real tablet link. B82 itself named this state: the link line reads 'receiving the tree, N s'. It is not the exception §198.13 leaves, which is only the first two seconds.

**To see it.** Web page on Wi-Fi with an ordinary show. The network stalls while a tree is arriving. The page says 'live · receiving the tree, 3 s'. The operator presses GO, nothing happens, and somebody fires the cue elsewhere. The network comes back and the queued GO is delivered, firing the next cue. The page never says NOT SENT.

**Suggested fix.** Count silence from the last byte received. Read the body through reply.body's reader and restart the count at each chunk, so a slow link that is still delivering is not silent and a stalled one is. Closing the socket at two seconds, as B82 suggested, would also drop anything already queued. Add a test with a body that stops.

**Test.** `tests/console/press.test.mjs`: headers that arrive and a body that stops. Then by hand on a tablet.

**Note.** §198.13 leaves the *first two seconds* of silence open on purpose. This is the whole of an outage.

#### window-3: Hitting PANIC on the web page with two fingers at once is taken as a double press: everything is killed at once and no footer runs

*New since 0.2.12; see B79.* `clients/console/gestures/press.js:46`; `clients/console/views/transport.js:50`

PANIC now acts on every pointerdown (`asItComesDown`). Two fingers landing together on the button are two pointerdowns a few milliseconds apart. Panic.press() (model/touch.js) reads the second as the second level because it is within 750 ms, so run.stopAll is followed at once by run.killAll. GO is not affected, because it acts once on release. Before the change a two-finger contact made no click and sent nothing.

**To see it.** On a tablet, somebody slaps PANIC with two fingers (the button is 106 x 44 px). They mean the graceful stop, where cues end and footers run. The page sends the immediate stop, so footers are skipped, held channels are not released and effects are cut (§4.4).

**Suggested fix.** While one pointer is down on the button, ignore a pointerdown from another. A second level then needs the first finger to have lifted, or at least a minimum gap of about 80 ms between the two presses.

**Test.** `tests/console/press.test.mjs`: two pointers down together send one `run.stopAll`; one finger twice still sends `run.killAll`.

**Note.** **The author's call** on the gap, if one is used: a quick double press with one finger must still kill.

#### window-4: On the web page with a mouse, after sliding off GO to cancel, a later right-click on GO or a drag that ends over it fires GO

*New since 0.2.12; see B79.* `clients/console/gestures/press.js:43`; `clients/console/views/transport.js:31`; `clients/console/views/transport.js:60`; `clients/console/views/transport.js:69`; `clients/console/views/transport.js:185`

onPress keeps the id of the pointer that went down and clears it only on a pointerup or pointercancel received by the button itself. A mouse has no implicit capture, so a press on GO released elsewhere never reaches the button and `pointer` stays set. A mouse always has the same pointerId. The next pointerup of any kind over the button then matches and runs the action, with no pointerdown on it. pointerup does not check event.button either, so the release of a right-click counts. The state lasts until the next ordinary press on that button. Undo, redo, save, the standby arrows, Doh! and Pause share the code.

**To see it.** With a mouse, press GO, change your mind, slide off and let go: nothing is sent, as expected. Any time later, right-click GO, or press on the page's background, drag and let go over GO. The standby cue is fired although GO was never pressed.

**Suggested fix.** Take setPointerCapture on pointerdown so the release always comes back to the button, and clear `pointer` on lostpointercapture (or on a document-level pointerup/pointercancel). Ignore a pointerup whose event.button is above 0.

**Test.** `tests/console/press.test.mjs`: a release that never reaches the button, then a right button's release over it. The slide-off case there delivers the release to the button, which a mouse does not do.

**Note.** The second reviewer rated it Low, for needing two unusual steps in a row. It is listed as Medium because the result is a GO nobody asked for. The right-click half was seen in Chromium on Linux; where a context menu opens on the press, the release may never reach the button.

### The document

#### document-1: With the agent on, Redo of the operator's change to a value the agent had set before does nothing and the redo is lost; a backup that joined after the agent's edit does redo it, so the pair differs

*New since 0.2.12; see B109.* `src/wfg/engine/document/ShowDocument.cpp:2266`; `src/wfg/engine/document/ShowDocument.cpp:2235`; `src/wfg/engine/document/ShowDocument.cpp:2177`

The B109 mend reads, before every undo and redo, which of the agent's values are 'standing' (current value equals what the agent last left, ShowDocument.cpp:2177-2200) and writes them back afterwards with no history (2202-2211). 'Standing' only compares values. It does not ask whether the operator wrote the row since. After an Undo the row is back at the agent's value, so it counts as standing. The Redo then writes the operator's value and putAgentValuesBack overwrites it at once. The redo step is used up and the command answers applied. The same comparison makes an Undo do nothing when the operator changed the value away and back to what the agent had, which is common with an on/off. The agent's history belongs to one machine (cleared by clearHistory when a follow begins), so main and backup answer the same redo differently.

**To see it.** With the AI Agent on: the agent sets a sound's level to -12. The operator sets it to -3, presses Undo (-12, correct), then Redo. The level stays at -12 and Redo is greyed out. With a backup that began following after the agent's edit: main -12, backup -3. Second case: the agent switches a cue off, the operator switches it on, then off, then presses Undo. The cue stays off although it was on before the last edit.

**Suggested fix.** Count an agent value as standing only if nobody else has written that node and property since the agent's step. Keep a per-row stamp or a flag on the step's value cleared by any later non-agent write. On redo, put back only values the agent wrote after the step being redone. Add a redo test and a change-away-and-back test.

**Test.** `tests/AgentHistoryTests.cpp`, beside the B109 case: a redo, and a value changed away and back. The B109 case never calls redo.

**Note.** BNR is meant to keep what the agent wrote *since*. This is about what it wrote before.

#### document-3: A sound cut on the main before its backup joined, then cleared (or undone) and cut again, gets a different first slice name on the backup; the shows differ and later edits of that slice are refused there. Taking the main's show mends it only until the next such edit

*New since 0.2.12; see B103.* `src/wfg/engine/document/ShowDocument.cpp:5583`; `src/wfg/engine/document/ShowDocument.cpp:5634`; `src/wfg/engine/document/ShowDocument.cpp:8353`

The B103 mend makes derivedIdFor pass over every name it has given before, remembered in derivedGiven. That set lives only in memory and is not in the show, the log or the link. The derived name was the same on every machine because it depended on the show alone; section.split's record carries only the second half's id and relies on that. A machine that opened the show later, or restarted, has an empty set and derives another name. Pools made without an id use the same function (line 8353).

**To see it.** On the main, cut a sound once, then clear the edit (or Undo it). Start the backup, or restart it; it opens the identical show. On the main cut the sound again: its first slice is 9WQQTSE9, on the backup BE3R7S0G. The show texts differ. When the operator then trims the first slice on the main, the backup refuses the command and keeps the old cut, which is what plays after a failover.

**Suggested fix.** Keep the derivation a function of the show. Either carry the whole-file section's id on the section.split record (and the pool's id where one is drawn), or drop the memory and detect the clash when an Undo re-adds a node whose id is now taken.

**Test.** `tests/SectionTests.cpp`: cut, clear, open the same bytes in a second document, cut both, and expect the same bytes.

**Note.** "Take the other machine's show" mends it once and not for good: it clears the backup's memory of names and not the main's. The memory was added for B103, so whatever replaces it has to keep B103 mended. Do it with `document-7`.

#### document-4: Pasting a sound locked to a movie after the movie's cut has changed is accepted and saves a show that does not open again

*The §198 fix misses this case; see B13.* `src/wfg/engine/document/ShowDocument.cpp:8620`; `src/wfg/engine/document/ShowDocument.cpp:3512`

The B13 mend asks a pasted branch about verified cues, OSC triggers and routing widths only (branchReopenRefuses, line 799). The reader also refuses a sound locked to a movie whose sections are not the movie's (line 9010 on). Paste neither asks that nor copies the movie's sections onto the pasted sound; keepSoundsWith is not called. The create door has the same hole: cue.create with a lockedTo attribute naming a cut movie makes a sound with no sections.

**To see it.** A movie with its sound locked to it. Copy the sound cue, cut the movie (or trim or clear an existing cut), paste the sound. The paste is taken; save, close, open: refused with 'a sound locked to a movie carries the movie's sections, copied - it has 0 and its movie 2'. The save line warns, but the paste itself does not.

**Suggested fix.** After adding a pasted or newly made Media whose lockedTo names a Video, call keepSoundsWith on that movie in the same step, as writing lockedTo does (keepSoundsAfter, line 3205).

**Test.** `tests/DocumentTests.cpp` or `tests/SectionTests.cpp`: copy the sound, cut the movie, paste, then write and read.

**Note.** The next edit of the movie's cut mends the show. The save line does warn.

#### document-5: Making or updating a show's template from a performance still leaves the plugins' states and presets behind, so new performances made from it play those inserts at their defaults

*The §198 fix misses this case; see B18.* `src/wfg/engine/document/Template.cpp:734`; `src/wfg/engine/document/Template.cpp:680`

B18's mend copies plugins/ in Bundle::saveCopy only. Template::makeTemplate saves show.xml, which names each insert's stateFile and preset, and copies namespaces/ alone (line 734). Template::update copies sounds and, with a device, namespaces/ (lines 677-693). Neither copies plugins/. The B18 text named the template gap, and neither the mend nor section 198.13 mentions it. A New performance made from the template copies the template's folder, which has no such files.

**To see it.** In a performance, put a convolution reverb on a cue and load an impulse response in its window. Choose 'make this performance the template', then open the template and make a New performance. The insert names plugins/state/... which exists neither in the template nor in the new performance, so the reverb plays without its impulse.

**Suggested fix.** In makeTemplate copy plugins/ (and fonts/) as saveCopy does. In update, copy the state and preset files named by the Fx and Plugin nodes brought across.

**Test.** `tests/TemplateTests.cpp`: `plugins/state` and a preset file, through `makeTemplate` and `update`.

### The Live importer

#### import-1: A Live bus wired to its own speakers and turned down by a later scene gets louder in the imported show, or does not fade out at all, when the sound also has a reverb or other send

*New since 0.2.12; see B61.* `src/wfg/engine/import/AlsWalk.cpp:2578`

The mend of B61 (`partly`) moves 'the sends that cross the fader' by writing fade.sends[mix] for every key of crossing.through, and that includes a `direct:<track>` mix. A sound on such a bus is not sent there: it has sound.directOut (AlsWalk.cpp:2015), which no fade's send can move. AlsImport.cpp:1600-1610 still writes the direct bus's id in the Fade's `sends`. The Runner treats a send the cue has not got as one coming up from silence (Runner.cpp, movedValueOf / sendsOf, PB), so it adds a second path onto the same channels beside the direct out. Turning the bus down adds signal, and turning it to the bottom changes nothing. No note is written.

**To see it.** Live: a looping bed sends to return A (outputs 1/2) at 0 dB and its output goes to a bus (monitoring In) whose output is Ext. Out 5/6, fader at 0 dB. Scene 2 launches a clip on the bus. If the clip takes the volume to -6 dB, GO 2 raises the bed on 5/6 by 3.5 dB. If it takes the volume to the bottom, the bed stays at full level on 5/6. If the bus goes from -10 dB back to 0, 5/6 rises by 6 dB. In Live they are -6 dB, silence and 0 dB. Before the change the fade moved the whole cue's level, so 5/6 did go down or stop.

**Suggested fix.** In the `partly` branch do not write a direct mix the sound has as its directOut. Either import such a sound with a send into a mix on those channels instead of a direct out when a clip of the set moves the bus, or leave the level alone and write an 'approximated' note.

**Test.** `tests/AlsWalkTests.cpp`, beside the B61 case: the bus on outputs of its own.

**Note.** The old import faded the whole cue here, which took the reverb down too.

#### import-2: A mono microphone on one side of a stereo input pair that another Live track uses is imported as a mic cue that fails when it is fired: it never opens

*The §198 fix misses this case; see B64.* `src/wfg/engine/import/AlsImport.cpp:1302`

B64's mend shares one input per Live input and, for a mono input lying in a pair somebody else listens to, returns the pair's two-channel Input (AlsImport.cpp:1119-1129). The mic cue's rack channel is still made from sound.inputStereo, so it is a mono channel. A mono channel fed by a stereo input is refused when the cue fires (Runner.cpp:6810-6813, bad-width). The report says 'so it listens to the pair', which is not what happens.

**To see it.** Live: track 'Keys' monitors In on inputs 1/2 (stereo), track 'Voice' monitors In on input 2 (mono), and one ordinary clip sits in scene 1. Import and press GO: Keys opens, Voice's run fails with bad-width and the microphone is silent all night. The same happens when the pair is only a compressor's stereo sidechain key.

**Suggested fix.** Let inputFor say how wide the input it gave is, and make the rack channel (and the pan/balance choice made from `channels`) of that width. Add the mono-in-a-pair case to the test.

**Test.** `tests/AlsImportTests.cpp`, beside the B64 case: a stereo track and a mono one on half of its pair; `warnings()` must not say `bad-width`.

#### import-3: When a Live bus carrying a microphone is moved by a scene, the imported mic lands too low by its own fader: raising the bus back to 0 dB drops a mic standing at -10 dB by another 10 dB

*New since 0.2.12; see B61.* `src/wfg/engine/import/AlsWalk.cpp:1253`

crossingOf leaves out of a send's level the faders already on the cue's level by looking them up in state.standing[...].common. For a live input, liveFor erases that entry (AlsWalk.cpp:2339), so nothing counts as being on the level. The mic's own fader is in the cue's level and is added again in fade.sends = to + others. The same double count hits a looping sound whose launch was shaped by a carrier, because stand.common is then only the carried faders.

**To see it.** Live: a mic track (monitoring In, fader at -10 dB) sends to return B at 0 dB and its output goes into a bus that sends to return A. Scene 2's clip takes the bus from 0 to -6 dB. In Live the mic reaches A at -16 dB; the imported fade puts the send at -16 under a cue at -10, so -26 dB. If scene 2 instead brings the bus from -6 back to 0 dB, the send goes to -10 and the mic drops by 10 dB where Live raises it. Nothing is said in the report.

**Suggested fix.** Keep, with each sound, the list of faders its cue level contains, for live inputs and for carried loops too, and use that list in crossingOf instead of standing.common.

**Test.** `tests/AlsWalkTests.cpp`: a mic at -10 dB with a reverb send, through a bus that moves; expect the send at -6 and not at -16.

#### import-4: A sound heard dry takes on the EQ and the compressor of a Live bus that is still closed, from its first GO

*New since 0.2.12; see B61.* `src/wfg/engine/import/AlsWalk.cpp:2100`

The mend of B61/B62 pushes the paths that are silent now but opened by a later clip into `routes` (AlsWalk.cpp:1746-1752). The code that gathers a sound's EQ Eights, dynamics and devices walks every track on every route, so a closed bus's devices are now taken for the cue. The cue has one EQ and one dynamics stage for all its sends, so the bus's EQ is applied to the dry path that was already heard. With only one EQ on the path no note is written.

**To see it.** B61's own case with an EQ on the bus. A bed is sent to return A at 0 dB and also goes into a bus whose fader is at the bottom and which carries an EQ Eight (say a steep low-pass for a distant effect) and a Compressor. Scene 2 opens the bus. After import the bed on return A is filtered and compressed from GO 1, before the bus is ever opened. In Live it is flat. Before the change the cue had no EQ.

**Suggested fix.** Gather EQ, dynamics and effects from the paths that are heard. Take a closed path's devices only when no path is heard at launch, and otherwise say on the cue that the bus's EQ is left out.

**Test.** `tests/AlsWalkTests.cpp`: the B61 case with an EQ Eight and a Compressor on the closed bus.

**Note.** A cue has one EQ, and an *open* bus's EQ was already put on the dry path without a word. That limit is older.

#### import-5: The curve drawn on a Live bus is lost without a word when the sound also goes another way: a dip disappears, and a fade that waits ten seconds starts at once

*New since 0.2.12; see B61.* `src/wfg/engine/import/AlsWalk.cpp:2573`

In the new `partly` branch only the last value of the volume envelope is used (`lastValue (*volume)`), over a duration that runs to the last moving point. The points in between are dropped. A few lines further down, a carrier's send that moves along a curve gets the note 'the fade takes it to where it ends, in one move'; this branch writes nothing. A curve that ends where it began becomes a fade that does nothing.

**To see it.** A bed goes to return B by its own send and to return A through a bus. Scene 2's bus clip takes the volume from 0 to the bottom in 2 s, holds 8 s, and comes back in 2 s: the imported GO 2 changes nothing on A. If the clip holds 0 dB for 10 s and then goes to the bottom in 2 s, the imported send starts down at the GO and takes 12 s. The report has no line for either. The project's own session fixture has this shape (a send before the bus's fader), so every bus move of such a sound loses its curve.

**Suggested fix.** At least write the 'approximated' note when the envelope has more than one segment, and start the send fade at the curve's first moving point (a pre-wait). Better, make one send fade per segment of the curve, each with its own pre-wait.

**Test.** `tests/AlsWalkTests.cpp`: a dip, and a curve that holds before it falls.

**Note.** A fade's sends carry no curve, so the shape cannot be kept whole. The note, and a start at the right time, can.

#### import-6: A bus fade launched in the same scene as a new clip on one of its tracks still leaves the other sounds in that bus at full level, and nothing is said

*The §198 fix misses this case; see B63.* `src/wfg/engine/import/AlsWalk.cpp:3185`

B63's mend gives a bus clip a fade on every playing sound that crosses it, but only in fadesFor. When any track feeding the bus launches a clip in the same scene, the bus is put in carriersFolded and walkScenes calls hold() and continues without calling fadesFor. The new sound takes the curve as its lane; the sounds already playing through the same bus get neither the fade nor the stop.

**To see it.** Rain and Wind both go into one bus with monitoring In, and scene 1 launches both. Scene 2 launches a new clip on Rain's track together with a bus clip going from 0 dB to the bottom in 5 s. In Live, Wind fades out with it. After import, GO 2 has the new sound with its lane and the stop of the old Rain, and Wind plays on at full level until somebody stops it. A bus clip that dips Wind and fades the new sound in is lost for Wind in the same way.

**Suggested fix.** For a bus in carriersFolded, still make the fades for the playing sounds that cross it and were not launched in this scene, before hold().

**Test.** `tests/AlsWalkTests.cpp`: two sounds in one bus, scene 2 launching a new clip on one track together with the bus clip.

**Note.** It also happens when the bus clip only sets a level for the scene while a new clip starts, which is ordinary.

#### import-7: A Live sound started in a closed or switched-off group that a MIDI clip opens in a later scene is imported with no output and is never heard

*The §198 fix misses this case; see B62, B65.* `src/wfg/engine/import/AlsWalk.cpp:1166`

opensLater (B62) only looks for a clip whose own envelope is on the closed fader. A group cannot hold such a clip: its fader and activator are moved by MIDI clips through the set's mappings, which the walk itself turns into fades (midiClipFor). So a path closed by a group's fader is dropped as before. B65 adds the same fault for the activator: a path through a switched-off group, bus or return is skipped (AlsWalk.cpp:1716-1720) without asking whether a later MIDI clip switches it on. The later 'Unmute' or level fade is still made, and acts on a cue with no send.

**To see it.** A bed's track sits in a group whose activator is off. Scene 1 launches the bed. Scene 2's MIDI clip sends the controller mapped to the group's activator and switches it on. In Live the bed is heard from scene 2. After import the bed has no send, and GO 2's 'Unmute' fade moves a cue that reaches no output. The same happens with the group's fader at the bottom and a MIDI clip raising it. The report does say the bed is imported silent, but not that a later GO should bring it up.

**Suggested fix.** In opensLater, also count a volume or activator driven by a MIDI clip's controller through set.mappings. Treat a switched-off group, bus or return that some clip switches on as a closed way: keep its send and start it silent.

**Test.** `tests/AlsWalkTests.cpp`: a closed group opened later by a MIDI clip, and a switched-off bus that its own clip switches on.

**Note.** The weakest of the Mediums. The switched-off half needs no MIDI: a bus whose own clip switches it on in a later scene loses its send too.

---

## Unsettled

Each needs a system that was not here.

- `audio-5` is a Medium if true. On a Mac: `python3 -c "import resource as r,os; r.setrlimit(r.RLIMIT_NOFILE,(r.RLIM_INFINITY,)*2); print(os.sysconf('SC_OPEN_MAX'))"`.
  If that prints -1, the finding holds. Or open a Pure Data patch, quit Go.dot, and look at `lsof -i :8010`. The guard is one
  line and worth adding either way.
- `document-9` is a Low if true. On Linux with a FAT32 volume, rename a file onto a name that differs only by capitals, and list
  the folder.
- `document-10` is a Low if true. On Windows, run `attrib` on a `._` font file that came from a Mac on an exFAT stick.

#### document-9: On Linux, a save on a FAT32 stick whose folder name differs from its .wfg only by capitals can delete the only .wfg, until the next save writes it again

*New since 0.2.12; see B17.* `src/wfg/engine/document/Bundle.cpp:1177`

After writing the manifest, save deletes every other *.wfg that reads as a Go.dot manifest. 'Other' is decided by juce::File's comparison, which is case sensitive on Linux whatever the file system. On a case-insensitive volume 'Hamlet.wfg' and 'hamlet.wfg' are one file. A rename onto the existing name keeps the old spelling in the directory there, so the listing gives 'hamlet.wfg', it compares as another file, and it is deleted. No other manifest is left.

**To see it.** On Linux, a show on a USB stick in folder 'hamlet' (hamlet.wfg). Rename the folder to 'Hamlet' by hand, open it and save. hamlet.wfg is rewritten and then deleted; the next open says it 'has no Hamlet.wfg; it is not a Go.dot bundle'. show.xml is still there.

**Suggested fix.** Skip a candidate that is the same file as the manifest just written: compare names ignoring case, or compare file identifiers. Or re-check that manifestFile(folder) exists after deleting.

**Test.** On a Linux machine with a FAT32 volume.

#### document-10: A hidden twin that macOS leaves beside a font makes a Windows machine of a pair say the files differ

*New since 0.2.12; see B34.* `src/wfg/engine/document/ShowFingerprint.cpp:317`

The new list of carried fonts (B34) takes every *.ttf, *.otf and *.ttc in fonts/ except hidden files. JUCE's ignoreHiddenFiles asks for a leading dot on macOS and Linux but for the hidden attribute on Windows, so '._Name.ttf' is listed there. The leftByASystem check added in the same round for namespaces/ (B110) is not applied to fonts/, one function away.

**To see it.** A show with a carried font, copied from a Mac on an exFAT stick to a Windows machine: fonts/ holds 'Futura.ttf' and '._Futura.ttf'. The Windows machine lists both, the Mac or Linux partner lists one, and the pair's check reports a font the other machine lacks although both have the same show.

**Suggested fix.** Skip Bundle::leftByASystem names in the fonts loop as descriptionsIn does.

**Test.** On Windows, with a font folder that came from a Mac.

#### audio-5: On a Mac whose open-file limit JUCE has raised to 'unlimited', `inheritNothing` marks nothing, so a second show's window or Pd still holds the first Go.dot's ports (B50 as reported)

*The §198 fix does not take effect; see B50.* `src/wfg/engine/plugin/ChildLaunch.cpp:166`; `src/wfg/engine/process/ScriptEditing.cpp:91` calls the same function

`inheritNothing` loops from 3 to `std::min<long> (::sysconf (_SC_OPEN_MAX), 65536)`. When the process's open-file limit is infinite, `sysconf` returns -1, so the bound is -1, the loop never runs and no descriptor is marked close-on-exec. JUCE's start-up code asks for exactly that limit: a static initialiser calls `Process::setMaxNumberOfFileHandles (0)`, which sets RLIMIT_NOFILE to RLIM_INFINITY (juce_SharedCode_posix.h:77-112). The older loop in Console.cpp:11710-11713 guards this case (`if (most <= 0 || most > 4096) most = 4096`); this one does not.

**To see it.** macOS 11 or later, where I believe the kernel accepts an infinite limit from an ordinary process and caps it internally. Open a second show, or edit a Pd patch, then quit the first Go.dot with the other still open. The child inherited the listening sockets, so ports 5010 and 8010 stay taken with nobody answering: B50 as reported. On Linux the infinite limit is refused and the mend works.

**Suggested fix.** Treat a result of nought or less as a fixed bound (`most = most <= 0 ? 65536 : std::min (most, 65536)`), as Console.cpp does; or on macOS spawn with POSIX_SPAWN_CLOEXEC_DEFAULT, as PipedChild does.

**Test.** `tests/ProcessTests.cpp`, on a Mac.

---

## Low

### Cues

#### cue-6: After Doh! on a scene that starts on the bar, the corrected GO brings it in early, and the beat grid stays live with nothing playing, so other bar cues wait up to a bar

*New since 0.2.12; see B5.* `src/wfg/engine/cue/Runner.cpp:1344`; `src/wfg/engine/cue/Runner.cpp:11702`; `src/wfg/engine/cue/Runner.cpp:10468`

A scene the horizon prepared is now put on the grid at its GO (onGrid, gridBeat, and launchNotBefore set later by gridTick). Doh! hands the block back through unadopt, whose RunBefore snapshot has none of those fields, so the prepared block keeps them. (1) gridLive counts any unfinished run that is onGrid, so the grid stays live for as long as the pointer rests there. (2) At the next GO this branch resets onGrid, anchorsGrid and gridBeat but not launchNotBefore. gridTick sets it only when it is <= 0, so the scene's members are given the old bar's sample and start a launch lead ahead of the new bar - the fault B5 describes.

**To see it.** A sound on the bar grid plays; the pointer rests on a scene set to 'starts on: bar'. GO, Doh! before the bar comes, GO again a bar later: the scene starts 40 ms before the bar. Or: GO, Doh!, the first sound ends; fire a sound set to 'starts on: bar' with nothing playing: it is held two seconds instead of starting at once.

**Suggested fix.** Clear onGrid, anchorsGrid, gridBeat and launchNotBefore in unadopt for a run handed back as prepared or armed, and clear launchNotBefore beside gridBeat in the prepared-group branch.

**Test.** `tests/GoTests.cpp`, beside the B5 case: GO, Doh!, then GO again a bar later.

**Note.** A corrected GO given before the old bar is right. It clears once the prepared scene is used or given back.

#### cue-7: A picture due during a scene's fade-out comes up at full brightness over the fading scene and is then cut

*The §198 fix misses this case; see B8 (BXS).* `src/wfg/engine/cue/Runner.cpp:8144`

fireStop collects the pictures already in `showing` once, when the stop fires. A scene fading to its stop plays on until the fade lands, so a timeline member whose time comes during the fade still starts. A sound starting then is held down by the group's falling level; a picture gets no fade and is cut at the end.

**To see it.** A timeline scene with a picture at 0 s and another due at 2.6 s; a 2 s 'fade out and stop' stop cue on the scene fired at 1.6 s. The first picture goes to black; the second appears about 1 s into the fade at 100 %, stays there and is cut when the scene ends.

**Suggested fix.** Let a picture follow the fade of the group above it as a factor, as a DCA's trim is followed, or give a picture placed under a group that is fading to its stop the rest of that fade.

**Test.** `tests/VideoTests.cpp`: a second picture due half-way through the scene's fade.

**Note.** **The author's call**: following the scene's fade as a factor is a new rule for pictures.

#### cue-8: Deleting the next cue of an automatic sequence in the last two seconds of the one playing skips the cue after it too, or leaves a voice held by the deleted cue

*The §198 fix misses this case; see B9, B10.* `src/wfg/engine/cue/Runner.cpp:26474`

keepPhaseCurrent takes a deleted cue out of the round but does not know about the member already armed ahead (job.aheadCue, aheadRun). In Gapless or Crossfade, joinTick still places that run, which is then killed because its cue has gone, and does `++job.nextMember`. nextMember already pointed at the following cue, so that one is passed over. In Let play, the default join, the armed run is never taken and never ended: it stays armed with a voice after the sequence is over.

**To see it.** An automatic Gapless sequence of three sounds. During the last two seconds of the first, delete the second: the third never plays and the scene ends. With Let play the third plays, but the deleted cue's run stays armed until Esc. Pruning the armed-ahead member in a Gapless sequence plays it all the same and skips the next, which by reading is older than this change.

**Suggested fix.** When the cue armed ahead leaves the round, give its run back (joinTick's `abandon`) and clear aheadCue and aheadRun before the join is judged, in every join setting.

**Test.** `tests/JoinTests.cpp`: three sounds, the second deleted while it is armed ahead, in every join setting. The B9 case uses memos, which are never armed ahead.

**Note.** Before §198 any such deletion stopped the scene for good. Pruning the armed cue does the same by reading, and is older.

#### cue-9: Deleting the last cue of a looping act in its second round still leaves the act playing for ever, its footer not run

*The §198 fix misses this case; see B9.* `src/wfg/engine/cue/Runner.cpp:20631`

For a manual group, keepPhaseCurrent decides a deleted cue was 'already reached' when any child of the group run has ever been of that cue. From round two on, the run it had in round one answers yes. The deleted cue stays in the round as its last member, and the act waits for it to be fired. `job.phaseRuns` holds the runs of the round in progress; the whole history is asked instead.

**To see it.** A manual act of two cues with loops 2. GO both, GO the first again (round two), then delete the second. After ten seconds the act still reads playing and its footer has not run. In round one the same deletion ends the act properly.

**Suggested fix.** Ask only the runs this round has taken (job.phaseRuns) and children no job has taken, not every child the group has had.

**Test.** `tests/GoTests.cpp`: the B9 case again with `loops` 2 and the deletion in round two.

#### cue-10: A scene on standby whose first sound was not found in time is not made ready again when the file is found, and GO plays the scene without it

*The §198 fix misses this case; see B115.* `src/wfg/engine/cue/Runner.cpp:22946`; `src/wfg/engine/cue/Runner.cpp:5633`

B115's mend clears armedStandby when the file is found, which makes the hook ask for the standby again. For a top-level sound that arms it afresh. For a scene, or a cue inside one, it is `run.prepare`, and prepareStandby skips any cue that already has a child under the block unless Doh! took it back. The failed run is such a child, so nothing is armed. The GO then adopts that finished run as the member already played, and the sound is not heard.

**To see it.** A performance on a slow share opened with the pointer on a scene. The scene's first sound is not answered within 40 ms and fails as media-missing; the disk answers afterwards. The scene is not made ready again, and at GO it runs with that sound silent.

**Suggested fix.** In prepareStandby, do not count a child that failed as media-missing (or rendering) as already there, and mark it taken so the scene's entry does not adopt it.

**Test.** `tests/GoTests.cpp` with `HeldDisk.h`: the missing file inside a scene. The B115 case asks the locator only.

### Main and backup

#### pair-5: With two networks whose delays differ by more than about 20 ms, quick commands given on a main that follows a backup can still arrive out of order

*The §198 fix misses this case; see B30.* `src/wfg/engine/pair/Presence.cpp:227`

B30's mend keeps relays on one live path only in the Dialler (PeerLink.cpp:1892-1922). The other direction does not use it. A main that follows has no dialled path, so `toLeader` (Console.cpp:7256-7263) sends down `presence.relayChannel()`, which Presence::take sets to whichever server connection was heard from last, on every message. With two healthy connections of different delay it goes back and forth, which is the defect B30 described.

**To see it.** The main has two addresses (cable and Wi-Fi). After a failure the backup leads and the main has come back and follows. The operator works at the main's window and sets the standby, then presses GO a moment later. The first goes by the slower connection, the second by the faster. The GO fires the cue before.

**Suggested fix.** Give Presence's relay route the Dialler's rule: keep the channel in use until it closes, or has said nothing for a third of a second while another has.

**Test.** `tests/PeerLinkTests.cpp`: two channels heard in turn.

**Note.** Two commands swap only when closer together than the difference between the two networks' delays: a fast fader or a macro, not a standby and a GO by hand.

#### pair-6: After a few Pause and Play pairs, or slow drift, the backup is 60 to 80 ms out and says so until somebody presses Realign, because the automatic realign looks at each correction alone

*The §198 fix misses this case; see B28.* `src/wfg/engine/Console.cpp:8292`

The offset moves in whole ticks and the smallest move is 2. The leader is asked for a new seat only when a single move is 3 or more. Moves of 2 are not added up, so after two of them what was already playing is 4 ticks out, past the 2-tick tolerance, and nothing is asked. Drift between two crystals always moves it by 2 at a time, so it never triggers.

**To see it.** A bed is playing and the operator pauses and plays the show a few times. The backup's bed is 80 ms from the main's. Both machines say `not in step` until Realign is pressed on the backup.

**Suggested fix.** Add up the moves since the last seat and ask when the sum passes the playhead's tolerance.

**Test.** `tests/FollowTests.cpp`: two moves of the offset with no seat between them.

**Note.** With the correction tried under `pair-drift`, moves are of one tick, so a sum is needed all the more.

#### pair-7: Taking a host name that does not answer out of the main's addresses still stalls the good path for as long as the look-up lasts, so the main reads the backup as gone

*The §198 fix misses this case; see B122.* `src/wfg/engine/pair/PeerLink.cpp:1790`

B122's mend hands a path given up after 2 s to a thread of its own, but an address removed by `want()` is still closed on the manager thread (`at->second->shut()`), which waits for the look-up under way. No ping and no command leaves on the other paths meanwhile.

**To see it.** On the backup, the main's addresses are a working IP and a name whose DNS server is away. The operator deletes the name in Show settings while it is being dialled, about half of the time. The good path goes silent for the length of the look-up. The main says the backup is lost, and commands given on the backup in that time are held and then refused as late.

**Suggested fix.** Give a removed path that has not opened to a closer thread, as an abandoned one is.

**Test.** `tests/PeerLinkTests.cpp`: an address taken out while its look-up is under way.

### Pictures

#### gpu-4: With a GPU reverb, about 21 ms of the old reverb tail still plays at full level each time processing starts again after ReverbEngine::reset()

*The §198 fix misses this case.* `ThirdParty/spatcore/reverb/ReverbEngine.h:162`; `ThirdParty/spatcore/reverb/ReverbFDNAlgorithmGPU.h:109`; `ThirdParty/spatcore/reverb/ReverbSDNAlgorithmGPU.h:110`; `ThirdParty/spatcore/reverb/ReverbIRAlgorithmGPU.h:120`

reset() now promises silence at the next start. For the FDN, SDN and IR GPU algorithms, algorithm->reset() is only backend->requestReset(), which clears device state at the next launch. The GpuAsyncPipeline between engine and backend keeps its output rings, which always hold the whole latency cushion (depth = ceil(20 ms / block), 4 blocks of 256 at 48 kHz) of already computed wet signal. Nothing empties them, so they are played first after the restart. The CPU algorithms have no such rings, and spatcore's new test runs only on the CPU.

**To see it.** WFS-DIY host, FDN reverb on a GPU, loud programme. stopProcessing(), reset(), later startProcessing() with silence at the input: the PA gets 4 blocks (21.3 ms) of the previous passage at its old level, then an abrupt cut.

**Suggested fix.** Give GpuAsyncPipelineT a flush for when the consumer is stopped: empty both sets of rings, holding the pump out, and write the silent cushion again. Call it from the three GPU algorithms' reset().

**Test.** spatcore's own `tests/SpatcoreTests.cpp`: `testReverbEngineResetForgetsTheTail` over a GPU algorithm with a stand-in backend.

**Note.** Not compiled into Go.dot; the fix belongs in spatcore. A host that calls `prepareToPlay` between stop and start is not affected.

#### gpu-5: A plain Hap movie whose encoder writes black as DXT1's fourth code still shows the layer below through its blacks on the projector, and the monitor now shows them solid

*The §198 fix does not take effect; see B129.* `src/wfg/engine/video/render/Painter.cpp:1229`; no test covers B129

B129's GPU half (HeldMovie::opaque forcing grade_b[3] = 1) was also put only in drawAlone, the insert path (876-877). composite() still applies gradeOf(*layer, sample, a) with useAlpha as the cue says, on a BC1_RGBA texture whose fourth code is transparent. The processor's decoder (Hap.h) was mended, so the monitor, preview and tints now disagree with the projector, where before they agreed.

**To see it.** A Hap1 file holding the block 00 00 FF FF FF FF FF FF, played by an ordinary cue over an orange fill: the projector shows orange where the file is black, while the monitor shows black.

**Suggested fix.** Apply held->opaque in composite() too, ideally in the helper shared with gpu-1, and add a VideoGpuTests case with a three-colour DXT1 block over a fill.

**Test.** `tests/VideoGpuTests.cpp`: a three-colour DXT1 block over a fill, through `Painter::canvas`.

#### gpu-6: A still wider or taller than the graphics card takes now freezes every output for about 0.2 to 0.9 s when it is read ahead or put up, because it is scaled down on the thread that draws

*New since 0.2.12; see B126.* `src/wfg/engine/video/render/Painter.cpp:516`

B126's mend calls juce::Image::rescaled inside Painter::upload, which runs on the render thread, from keepPictures while another cue is showing or from composite at GO. The software rescale of a picture this size takes hundreds of milliseconds, during which no projector, sender, card or insert gets a frame. Pictures are decoded on a thread of their own so that drawing never waits for one; this work was put back on the drawing thread.

**To see it.** A 17000 x 4000 panorama (259 MB, within the 512 MB read-ahead budget) becomes the standby while a movie plays on the projectors. The next pass rescales it and all outputs stand still for about 0.7 s, plus the copy. Before the mend it cost a copy and a failed upload.

**Suggested fix.** Scale it in PictureStore::run, on the thread that decodes, with the device's limit passed to the store or a fixed 16384. Or scale it once off the render thread and hand the smaller image over.

**Test.** Best judged on a real card: time a pass while a still over the card's limit is read ahead.

#### gpu-8: A cue moved or added after the part being kept while a movie's 'used part' is converted ends up on a file too short for it, and nothing says so

*The §198 fix misses this case; see B128.* `src/wfg/engine/video/Conversion.cpp:841`

B128's mend leaves a cue on the original only when it starts before the cut (`from < cut - 0.001`). A cue whose Range now ends after what was kept, or that starts after it, is still moved to the short HAP file. media.converted is not told the length kept, so it cannot see this. The audit's fix asked for both sides: 'if a cue now reaches outside what was kept'.

**To see it.** Movie cue with a Range from 60 to 70 s, 'used part' converted (50 to 80 s, a 30 s file). Before it is done, the out point is moved to 300 s and a second cue is put on the movie at 300 s. When it finishes, the first cue asks for 10 to 250 s and the second for 250 s of a 30 s file. The picture runs out and the conversion reads as done.

**Suggested fix.** Pass the length kept with media.converted (absent meaning to the end) and leave on the original, said, any cue whose range ends or whose start lies past it.

**Test.** `tests/VideoTests.cpp`, beside the B128 behaviour: an out point moved past the part kept.

#### gpu-9: A movie sent through a video insert is sent at another size for a frame or so at each loop point when it is not the canvas's size

*The §198 fix misses this case; see B35.* `src/wfg/engine/video/render/Painter.cpp:1791`

drawInsertPicture takes the size from sourceSizeOf, which asks the store for the movie frame again. At the jump back that is null, so the size falls back to the canvas's (768-774). B35's mend then draws the held frame into a target remade at the canvas's size, stretched to it, and sends that. The next frame is the movie's size again. The held frame's own size is known (HeldMovie::width and height) but not used.

**To see it.** A 1280x720 movie on a 1920x1200 canvas through a Spout, Syphon or NDI insert, looped over a Range. At each loop the send goes 1280x720, then 1920x1200 with the picture stretched, then 1280x720. The other program sees a sender that changes size twice, and what comes back is placed by a different shape for that frame.

**Suggested fix.** In sourceSizeOf, when the movie frame is missing and the held frame was last shown for this layer, use the held frame's width and height.

**Test.** `tests/VideoGpuTests.cpp`: a movie smaller than its canvas, through an insert, at a jump back.

### Sound and timecode

#### audio-3: In the first seconds after a show of hundreds of files opens from a slow share, a GO (or the standby's making ready) on a scene waits on the tick thread for every sound in turn, up to 40 ms each

*New since 0.2.12; see B115.* `src/wfg/engine/audio/MediaLocator.cpp:131`; `src/wfg/engine/cue/Runner.cpp:5274`; `src/wfg/engine/cue/Runner.cpp:6639`; `src/wfg/engine/cue/PictureSpec.cpp:114`

The B115 mend counts the patience from each question (`deadline = now + settings.patience`) instead of from when the name was queued. While the queue of names from the open is still being worked through, every `locate` of an unanswered name waits on the tick thread for its own look, up to 40 ms. The `held` guard does not help: it only applies when ONE look has lasted longer than the patience, and `lookingSince` restarts with every look. So a disk that answers slowly costs up to 40 ms per sound, and the Runner asks at least twice per arm (`mediaFoundAt`, then `mediaPathOf`) while there is no answer. The header still promises that such a disk 'costs the tick `patience` once'. Before the change all warmed names shared one deadline 40 ms after the open, so later questions cost nothing.

**To see it.** Open a show naming 300 files on a share that takes 10 to 25 ms a look, so the queue takes 3 to 7 s. Within that time press GO on a scene of 24 sounds, or let the standby be made ready on it. That single tick lasts 0.5 to 1.3 s; GO, Esc and running fades wait. At 2 ms a look, B115's own figure, the wait is about 100 ms.

**Suggested fix.** Keep the move to the front of the queue, but give the tick one patience in all: remember when the tick thread last waited its full patience, or how much it has waited in the last second, and do not wait again within it. The re-arm added with B115 (`notFoundYet`, `isThere`) already covers what is answered later.

**Test.** `tests/MediaCueTests.cpp`: many names queued on a slow disk, then twenty-four asked for in one tick.

**Note.** It needs a share slow enough that a look takes 5 to 25 ms, hundreds of names, and a GO in the first seconds after the open.

#### audio-4: MTC full frames that begin within about 0.2 s of a DAW's stop and keep coming at least five a second keep the code 'running': it freewheels on and members due in that time start

*The §198 fix misses this case; see B27.* `src/wfg/engine/timecode/CodeWatch.cpp:328`; `src/wfg/engine/Console.cpp:9047`

The B27 mend stops a full frame (locate) from confirming a line, but `heardAt (observation.sample)` is still called before the `observation.locate` test, and Console.cpp:9047 also calls `mtcWatch.heardAt (mtcInput.lastHeardSample())`, which counts full frames. `lastHeard` is what decides a stop: nothing heard for 4.25 frames plus the grace, about 190 ms at 25 fps. So once a code has run, full frames arriving more often than that keep it 'running', and the map freewheels past the place where the DAW stands. B27's suggested fix says a locate may move a standing code or end a running line; §198.6 says 'An MTC locate never says a code runs'.

**To see it.** A DAW plays MTC up to 01:00:00:00, stops, and repeats its full frame while parked, or sends them as the playhead is dragged straight after the stop. The MTC group's members are due at 01:00:02:00: two seconds later they start and are heard. The code is said stopped only when the full frames cease.

**Suggested fix.** In `hear (const MtcObservation&)`, return on `locate` before `heardAt`, and have the MTC input's `lastHeardSample` move for quarter frames only. Better, let a locate away from a running line end it at once, unless quarter frames follow within the four-frame rule.

**Test.** `tests/CodeWatchTests.cpp`, beside the B27 case: full frames from 20 ms after the stop, ten a second.

**Note.** Older than §198 in effect. The full frames must begin within about 0.2 s of the stop and keep coming at least five a second.

#### audio-6: A disk that fills in the last two seconds of a compressed sound's conversion still leaves a shortened WAV reported as good

*The §198 fix does not take effect; see B113.* `src/wfg/engine/audio/CompressedSound.cpp:166`; `src/wfg/engine/audio/TakeWriter.cpp:214` (last buffer only, up to 16 kB); `src/wfg/engine/audio/InputCapture.cpp:443` (last buffer, not checked at all)

The B113 mend asks `onDisk->getStatus().failed()`. On Linux and macOS the first write to meet a full disk normally succeeds in part: `::write` returns fewer bytes than asked, and JUCE's `FileOutputStream::writeInternal` sets the status only on -1. JUCE's WAV writer then sets its own `writeFailed` and refuses everything afterwards without touching the disk, so the status never becomes a failure. The loop takes the refusal for the end of the source, the flush succeeds, and the file is put in place. When the disk fills earlier, the message still blames the source ('reading it stopped at'), not the disk. No test covers this mend.

**To see it.** Convert a 10 s FLAC into a show on a volume with room for all but its last second or so. The import says it worked and the WAV is 8.2 to 9.6 s long: the case B113 described.

**Suggested fix.** Compare sizes instead: after the flush, check that the file on disk is at least the header plus the frames written times their size. In the refusal branch, tell a refused write from a short read by reading the piece first and writing it separately.

**Test.** A small full volume on Linux; the partial write is what slips through.

**Note.** On Linux the write that meets the end of the disk succeeds in part, so no error is set. Windows should be right already.

#### audio-7: After a plugin window's change could not be kept, picking another cue drops the change, stops the warning for good, and can leave the window titled with the wrong cue

*The §198 fix misses this case; see B117.* `src/wfg/engine/plugin/PluginEditorChild.cpp:763`

`sayUnkept` keeps one flag and one saved title for the window, and `takeSubject` does not reset them. When a write fails, `captureNow` returns true, so `takeSubject` goes on to the next cue, sets `dirty = false` and the new title, and the first cue's change is lost silently. `saidUnkept` stays true, so a later failure returns early and says nothing. When a write next succeeds, `sayUnkept (false)` puts back `titleKept`, which is the FIRST cue's title, on a window now editing the second.

**To see it.** The show folder is unwritable (share dropped, disk full). Change something that is not a parameter in cue A's plugin window: the title says 'Not kept'. Pick cue B: A's change is gone with nothing said. Change B: that also fails, with no warning. The folder comes back and B's state is kept: the window editing cue B is now titled 'Test gain - CUE-A'.

**Suggested fix.** Keep the warning apart from the title and rebuild the window's name from the current subject plus the warning. In `takeSubject`, keep the owed state (its bytes, name and fxId) to retry after the cue changes, or at least leave the warning up and name the cue it was for.

**Test.** `tests/EditorHelperTests.cpp`: a failed write, then another cue picked.

#### audio-8: A plugin's whole state changed on a cue while it waits for its plugin copy is still lost for that run

*The §198 fix misses this case; see B23.* `src/wfg/engine/audio/AudioHost.cpp:1651`; `src/wfg/engine/audio/HostPlayer.cpp:87`

The B23 mend keeps the shape, the switch and the parameter values with the waiting claim. A new state file takes another road: the Runner calls `requestFxState`, and HostPlayer.cpp:87 calls `audioHost.proxyLane (track, slot)->wantState (path)`. While the cue waits, that lane is the place's own stand-in, which no process answers. `claim.statePath` keeps the path from the arm, so the lent copy loads the old state. §198.6 says 'What is said to a cue waiting for its plugin copy is kept for the copy'.

**To see it.** The third cue armed with one plugin waits while its copy loads. Meanwhile the operator loads an impulse response or a preset in the plugin's window, or undoes one; the cue's `stateFile` moves. The cue then plays with the old state, once. In the test it was 12 dB too loud.

**Suggested fix.** Give AudioHost a `setTrackFxState (track, slot, path)` that goes through `tellWaiting` first (setting `claim.statePath`), use it from HostPlayer's StateWanted branch, and in `claimPlace` pass the newer path on with the values told since.

**Test.** `tests/ProxyTests.cpp`: a state written on a cue still waiting for its copy.

**Note.** The next play is right.

### OSC and network

#### osc-1: When thousands of addresses appear or go in one tick (about 30 media cues or more deleted, undone or pasted at once) and the machine is busy, a client that reads properly can be cut off, and the backup's link can drop for about a quarter of a second

*New since 0.2.12; see B136.* `src/wfg/engine/oscquery/OscQueryServer.cpp:298`; `src/wfg/engine/oscquery/OscQueryServer.cpp:988` (one frame per added address); `src/wfg/engine/oscquery/OscQueryServer.cpp:991` (one per removed); `src/wfg/engine/oscquery/OscQueryServer.cpp:1023` (one per changed value listened to)

The new cut-off (mostUnsent = 4000 frames, B136) is meant for a client that stopped reading, but publishChanges sends one text frame per address that appeared or went, all in one tick, to every connection. A media cue is about 140 addresses and a run about 50, so a gesture that adds or removes a few dozen cues queues more than 4000 frames before the single server thread can write them. sendCounted then sets givenUp, drops the rest and sends close 1008 to a client that was reading all along. Before the change nothing was cut. The backup's link is one of these connections and is cut too. Time is not looked at, only the count.

**To see it.** wfg serve with a group of 60 media cues and one client that reads as fast as it can. Delete the group, or undo the deletion: 8391 PATH_ADDED/PATH_REMOVED frames in one tick; the client gets 5400 to 6500 of them, then 'too far behind - connect again', and the socket is closed. With a backup following, the main reads 'alone', pair/linked false, for 0.25 to 0.35 s at each such edit. A press on a page or tablet in that moment goes nowhere.

**Suggested fix.** Judge by time as well as by count: give up a connection only when it is over the bound and has had nothing written for some seconds (keep when unsent last went down), as the MQTT broker now does. Or join one tick's PATH_ADDED/PATH_REMOVED into few frames. Test it with a reading client and 10,000 added addresses.

**Test.** `tests/OscQueryTests.cpp`, beside the B136 case: a client that reads, and 10,000 addresses in one tick.

**Note.** On an idle machine nobody was cut off; with half the cores busy, a reading client was. The page and the backup dial again by themselves.

#### osc-2: A MIDI Esc footswitch that sends controller messages and loses its cable within three quarters of a second of being pressed does Esc Esc at its first press once it is back: everything is cut and the footers are skipped

*The §198 fix misses this case; see B133.* `src/wfg/engine/binding/BindingBridge.cpp:1036`; `src/wfg/engine/binding/BindingBridge.cpp:695` (gateDown)

The mend of B133 lets go of state.down in inputClosed, but leaves gateDown[binding], the controller's 'last side of its middle', at true. When the switch is pressed again after the replug, midiArrived sees no rise, so it counts no press, yet still sets heard.down = true. command() then has state.down true, escalated false and pressedAt from before the unplugging, long past doubleStopTicks, and submits run.killAll at once. The new test uses a note binding, which has no gate, so it passes. A GO on such a button is ignored on its first press after the replug, for the same reason (that part is older).

**To see it.** Binding: type controlChange, control command, command esc. CC 10 = 127 (Esc pressed), the port's input closes before the 0 arrives, the cable goes back in, CC 10 = 127 again: run.killAll instead of run.stopAll. Most footswitches send CC 127/0.

**Suggested fix.** In inputClosed, under inboxGuard, also clear gateDown (and any waiting inbox entry) of the bindings whose press came in on that port; in command(), start no hold from a 'down' that came with no press. Repeat the test with a controlChange binding, pressing again after the close.

**Test.** `tests/BindingTests.cpp`, beside the B133 case at line 1241: the same with a `controlChange` binding. A note has no gate, so the present case passes.

**Note.** Only when the cable goes within three quarters of a second of the press.

#### osc-5: After a network cable has been out for half a minute on a machine with two networks, Go.dot no longer looks for devices on that network, nor announces itself there, until it is restarted

*New since 0.2.12; see B138.* `src/wfg/engine/oscquery/Discovery.cpp:324`; `src/wfg/engine/oscquery/MulticastJoin.cpp:60` (join says false for 'already a member')

B138's mend takes an address that is no longer present out of `interfaces`, to join it afresh when it comes back. When the adapter stayed and only its address went (cable pulled, Wi-Fi dropped, DHCP lease lost), the system has kept the socket's membership, so the new join is refused with 'already a member'. multicast::join returns plain false and the address is never put back. ask(), sendToGroup() and preferred() go through `interfaces`, so nothing is asked, answered or announced on that network again. Before the change the address stayed in the list and it worked again by itself. With one network only, the fallback write still serves.

**To see it.** Laptop on Wi-Fi and on a wired show network. The wired cable is out across one of the 30-second looks and goes back in, same address. From then on devices on the wired network are not asked for, and a remote looking for Go.dot there gets no answer. Devices already in the show are not affected.

**Suggested fix.** Have multicast::join return true for EADDRINUSE / WSAEADDRINUSE, or keep an address that returned in `interfaces` whatever join answers. Add a test; none covers B138.

**Test.** `tests/MdnsTests.cpp`: an address that leaves and returns on an adapter that stayed.

**Note.** Seen on Linux only.

#### osc-6: On a device with a lowered rate cap, a cue that sets a level just after another cue's fade to the same address has ended is overtaken by the fade's last value, and the device stays there

*New since 0.2.12; see B96.* `src/wfg/engine/tree/MountSender.cpp:254`

B96's turn-taking sends, of the lines waiting on one capped address, the one never sent first, else the one sent longest ago. A line is named by its run, so a newer cue's message is always 'never sent' and goes before the last value an older run's curve is still holding; the older value then goes last. Before, the queue kept the order of writing and the newer value arrived last.

**To see it.** Device without a description, rateCap 10. Automatic sequence: an OSC cue with a 1.02 s curve on /lx/level ending at 20, then a cue sending 100 to /lx/level. The desk hears ... 19.6, 100, 20 and stays at 20, at every GO.

**Suggested fix.** Take turns only among lines of the same run (owner), or never let a line overtake a waiting line of an older run on the same address.

**Test.** `tests/NetworkCueTests.cpp`, beside the B96 case: two runs, one address, a capped device.

#### osc-7: Every OSC message sent to a device without a description adds an entry that is never let go, so memory grows for as long as Go.dot runs

*New since 0.2.12; see B96.* `src/wfg/engine/tree/MountSender.cpp:306`; `src/wfg/engine/tree/MountSender.cpp:334`

The new map lineSentAt is written for every message that has a line, on any device, capped or not. Its key is the address plus the run's own identifier and the message's place (Runner::messageLineOf), so each fire of a cue makes new keys. Nothing erases them, not forgetTally, dropQueued or flush. The comment beside it says the map is bounded by the show's addresses, which is true of lastSentAt only.

**To see it.** An installation looping cues at ten messages a second to an undescribed device: about 860,000 entries a day, near 90 MB. A cue of 5000 messages leaves about half a megabyte at every GO.

**Suggested fix.** Record a line only when its device is capped, and drop the entries whose line is not in the queue at the end of a flush, or when the run is forgotten.

**Test.** `tests/NetworkCueTests.cpp`: the size of the map after a thousand fires.

#### osc-8: A verified cue of three or more messages to a silent device can still make a verified cue on another, healthy device fail with 'timeout' when both are fired together

*The §198 fix misses this case; see B51.* `src/wfg/engine/tree/MountProbe.cpp:109`

B51's mend puts verifies ahead of observations and drops a silent device's observations, but verifies of all devices still share one queue and one thread, in order, at two seconds a silent address, and are asked again as soon as they come back unanswered. The audit's suggestion of a queue per device was not taken.

**To see it.** A scene fires a verified cue of three messages to a device that is off and a verified cue to one that answers. The second is only asked after 6 s, past its 5 s, and fails with timeout, holding up what follows it.

**Suggested fix.** Let the queue pass over a device that has just been silent while another device's question waits, or give each device its own queue or thread.

**Test.** `tests/VerifiedCueTests.cpp`: three verifies on a silent device and one on a device that answers.

**Note.** Three or more messages to the silent device are needed.

#### osc-9: In a host that opens undo steps by itself, one Undo can take back two of the operator's edits when a cue-fired recall or an agent's write fell between them

*New since 0.2.12.* `ThirdParty/spatcore/control/state/TreeParameterStore.cpp:164`

beginUndoTransaction stamps undoStepOpenedMs even when getActiveUndoManager() is null, that is for an MCP-origin write or inside ScopedUndoSuppression, where no step is opened. getUndoStepOpenedMs then says a step has just opened, and a host that decides from it whether to open one lets the operator's next edit fall into the previous step.

**To see it.** Edit A; a snapshot recalled by a MIDI note under ScopedUndoSuppression calls beginUndoTransaction; 0.1 s later edit B. One Undo reverts both A and B.

**Suggested fix.** Move the stamp inside the `if (auto* mgr = getActiveUndoManager())`.

**Test.** spatcore's own `tests/SpatcoreTests.cpp`.

**Note.** Not compiled into Go.dot; the fix belongs in spatcore.

### Scripts, surfaces, MIDI ports and packaging

#### process-3: With a second identical MIDI interface plugged in that the show does not use, unplugging and replugging the one it does use still leaves its port dead and reading as bound

*The §198 fix misses this case; see B48.* `src/wfg/engine/midi/PortBinder.cpp:284`; `tests/MidiTests.cpp:1186`

there() still lets the name answer for a port that knows its identifier, unless another port of the show is bound to the device of that name. A twin no port names therefore counts as this port's device, so the port is neither let go of nor opened again. The exception is meant for a device moved to another socket. It is not needed for a port that is still bound: its handle is dead in any case, and once let go it would be found by name.

**To see it.** Two D700s, or two interfaces of one name, on the machine; the show has a port on usb#1 only. The usb#1 cable comes out and goes back in. At the first look only usb#2 is listed and the port counts as there. At the second look both are listed. The port keeps a dead handle, reads as bound, and Rescan does not help.

**Suggested fix.** In portsToRetry, judge a side that is bound and has an identifier by the identifier alone. Keep the name fallback only for deciding what to open.

**Test.** `tests/MidiTests.cpp`: the twin present and used by no port.

#### process-4: On a Mac whose Go.dot log folder belongs to root, Go.dot still does not start and says nothing

*The §198 fix does not take effect; see B173.* `packaging/macos/launch.sh:37`

The mend tests the log with `: >>"$log"` inside an `if`. `:` is a POSIX special builtin, and in a POSIX shell a failed redirection on a special builtin ends a non-interactive script at once, `if` or not. launcher.c runs the script as `/bin/sh`, which on macOS is bash in POSIX mode. So `log=/dev/null` is never reached when the folder exists but the file cannot be made, which is the case the comment names, 'one left by a run with sudo'. A folder that cannot be created is handled, because mkdir fails first. go.dot.sh on Linux runs under bash proper and is not affected.

**To see it.** Go.dot was once run with sudo, so ~/Library/Logs/Go.dot is root's. Double-click Go.dot.app: launch.sh ends on that line with its error going nowhere, and no window opens.

**Suggested fix.** Use a command that is not a special builtin, such as `touch "$log" 2>/dev/null` or `true >>"$log"`, or put the test in a subshell: `( : >>"$log" ) 2>/dev/null`.

**Test.** On a Mac: `sudo chown root ~/Library/Logs/Go.dot`, then start the app.

#### process-5: When the cable of a Mackie's extension comes out, the main unit jumps back to its first bank and drops what the hand was holding, and it does so again when the extension comes back

*The §198 fix misses this case; see B44.* `src/wfg/engine/surface/SurfaceBridge.cpp:5240`; `src/wfg/engine/surface/SurfaceBridge.cpp:911` (sameShape)

A line that cannot be reached now has its bank's port cleared. sameShape compares the ports, so the declaration after the cable goes is 'another shape'. The master's fader bank, rotary page and held strips are not carried over, everything held is released (s.owe), and the whole surface is painted from bank 1. §198's 'the others go on' therefore holds for GO and Esc but not for the faders.

**To see it.** An mcu master with an extension and 32 strips, bank 2 up, a finger riding DCA B on fader 1. The extension's cable comes out: the master goes back to bank 1, the motor moves, and the finger's movements do nothing until it lifts. Touched again, the same fader now moves DCA A. A clip held on the master's strip is released.

**Suggested fix.** Keep the declared port in each bank beside a 'reached' flag, compare the declared port in sameShape, and carry everything over. Release and repaint only the strips of the line whose reach changed.

**Test.** `tests/SurfaceBridgeTests.cpp`, beside the B44 case: the main unit on its second bank when the extension goes and comes back.

#### process-6: A Mackie extension on a MIDI interface of its own, switched off and on, still stays blank with its faders wrong

*The §198 fix misses this case; see B134.* `src/wfg/engine/surface/SurfaceBridge.cpp:2539`

The unit that introduces itself unasked is recognised by `said == box.serial`. box.serial is the first line's serial; another line's is kept only until the first has spoken. An extension has a serial of its own, so its introduction is never equal and nothing is repainted, although the code tests `bank < box.banks.size()` as if every line counted.

**To see it.** A Mackie master and an extension, each behind a DIN interface. The extension loses its power during the show and comes back: its names, lights and faders stay as it starts, until each value changes.

**Suggested fix.** Keep the serial heard on each bank and compare with that bank's own.

**Test.** `tests/SurfaceBridgeTests.cpp`, beside the B134 case: an extension with a serial of its own.

#### process-7: Adding a MIDI trigger while a sampler pad is held lets go of that pad even when its note did not move, and the held clip stops under the finger

*New since 0.2.12; see B132.* `src/wfg/engine/surface/SurfaceBridge.cpp:5300`

When the list of pad notes differs at all, every held strip is released. Only strips after the taken note change their note; those before it keep theirs, and their release would have been heard. Until this change those clips played on.

**To see it.** A pad surface from note 36, a clip with release 'hold' held on pad 36. Somebody adds a trigger, or switches on a binding, on note 42 of the same port. The clip on pad 36 is released and stops while the pad is still held down.

**Suggested fix.** Release a held strip only when its own entry changed: compare previous->padNotes[i] with box.padNotes[i], a missing entry counting as changed.

**Test.** `tests/SurfaceBridgeTests.cpp`, beside the B132 case: a trigger that takes another pad's note.

**Note.** B132's own suggested fix offered this, so it was followed and not invented.

#### process-8: A mistake in a script's async function is still lost without a word unless the handler itself returns the promise

*The §198 fix misses this case; see B141.* `src/wfg/engine/process/JsLanguage.cpp:60`; patches/JUCE-local/0004-javascript-runs-promises.patch

Only the promise a hear, tick or timer handler returns is watched. Patch 0004 now runs the queue, but a rejection nobody handles is reported nowhere: runPendingJobs drops exceptions, and no rejection tracker is set. An async function called at the top of the script, one called from a handler that does not return it, and a mistake inside a `.then` all vanish. These run now where they did not before, so a script half works and says nothing, which is what B141 described.

**To see it.** `async function main() { await null; nobody.home(); } main();`, or `godot.hear('/a', () => { go(); })` with an async go() that has a mistake. Nothing is printed and the run looks healthy.

**Suggested fix.** Set QuickJS's host promise rejection tracker (JS_SetHostPromiseRejectionTracker) in the same patch, collect the rejections still unhandled when the queue is empty, and print them through the door.

**Test.** `tests/ScriptTests.cpp`, beside the B141 case: a rejection nobody returns.

**Note.** The patch is changed with `python3 scripts/patches.py JUCE-local refresh`, never in the submodule (README, Contributing).

#### process-9: The licences folder in a download leaves out several libraries that are in the program, SoundTouch (LGPL) and QuickJS among them, while the notices say every text is there

*The §198 fix misses this case; see B174.* `cmake/WfgInstall.cmake:126`; `THIRD_PARTY_NOTICES.md:196`; `THIRD_PARTY_NOTICES.md:256`; `THIRD_PARTY_NOTICES.md:335`

THIRD_PARTY_NOTICES.md now says 'the texts themselves are in the licences folder beside this file, one a library', and §198.12 says each library's text is installed. The list has none for SoundTouch, which the notices themselves say is compiled into every binary (LGPL-2.1-or-later); for QuickJS (MIT, its text only in a header of the source tree, which choc's own LICENSE does not repeat); nor for Simple-Web-Server, asio, the SHA-1 code of juce_simpleweb, or Signalsmith Linear. The QuickJS entry also still says 'nothing of it is modified', which patch 0005 made untrue in this same round.

**To see it.** Somebody who redistributes Go.dot opens licences/ to meet the notice obligations and finds no text for SoundTouch or QuickJS; the notices point to headers that are not in the download and deny a change that was made.

**Suggested fix.** Add texts for the missing ones under packaging/licences, as was done for libsamplerate, correct the QuickJS entry, and have check-pins.py compare the notices' headings with the list.

**Test.** `scripts/check-pins.py`, so that it cannot come back.

#### process-10: On a Windows machine upgraded from an earlier version, uninstalling Go.dot still deletes an example show somebody saved work in

*The §198 fix misses this case; see B172.* `packaging/windows/go.dot.iss:95`

`uninsneveruninstall` is recorded per file by the setup that installs it. Inno Setup appends each setup's uninstall record to the one already there (UninstallLogMode is not set, and its default is append). The records of v0.2.12 and before list Examples and Untitled without the flag, so the uninstaller still deletes those files. The comment 'the uninstaller leaves them' is true only of a first install of 0.2.13 or later. The upgrade itself is mended.

**To see it.** Go.dot 0.2.12 is installed, then 0.2.13 over it. Work is saved in Examples\Process examples. Go.dot is uninstalled: show.xml and state.xml are deleted without a word.

**Suggested fix.** Ask in [Code] at uninstall and keep the two folders, or set UninstallLogMode=new for this version, which would leave the old version's other files behind.

**Test.** On Windows: install 0.2.12, then the new version over it, save in an example, uninstall.

**Note.** Read, not run: it rests on how Inno Setup keeps its uninstall record. **The author's call** which way to mend it.

### Window and web page

#### window-5: The web page's greyed buttons now work: a tap on Save in a locked show saves it, and greyed Undo, Redo and pair buttons send their command

*New since 0.2.12; see B79.* `clients/console/views/transport.js:185`; `clients/console/gestures/press.js:42`; `clients/console/gestures/press.js:49`

Every [data-cmd] button went from `click` to pointer events. A browser holds back `click` on a disabled button, but Chromium still delivers pointerdown and pointerup to it, and onPress does not look at button.disabled. views/strip.js disables Save under the lock so that a show is not saved during a performance (decision W), and gestures/keys.js honours that for Ctrl+S, but the button itself no longer does. Undo, Redo and the greyed pair buttons are refused by the engine, so they only bring a refusal banner.

**To see it.** Lock the show and tap the greyed 'save' on the page: document.save is sent. The engine accepts a save under the lock, so the show file is written during the performance.

**Suggested fix.** In onPress, return from pointerdown and pointerup when button.disabled is true.

**Test.** `tests/console/press.test.mjs`: a disabled button.

**Note.** The engine takes a save under the lock on purpose; the greyed button is this page's manners (decision W).

#### window-6: In Load to time, typing -1 no longer aims before the cue: it is ignored and the box goes back to the old time

*New since 0.2.12; see B71.* `src/wfg/client/ui/HistoryPanelComponent.cpp:417`

The mend of B71 reads the box with model::typedTime, which returns nothing for a negative number (TimeText.cpp, `*value < 0.0` gives nullopt). The new code treats 'no value and not the word before' as unreadable and restores the box. Its own comment says 'a number below nought is before the cue', and the code after it still tests `*seconds >= 0.0`, but a negative value can never get there. At d678e82, -1 was read as before the cue.

**To see it.** A list is aimed at 90 s into a cue. Type -1 (the value the engine and the web page's slider use for 'before') and press Return, then Load and GO. The box shows 90 again and the cue starts at 90 s instead of at its top.

**Suggested fix.** Before typedTime, read the text with model::typedNumber and take a value below nought as before the cue.

**Test.** A window test on `HistoryPanelComponent`, or `tests/ClientTests.cpp` if the reading moves into the model.

#### window-7: A canvas's level (0 to 100 %) in Show settings > Video still refuses a decimal comma, such as 87,5

*The §198 fix misses this case; see B163.* `src/wfg/client/ui/ShowSettingsWindow.cpp:9142`

B163 cited two places: the inspector's commitField and the video page's cell editor (ShowSettingsWindow.cpp:9129 at d678e82, now commitCell). Only the first was mended. commitCell still sends what was typed as it is, so '-3,5' in a canvas's Level cell goes to the engine as text for a decimal row and is refused. §198.11 says 'A decimal comma is taken by every number box'.

**To see it.** Show settings, Video: click a canvas's Level, type 87,5 and press Return. The level does not change, and the engine's type-mismatch, which does not mention the comma, is the only word about it.

**Suggested fix.** In commitCell, pass the text of a numeric cell (level, width, height) through model::withPoint before sending.

**Test.** `tests/ShowSettingsUiTests.cpp` (Windows only).

**Note.** The level is a percentage: try `87,5`. The DCA curve cell goes through the same function.

#### window-8: Opening a very large show without its media makes the desktop window sluggish, because each refresh compares every missing file with every cue

*New since 0.2.12; see B158.* `src/wfg/client/model/Problems.cpp:1047`

The mend of B158 finds the cue of each problem with a triple loop at the end of fileProblems: every problem, over every cue in needs.keysOf, over every key. It also goes on through the rest of the map once the cue is found. fileProblems is called on every pass of the window (Client.cpp:4124, 25 times a second, on the message thread), not only when something changed. The cost is the number of problems times the number of cues.

**To see it.** A list of 1,000 sounds is opened on a machine that does not have the media folder. Every pass spends about 25 ms in this loop, more than half of the 40 ms between passes, so clicks, menus and a GO from the window are answered late. At 500 cues it is about 6 ms a pass. With a few missing files it cannot be noticed.

**Suggested fix.** Set Problem::cue where each problem is made: the cue is known there for file:, range: and lost keys, and can be added to soundSaid. Otherwise build one map from key to cue in needsOf, when the rows are built.

**Test.** `tests/ProblemsTests.cpp`: a thousand missing files, timed.

### The document

#### document-2: Undo can now leave a show that saves and then refuses to open, because the agent's value is put back against a step that was just undone

*New since 0.2.12; see B109.* `src/wfg/engine/document/ShowDocument.cpp:2202`; `src/wfg/engine/document/ShowDocument.cpp:2235`; `src/wfg/engine/document/ShowDocument.cpp:2266`

putAgentValuesBack writes the agent's old value straight onto the node after JUCE's undo. It asks none of the questions the write door asks. When the operator's step also changed what makes that value legal, the two no longer agree: an output's width against a route's gains, or a device's root against its inputs' addresses. Before this change Undo restored both sides together and the show stayed valid.

**To see it.** With the AI Agent on: the operator widens a 2-channel output to 3 (the route's gains are reshaped in the same step). The agent sets that route's gains to '1 1 1'. The operator presses Ctrl+Z. The width goes back to 2, the gains stay '1 1 1', and the saved show is refused at the next open. Likewise the operator retypes a device's root from /wfs to /wfs2, the agent re-aims its input to /wfs2/input/5, and the operator presses Undo: root /wfs, input /wfs2/input/5, refused.

**Suggested fix.** Put each value back through setAttribute's judgement on no history and leave it undone when refused. Or, after the put-back, run the reopen checks on the touched objects and drop the agent values that fail.

**Test.** `tests/AgentHistoryTests.cpp`: undo of a bus width, and of a device root, after the agent has written against the new value; then write, read and expect no refusal.

**Note.** A Redo makes the show valid again, and the save line warns.

#### document-7: An identifier worked out for a locked sound's slice is still given twice, so an Undo across the agent's and the operator's work makes a show that does not open

*The §198 fix misses this case; see B103.* `src/wfg/engine/document/ShowDocument.cpp:3300`

Section 198.12 says an identifier worked out from a cue is given once. The mend is in derivedIdFor only. keepSoundsWith derives the ids of a locked sound's ranges and sections with its own copy of the same hash (lines 3300-3314) and checks only that the name is free now, not that a deleted node of that name waits in a history.

**To see it.** A sound locked to a movie with a slice; the operator unlocks it and deletes the slice; the agent locks the sound again (the slice gets the same id); the operator presses Undo. Two Range nodes carry one id and the saved show is refused, 'duplicate id'. The other order, where the agent deletes, the operator relocks and agent.undo follows, does the same.

**Suggested fix.** Use one derivation for both places. Better, refuse or rename on the way back in: when an undo re-adds a subtree, check its ids against the show.

**Test.** `tests/AgentHistoryTests.cpp` or `tests/VideoTests.cpp`: unlock, delete the slice, relock by the other party, undo.

#### document-8: When the show's folder has been moved away and the show is back to its saved state, the autosave makes the folder again at its old place and says the show is saved

*New since 0.2.12; see B3.* `src/wfg/engine/document/Bundle.cpp:1851`

The mend of B3 removed the folder check from the autosave handler, relying on the writer to refuse a folder that has gone. The writer refuses only for a job of kind autosave (DocumentWriter.cpp, case autosave). When the show's bytes equal the last save, the handler turns the job into kind save (lines 1851-1852). Bundle::save starts with folder.createDirectory(), so the folder is invented and the save lands. Before, the handler's check stopped this path too.

**To see it.** With a show open, rename or move its folder in the file manager, or pull the stick whose mount point disappears. Make an edit and Undo it. Two seconds later the automatic save creates a second show folder under the old name (on a removed volume, on the internal disk), the unsaved dot goes out and no error is shown. Later saves go there, while the operator's renamed folder stays behind.

**Suggested fix.** Mark the job as unattended and have the writer refuse a missing folder for it, whichever kind it became. Add the as-saved case to the test.

**Test.** `tests/BundleTests.cpp`: the rewritten missing-folder case, with a show back to its saved bytes.

**Note.** A save by hand recreates the folder on purpose. This is about the save nobody asked for.

#### document-11: The test that says an aux pasted into itself is refused whole never pastes onto an aux, and the check it stands for cannot be reached

*A test that does not test it; see B22.* `tests/CuePartTests.cpp:751`; `src/wfg/engine/document/CueParts.cpp:530`

The test 'cue parts: a send to an aux is pasted as a send to a mix is, and an aux into itself is refused whole' only pastes between sound cues. The code it names, the closesALoop pass in pastePart (CueParts.cpp:530-534), is never reached for an aux: the 'sends' part fits Media and Mic only (CueParts.cpp:61), so a rack channel is refused type-mismatch before any write.

**To see it.** Remove the closesALoop loop from pastePart: the test still passes. Paste sends onto an aux: the answer is 'type-mismatch' with no words, not 'an aux cannot send into itself'. The show is unchanged, so nothing is lost.

**Suggested fix.** Drop the unreachable check and that half of the test's title, or assert the refusal that does happen.

**Test.** It is the test itself: `tests/CuePartTests.cpp:751`.

### The Live importer

#### import-8: A bus fade-in launched with an unwarped, transposed Live clip runs at the clip's new speed: twice as long an octave down

*New since 0.2.12; see B144.* `src/wfg/engine/import/AlsWalk.cpp:1583`

B144's mend sets sound.rate to 2^(semitones/12) for an unwarped clip and divides the pre-wait by it. Another track's curve over a sound that does not loop is still put on the file's seconds by onFile as if the file played at its own speed. The lane is therefore stretched by 1/rate in the room.

**To see it.** An unwarped drone at -12 semitones, not looping, goes into a bus whose clip, launched in the same scene, rises from the bottom to 0 dB in 5 s. In Live it is up after 5 s. In the imported show the lane reaches 0 dB at second 5 of the file, played at half speed, so after 10 s. Before the change the speed was 1 (wrong pitch) and the fade took 5 s. The report does not mention it.

**Suggested fix.** When a level or send curve comes from another track's clip and the sound is unwarped, map room time to file time with sound.rate, or make the curve a fade as is done for a loop.

**Test.** `tests/AlsWalkTests.cpp`: an unwarped, transposed, non-looping clip under a bus curve.

#### import-9: A Live return or bus that is switched off is left out of a sound without a word when the sound also goes somewhere else

*The §198 fix misses this case; see B65.* `src/wfg/engine/import/AlsWalk.cpp:1741`

The note 'its way out goes through ... which is switched off in Live' is written only when no route at all is left (routes.empty()). B65's fix and §198.10 say that what a switched-off return silences is silent and said.

**To see it.** Every sound goes to return A, and to a reverb return B whose activator is off. After import the sounds have no send to B, B is there with its fader and devices, and import-report.md has no line saying that B was off or that the sends were left out. Somebody who expects the reverb has nothing to tell them why it receives nothing.

**Suggested fix.** Say it once per switched-off group, bus or return that a sound's path crosses, whether or not other paths are left.

**Test.** `tests/AlsWalkTests.cpp`: one of two returns switched off, and the note expected.

---

## Low, and older than §198

Met on the way. Nothing that changed caused them.

#### gpu-7: Rarely, a title jumps to another size for a frame while a warp corner is dragged, on a canvas that is not 1920x1080

*Older than §198; see B124.* `src/wfg/engine/video/VideoRenderChild.cpp:4169`; `src/wfg/engine/video/VideoRenderChild.cpp:4165` (displaysMoved lost when the read fails); the canvas tints, monitor previews and the --no-window probe use the same empty reading

B124 keeps the last configuration read well in the render loop and in the OpenGL window. The renderer's message thread, which reads it a hundred times a second, still goes on with an empty ConfigReading when a read falls inside a write. textWant (4300-4313) then finds no canvas and asks for the words at 1920x1080. TextStore draws them so and that drawing is shown until the right one has been made again. A display change noticed on such a pass is also lost, because followDisplays reports it only once.

**To see it.** 3840x1080 canvas with a text cue up, an output's warp corner dragged. One of the message thread's reads falls inside a configuration write: the title is redrawn as if the canvas were 1920x1080 and shown stretched on the wall until it is drawn again.

**Suggested fix.** Keep a goodConfig in Session as in the other two readers and use it for everything after the read. Remember displaysMoved until a bind has used it.

**Test.** `tests/VideoHostTests.cpp`: a configuration read that falls inside a write.

**Note.** Smaller than first told: a frame at most. The display change lost on such a pass is the worse half.

#### cue-11: A script or process cue fired straight after a double Esc still does nothing

*Older than §198; see B101.* `src/wfg/engine/cue/Runner.cpp:1274`

B101's exception for a run a double Esc has cut (`fireAtOnce && beingKilled`) was put on the media and mic test only. The test just below, for process-like cues, still answers with the killed run while it is ending, so the fire is recorded as applied and starts nothing.

**To see it.** A control system sends run.killAll and cue.fire of a running script cue back to back: the cue stops and is not started again. A picture cue in the same place is started.

**Suggested fix.** Apply the same beingKilled exception to the process-like test, and to the sampler-group test below it.

**Test.** `tests/GoTests.cpp`: `run.killAll` and `cue.fire` of a script cue in one tick.

#### document-6: Retyping a device's root while a cue waits to be verified by it still saves a show that does not open again

*Older than §198; see B104.* `src/wfg/engine/document/ShowDocument.cpp:3046`

The B104 mend makes a retyped prefix take the device's Slots with it. OSC cues that wait for 'verified' under the old root are not moved or asked about. reopenRefuses for a Mount looks at triggers only (line 761), and the reader then finds the cue 'under no mounted namespace'. Dropping one root of a device with several does the same. Section 183.3 left the wider family open (device deleted, readback changed) but does not name the root, and 198.12 now claims the retype keeps a show openable for inputs.

**To see it.** Device /desk, an OSC cue to /desk/scene with Wait on 'verified'. In Show settings retype the device's root to /desk2. Accepted; save, close, open: refused, '"/desk/scene" is under no mounted namespace'. The save line warns.

**Suggested fix.** On a prefix write, either move the verified cues' addresses with the slots, or refuse with the cue named when one would be left with no device that can be asked. A reader warning in place of the refusal would close the whole family.

**Test.** `tests/DocumentTests.cpp`.

**Note.** §183.3 already records this family as owed and leaves it to **the author**.

---

## How it was done, and what was not covered

Nine reviewers read one area each, and nine more tried to disprove what the first had found. They refuted nothing and lowered
nine findings from Medium to Low. Every Medium was then read again, and its reproduction run again, except for `gpu-3`,
`audio-2`, `osc-3` and `osc-4`, which were read only. `window-4` was put back up to Medium.

- **Nothing was run on Windows, macOS, a real graphics card or a real device.** Findings about them come from the shared code run
  with made-up input, and from reading.
- **No real Live or QLab file** was imported beyond the repository's fixtures.
- **Lightly read**: the old `--renderer=gl` window, the Direct3D and Metal output, the AJA and DeckLink code, the CUDA, HIP and
  Metal kernels of spatcore beyond their reset, `Summary`'s wire format, and hostile numbers in a position from a peer.
- **No fault was found** in spatcore's OSC ingest queue, its send matrix or its patch matrix, nor in the close timer added to
  juce_simpleweb. spatcore's own tests pass.

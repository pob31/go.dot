# Code audit, 2026-12-26

Audited at commit `d678e828` (v0.2.12). Nothing in the product was changed.

**In short.** No lock or allocation was found in Go.dot's own audio-callback code, replacing files on save held
up, and undo then redo survived some 120,000 random document commands, with the few exceptions listed. One
finding is high: on an ordinary Linux desktop the system can kill Go.dot while
somebody drags a fader. The rest gather in five places:

- **mends of the last audit that reach only some of the cases**: 31 findings here follow from one;
- **edits that save a show which then does not open**, still, by other doors than the last audit's A9;
- **the web page on a tablet**, where a second finger or an open sheet can swallow GO and PANIC;
- **main and backup**, which can say "in step" when they are not;
- **the Live and QLab importers**, read whole for the first time, which lose or change sound without saying so.

| | High | Medium | Low |
|---|---|---|---|
| Described here | 1 | 85 | 96 |
| Security findings, held back | 0 | 1 | 1 |

**The two security findings are counted and not described**, because the repository is public and they are
not fixed. They were handed to the author separately. Neither lets somebody outside the network in.

This audit read more code than the last and in smaller pieces, so its count says little about whether the
code got better or worse in two days.

## How to read it

Sixteen reviewers read the code by area, then four more read what those had left. Every finding then went to
another reviewer whose job was to refute it, and only what survived is here.

- **Seen** (169): the second reviewer reproduced it, on Linux, against a build of this commit or a small program
  linked to the real code. Unless the text says so, that is not the same as seen in the window by hand.
- **Read** (13): traced through the code only. Treat the cause as likely and the fix as unproven.
- *After the mend of A9*: the finding comes from that mend, or is a case it did not reach. The A and AG labels
  are those of the audit of 2026-12-24; namespace draft §182 to §191 say how each was mended.

Severity is for a live show. *High*: the show stops, or GO or a stop fails, from an ordinary gesture. *Medium*:
wrong output, a stall or lost work in a plausible situation, or something worse that needs a rare one. *Low*:
minor, or rare and recoverable.

Line numbers are those of `d678e828`. Paths under `engine/` and `client/` are in `src/wfg/`. The labels B1, B2...
are only labels. The fixes are suggestions, and none was tried.

**Not available here**: Windows, macOS, real audio interfaces, MIDI and USB hardware, graphics cards, capture
cards, projectors, iPads, and real QLab or Live files beyond the repository's fixtures. Findings about them are
marked Read, or were seen with something standing in.

## What to do first

1. **B1**: Linux kills the process during a fader drag in a large show. The plugin worker already has the
   mend it needs; the show's clock does not.
2. **B2**: a client connecting or leaving as a cue starts can crash Go.dot. The mend is a few lines, and two
   sanitizers show the fault.
3. **B13, B15, B16, B14, B17**: shows that save and then do not open. The last audit called this kind high; these
   need rarer gestures. One test that saves and reopens after every accepted command would hold them all.
4. **B79, B80, B81, B82**: on the web page a GO or a PANIC that does nothing, or a GO that arrives seconds late.
   Anybody who runs a show from a tablet should put these first.
5. **B44**: a Mackie's extension losing its cable silences the master's GO and Esc too. Since the mend of A40
   it happens at once, in the middle of a show.
6. **B9, B8, B7**: deleting a cue ahead of a running sequence stops it for good, and two ordinary ways to fade
   a picture out do not fade it.
7. **B3**: an autosave still asks the disk a question on the show's clock.
8. **B69, B56**: two more ways to end the process, one from the warp editor, one from a script.
9. **B28, B29, B30**: before relying on a backup.
10. **B49**: a new install's first show is not on port 5010, where the guide sends people.

**31 findings follow from the last audit's mends:** B1, B3, B4, B11, B13, B14, B15, B21, B23, B30, B31, B44, B48, B50, B56, B70, B76, B94, B95, B97, B102, B104, B114, B115, B118, B120, B123, B133, B150, B169, B174. They are worth taking
together, while that code is fresh. The commonest shape is a check or a rule put on one door and not on its
neighbours.


---

## High

### B1. On an ordinary Linux desktop, dragging one fader in a show of several hundred cues can end Go.dot at once: the system kills the process, with no message and no crash report

**Seen.** *After the mend of AG10.* `engine/app/RealtimeRights.cpp:87`, `engine/app/RealtimeRights.cpp:121`, `engine/clock/TickThread.cpp:225`, `engine/app/RealtimeRights.h:42`

A user without real-time rights gets them through RealtimeKit, on condition that no real-time thread uses 200 ms of processor without sleeping; past that the kernel kills the whole process. Every tick that applies a command rebuilds the show's part of the tree, and when that takes longer than a tick the clock starts the next one with no pause, so a stream of commands from a drag or a talkative console reaches 200 ms within a fraction of a second. On this 2.1 GHz virtual machine, busy with other work, 300 cues were enough and 200 were not; by the draft's own figure of 15-16 ms for 500 cues, the author's bench would need roughly 600. Users in the audio or pipewire group, macOS and Windows are not affected. Work since the last autosave is lost.

Seen beside it: with the stand-in RealtimeKit, Go.dot reported realtimeBy as "none", its word for a refusal, although the class had been granted. The kernel adds a reset-on-fork flag to the policy it reports, and the check compares for equality. This will also happen on real desktops if the real daemon sets that flag, as I believe it does (not checked here).

*Reproduce.* On a Linux desktop session with rtkit, as a user in neither the audio nor the pipewire group, open a show of 600 cues or more (fewer on a slow machine) and drag a cue's level up and down for a few seconds. Without rtkit: start wfg serve as a user allowed real-time scheduling, set the limit with prlimit --rttime=200000:200000 --pid &lt;pid>, and send level changes to one cue at 50-60 a second. The process ends with signal 9.

*Fix.* In TickThread::run, take a very short sleep whenever about 100 ms have passed since the last real one, as the plugin worker does; and set the soft limit below the hard one, with a SIGXCPU handler that gives up the real-time class instead of dying. The lasting mend is not to rebuild the show half on a tick that moved nothing in it. Mask the reset-on-fork flag when reading the policy back.


---

## Medium


### The program and the show's clock

#### B2. Go.dot can crash when a tablet, page or OSCQuery client connects or drops at the very moment a cue starts or ends

**Seen.** `ThirdParty/juce_simpleweb/SimpleWebSocketServer.cpp:87`, `ThirdParty/juce_simpleweb/SimpleWebSocketServer.cpp:366`, `ThirdParty/juce_simpleweb/SimpleWebSocketServer.cpp:373`, `ThirdParty/juce_simpleweb/SimpleWebSocketServer.cpp:380`

When a cue starts or ends, the show clock's thread tells every connected client about each address that appeared or went. It walks the server's list of connections without holding the list's lock, while the server's own thread adds and removes entries as clients come and go. If a client leaves during that walk, the clock's thread reads freed memory and the whole process can end. The window is very short, so it is rare for any one disconnection, but it needs nothing abnormal and it ends the show.

*Reproduce.* With an AddressSanitizer build, run `wfg serve` on any show, make a dozen memo cues of half a second, send `cue.fire` for them about 20 times a second over OSC, and let four WebSocket clients connect and leave after 0 to 30 ms, again and again. Here it stopped within three seconds with a heap-use-after-free in SimpleWebSocketServer::send.

*Fix.* In SimpleWebSocketServer::send and sendExclude, take connectionMap's lock only to copy the shared pointers into a vector, then send outside it. Or make that copy in OscQueryServer::broadcastText.

#### B3. When the disk or network share the show is on stops answering, the automatic save about two seconds after an edit stops GO, Esc and everything else until it answers

**Seen.** *After the mend of A7.* `engine/document/Bundle.cpp:1765`, `engine/Console.cpp:9206`, `engine/document/DocumentWriter.cpp:628`, `engine/audio/EditRenderer.cpp:518`

Before an autosave is handed to its own thread, the show's clock asks the disk whether the show's folder is still there. On a healthy disk that is nothing; on a share that has dropped, or a disk waking up, the clock waits as long as the disk does, and GO and both stops wait with it. While the show stays unsaved it is asked again every thirty seconds. §188 moved the same kind of question off the clock for sounds and pictures but missed this one. It needs an unsaved edit and a show kept on a share or a sleeping disk, so it is uncommon; a share that never gives up would hold the clock for good.

*Reproduce.* Open a show from a network share, change a cue's name, unplug the network within two seconds, wait for the autosave and press GO on any cue: it does not fire until the system gives up on the share. Without a share: preload a small library that makes stat on the show's folder take 5 s, and watch /godot/engine/tick stop.

*Fix.* Drop the check from the handler. The writer thread already makes the same one and can report the failure in the log when its job completes. Have the edit renderer's own thread delete old renders too.

#### B4. A looping scene slows every tick as its history grows, until the show falls behind: in an hour or two at one cue a second, sooner for a faster loop

**Seen.** *After the mend of A4.* `engine/cue/Runner.cpp:4231`, `engine/cue/Runner.cpp:4254`, `engine/cue/Runner.cpp:9095`, `engine/cue/Runner.cpp:21130`

For a scene that is playing, Go.dot asks each tick whether it can be scrubbed, and to answer it looks up every cue run the scene has ever made. That lookup also wakes runs that had been set aside as finished, so the cost grows with the square of the history. A tick lasts 20 ms and is full somewhere between 4000 and 7500 past members. After that GO, stops and fades run later and later. The previous audit's A4 mended one such walk, and its own reproduction still slows down. A preshow of whole songs never gets there; a chase of OSC or MIDI cues, a fast loop or an all-day installation does. Two smaller walks, over the scene's children and over every run for the DCA reset, grow with the history too.

*Reproduce.* 1. Make a timeline group with four memos and loops set to 0. 2. GO it and leave it running. 3. Watch /godot/engine/tick: after a few thousand members it no longer advances by 50 a second. In a test, time Runner::beforeTick at 100, 1000 and 4000 runs of that scene.

*Fix.* In seekableNow, look runs up through a const reference to the table and ask only about unfinished children. Walk the current runs in resetDcasLetGo, and give the group passes a list of children that leaves out settled ones. Extend the M68 cost test to a looping scene.


### GO, stops, sequences and Doh!

#### B5. A scene at the top of a list ignores its own pre-wait, and its 'starts on: bar', whenever the pointer has rested on it before GO

**Seen.** `engine/cue/Runner.cpp:1322`, `engine/cue/Runner.cpp:2000`, `engine/cue/Runner.cpp:5522`, `engine/cue/Runner.cpp:1351`

When the pointer rests on a scene, Go.dot prepares it within a tick or two, and GO then adopts that prepared scene. That path starts the scene at once: it never looks at the scene's pre-wait and never asks the beat grid when it may start. Only a GO given before the scene is prepared honours them, so in ordinary use the wait is always skipped. A scene inside a running act is not affected. The Live importer writes 'starts on' onto groups, so imported scenes are affected too.

*Reproduce.* 1. At the top level of a list, make a timeline group holding one sound and give the group a pre-wait of 2 s. 2. Put the pointer on it, wait a second, press GO: the sound starts at once instead of two seconds later. 3. For the grid, start a sound set to 'starts on: bar', then GO a scene with the same setting: it starts at once instead of on the next bar.

*Fix.* In the prepared-group branch of armInternal, copy the waits and `quantise` from the cue, call quantiseLaunch, and when there is a wait adopt the run as `waiting` with its due tick; run.fire already releases a prepared job. Also hand the group's bar sample to members armed ahead of the GO: without it they start 40 ms before the bar even on the path that waits.

#### B6. A persistent bed taken out with a 'Fade out and stop' fade cue comes back at full level on the next GO

**Seen.** `engine/cue/Solver.cpp:2109`, `engine/cue/Solver.cpp:1671`, `engine/cue/Solver.cpp:1875`, `engine/cue/Runner.cpp:7739`

After each GO, Go.dot checks the persistent section and leaves out any bed that an earlier cue has stopped, but it looks only at transport cues. A fade cue with 'stop when done' stops the bed just as well and is not counted, so the next GO starts the bed again from its top at its written level. The right-click menu's 'Fade out and stop' makes exactly this kind of fade. Load to time has the same gap: a looping sound ended by such a fade is planned as still sounding, silent if the fade moved the level, audible if it moved only the speed.

*Reproduce.* 1. Put a looping sound in a list's persistent section. 2. In the list, right-click it and choose 'Fade out and stop', and add two memos after that fade. 3. GO until the bed is playing, GO the fade, wait for silence, then GO the next memo: the bed starts again at full level. Replace the fade with a stop cue and it stays off.

*Fix.* Give the solver one function answering 'which cue does this one stop', true for a transport that is a stop and for an enabled fade with stop-when-done and a cue as its target. Use it in the three passes. From the history, count the fade as a stop only once its duration has passed.

#### B7. 'Fade out and stop', made from the right-click menu on a picture or a movie, does nothing at GO: the picture stays up

**Seen.** `engine/cue/Runner.cpp:23582`, `client/model/RowMenu.cpp:156`, `client/model/RowMenu.cpp:240`, `client/ui/Client.cpp:2933`

The menu offers 'Fade out and stop' on picture and movie rows and makes a fade with 'stop when done' and a target, but no picture value to move. At GO a picture fade with nothing to move ends at once, before its 'stop when done' is read. The list still names the cue 'Fade out and stop' followed by the picture's name, and nothing warns that it is empty. Adding an opacity move of 0 in the fade's picture panel makes it work.

*Reproduce.* 1. Right-click a picture row and choose 'Fade out and stop'. 2. GO the picture, then GO the new fade: the fade finishes at once and the picture stays on screen.

*Fix.* Have the menu write an opacity move to 0 when the cue clicked is a video cue. In fireVideoFade, keep a fade that has nothing to move but stops when done; the loop that runs picture fades already handles such a job.

#### B8. A stop cue set to 'fade out and stop' cuts a picture to black at once; aimed at a scene, it leaves the picture at full until the end of the fade and then cuts it

**Seen.** `engine/cue/Runner.cpp:8049`, `engine/cue/Runner.cpp:8337`, `engine/cue/Runner.cpp:19697`, `engine/cue/Runner.cpp:23227`

The stop cue's fade moves a sound level, which no picture follows. Aimed at a picture or a movie, it marks the run as stopping with nothing to hold it, and the layer is removed within a few hundredths of a second whatever duration was asked. Aimed at a scene, the sounds fade as written while the picture stays at full, then disappears when the fade ends. Esc and a fade cue with an opacity move both fade a picture correctly.

*Reproduce.* 1. Add a transport cue with the verb 'fade out and stop', 3 s, aimed at a picture. 2. GO the picture, then the stop: it vanishes at once. 3. Aim the same cue at a scene holding a sound and a picture: the sound fades over 3 s, the picture stays full and is cut at the end.

*Fix.* When the target's live run is a video, use releaseVideo with the cue's duration, which fades the layer and its locked sounds and owns the ending. For a group, do the same for each picture under it, or carry the group's fade into the picture's opacity.

#### B9. Deleting a cue that a running sequence has not reached yet stops the sequence there for good

**Seen.** `engine/cue/Runner.cpp:21361`, `engine/cue/Runner.cpp:21259`, `engine/cue/Runner.cpp:21240`, `engine/cue/Runner.cpp:21054`

A sequence draws its list of members when the round begins and keeps it. If one of them is deleted before its turn, or its creation is undone, the sequence asks for a cue that no longer exists, gets nothing, and waits for ever: later members do not play, a loop does not come round and the footer never runs. A manual act whose last cue is deleted stays 'playing' after its other cues have ended, footer unrun. Stopping the scene clears it. The show lock prevents this in performance; it is a rehearsal and programming fault.

*Reproduce.* 1. Make an automatic sequence of four cues, each a few seconds long. 2. GO it and, while the first plays, delete the third. 3. The second plays, then nothing: the scene stays 'playing' and the fourth never starts.

*Fix.* In the members phase, drop from the round any cue the document no longer holds, moving the sequence's place back by one when the dropped cue was before it, and judge a manual act's end on the last member still there.

#### B10. Holding the pill of a member that has already played, to drop it from later rounds, also makes the scene skip the next member of this round

**Seen.** `engine/cue/RunCommands.cpp:546`, `engine/cue/Runner.cpp:21054`, `engine/cue/Runner.cpp:21336`, `clients/console/gestures/touch.js:217`

On the web page, a long press on a member's pill in a running scene skips that member until the group ends. The engine takes it out of the round in progress too, but the scene's place in the round is a position number that does not move. If the member removed had already played or is playing, everything after it shifts by one and the next member is silently passed over. Later rounds are correct. Pills of members still to come work as intended.

*Reproduce.* 1. GO an automatic, looping sequence of four cues. 2. On the web page, while the second plays, press and hold the first one's pill. 3. When the second ends, the fourth starts: the third has been skipped, with nothing said.

*Fix.* In run.prune, take out of the round in progress only a member not yet reached, and add the cue to the pruned list for later rounds as now. Otherwise, lower the scene's position when a member before it is removed.

#### B11. Doh! on a GO pressed while a picture was fading out leaves the picture hanging part-way instead of letting the fade-out carry on, and says nothing

**Seen.** *After the mend of AG1.* `engine/cue/Runner.cpp:23651`, `engine/cue/Runner.cpp:23602`, `engine/cue/Runner.cpp:14424`, `engine/cue/Runner.cpp:14380`

Since the last audit's mend, a new fade on a picture takes over what an earlier fade was moving. Doh! notes the level at the instant of the GO, but not that a fade was under way, so it brings the picture back to that level and leaves it there. A fade-out without a stop has ended by then, so the picture stays half lit until something else moves it. One with a stop cuts it off half lit at the moment the fade would have finished. A sound in the same position gets its interrupted fade back.

*Reproduce.* Make a picture cue, then a fade to opacity 0 over 6 s, then a fade to opacity 100 over 0.5 s, both on that picture. GO the picture, GO the fade-out, wait 2 s, GO the second fade, press Doh! at once. The picture should go on to black over the remaining four seconds. It stays at about 66 %, and the Doh! report is empty. With 'stop when done' on the fade-out, it is cut at 66 % four seconds later.

*Fix.* Keep the interrupted picture fade (its end value, remaining time, shape and stop) on the touch, as is done for a sound. Have putBackPicture fade from where the picture is now to that end over the time that was left, or at least say in the report that the fade-out was not resumed.

#### B12. Doh! on a GO that stopped a scene sends the desk the start value of a curve that had already finished, so a fader the scene had brought up is pulled down; the further messages of its OSC cues are not sent back at all

**Seen.** `engine/cue/Runner.cpp:14979`

When Doh! puts back a scene the GO had stopped, it sends the desk what the scene's earlier OSC cues hold, on devices set to take back. It reads only each cue's own address and value. For a cue with a curve that value is where the curve began, so a fader faded from 0 to 0.8 before the GO is sent to 0, although nothing in the GO had touched it. The cue's further messages are left out, so what the scene's footer changed on those addresses stays changed. The report still says "put back where it would be now". It happens only where the device or the cue has its Doh! setting on "takes back", which is not the default.

*Reproduce.* Set a described desk's Doh! setting to `takeBack`. Make a timeline scene with an OSC cue riding /desk/fader by a curve from 0 to 0.8 over 0.4 s, a second OSC cue with two messages (/lx/a and /lx/b to 1), a memo with a 30 s pre-wait to keep the scene alive, and a footer setting /lx/a and /lx/b to 0. Fire the scene and wait one second. Press GO on a transport cue that stops the scene, then Doh! a second later. /desk/fader goes from 0.8 to 0, /lx/a returns to 1, and /lx/b stays at 0.

*Fix.* In relaunchScene, take the values from the plan it has already solved: plan.values (and plan.midi) whose writer is one of the scene's cues and is not in `left`, as seekGroup does with its `under` filter. Leave out event nodes and values marked live, as now.


### The show document

#### B13. Pasting a cue can leave a show that saves and then refuses to open: the checks added for the last audit's A9 are not asked of a paste

**Seen.** *After the mend of A9.* `engine/document/ShowDocument.cpp:8291`, `engine/document/ShowDocument.cpp:751`, `engine/document/ShowDocument.cpp:2758`, `engine/document/ShowDocument.cpp:3258`

The last audit's mend makes the engine refuse a cue, trigger or route that the reader would refuse later. Paste was left out: it checks only where the cue may go, then adds it. Three pastes are taken and make a show that does not open: a cue waiting for 'verified' into a show without its device, an OSC trigger whose address falls under a device of the new show, and a routed cue pasted after its output was made wider. The foot line does say after the next save or autosave that the show would not open again. Nothing refuses the paste itself, and the saved show and the recovery copy hold the same fault.

*Reproduce.* In show A, make a device /desk that can be asked (OSCQuery, query port 8001) and an OSC cue to /desk/scene with Wait on 'verified'. Copy it, paste it into show B, which has no /desk, and save. Close B and open it: it is refused with '"/desk/scene" is under no mounted namespace'. The same happens with a memo whose OSC trigger is /stage/go pasted into a show with a device at /stage. In one show: route a sound to a 2-channel output with gains 1 0 0 1, copy it, widen the output to 3, paste.

*Fix.* In paste, ask reopenRefuses and the gains check of every node of the fragment, triggers and routes included, before anything is added. Then either refuse with the address in the reason, or paste with that row reset (Wait to 'sent', the trigger's address emptied, the gains reshaped) and say so.

#### B14. A cue aimed at a Yamaha console made from the shipped RCP preset cannot be set to wait for 'verified', and a show that already holds such a cue does not open

**Seen.** *After the mend of A9.* `engine/document/ShowDocument.cpp:722`, `engine/document/ShowDocument.cpp:8821`, `engine/document/ShowDocument.cpp:8910`, `engine/tree/PresetTable.cpp:72`

A device may answer at several roots, written in one row with spaces between them. The rule that decides whether a cue can be verified compares its address with the whole row as one string, so on such a device no address ever matches. The engine itself splits the row and can ask the console. The setting is refused with 'bad-value', and the same rule in the reader refuses a show that already holds such a cue, for instance one saved when the setting was still accepted. Devices with a single root are not affected.

*Reproduce.* Add a device from the Yamaha RCP preset, make an OSC cue to /MIXER:Current/InCh/Fader/Level/0/0 and set Wait to 'verified': refused, bad-value. Then set the device's prefix to /MIXER:Current alone: 'verified' is taken. Put the prefix back to '/MIXER:Current /MIXER:Lib /scene_a /scene_b' and save: accepted, and the show does not open again ('is under no mounted namespace').

*Fix.* Use tree::prefixMatchLength, which splits the row and takes the longest match, in canBeVerified and in the reader's VerifiedCues, and also for slot addresses and the trigger rule. Test it with the shipped Yamaha preset.

#### B15. Changing the Source of a cut movie cue to anything else (picture, text, fill, capture, blur, mask) saves a show that does not open again

**Seen.** *After the mend of A9.* `engine/document/ShowDocument.cpp:2312`, `engine/document/ShowDocument.cpp:743`, `engine/document/ShowDocument.cpp:8706`, `client/model/Inspector.cpp:109`

The cuts made in the waveform editor stay on the cue when its Source is changed, and the reader refuses a file in which a cue that is not a movie has cuts. The change is accepted, and save, autosave and the recovery copy all write it. Go.dot does say after the save that the show would not open again as it is, but not at the moment of the change, nor which edit did it. While the cue is not a movie its cuts cannot be removed either, so the ways back are Undo or setting the Source to movie again; once the show is closed, only an edit of show.xml by hand helps.

*Reproduce.* Cut a HAP movie once in the waveform editor. In the inspector change its Source to Picture, save, close, open: refused with 'a still has no time to cut into sections'. As a test: section.split on a movie cue, node.set its source to picture, then read back CanonicalXml::write.

*Fix.* When a video cue's source leaves 'movie' while it has Sections, refuse the write, or remove the Sections in the same undo step. Having the reader warn instead of refuse would also rescue shows already saved.

#### B16. A cut refused at the very top or end of an uncut movie still leaves a section over the whole file, and if a sound is locked to the movie the show then does not open again

**Seen.** `engine/document/ShowDocument.cpp:5333`, `engine/document/SectionCommands.cpp:159`, `client/ui/WaveformEditorComponent.cpp:3138`

The first cut on an uncut cue starts by making one section over the whole file, and only then judges whether the position can be cut. When it cannot, the answer is a refusal but the section stays, with a step in Undo. A movie's sound follows only a cut that succeeds, so a sound locked to the movie now disagrees with it, and the reader refuses such a file. In the window this takes a playhead between a millisecond and half a frame from the top or the end of the movie, because the position is rounded to a frame after the window has checked it. Undo or any successful cut mends it, and a save says that the show would not open again.

*Reproduce.* Take a 25 fps HAP movie of exactly 20 s, uncut, with a sound cue locked to it. Send section.split with the movie cue and 19.985: refused, bad-value. The movie now has one section. Save, close, open: refused with 'a sound locked to a movie carries the movie's sections, copied - it has 0 and its movie 1'.

*Fix.* Judge the instant against the file's length before the whole-file section is inserted, as splitSpan and deleteSpan do.

#### B17. A show folder duplicated or renamed by hand twice, with a save in between, refuses to open: 'it has more than one manifest'

**Seen.** `engine/document/Bundle.cpp:850`, `engine/document/Bundle.cpp:1134`, `engine/document/Bundle.cpp:835`

The .wfg file in a show folder carries the folder's name. When the folder has been renamed Go.dot opens it all the same, and the next save writes a .wfg under the new name without removing the old one. Rename or duplicate the folder again and neither file matches, so the show is refused. Somebody who duplicates the folder every night meets this on the second night. Nothing is lost, since the show is in show.xml and the .wfg holds only a version number: deleting either .wfg mends it. The message does not say that.

*Reproduce.* Save a show in a folder 'Show'. Copy the folder in Explorer or Finder as 'Show 1', open it and save. Copy 'Show 1' as 'Show 2' and open that: refused, 'has more than one manifest; it is not clear which show this folder is'.

*Fix.* On open, when several .wfg files are there and none matches, take one that parses, since they all say the same thing, and warn. On save, remove the other .wfg files that hold a Go.dot manifest.

#### B18. Save as and New performance leave the show's plugins/ folder behind, so in the copy every insert loses its preset file and whatever its window kept that is not a knob: an impulse response, a sample, a mode

**Seen.** `engine/document/Bundle.cpp:1360`, `engine/document/DocumentWriter.cpp:300`, `client/ui/Client.cpp:6651`, `client/ui/Client.cpp:6947`

A copy takes namespaces/ and fonts/ (and media/ when asked), but nothing copies plugins/, where the presets and the per-cue plugin states live, and the copy is reported as written with no problem. In the copy each cue still sets the parameter values saved in show.xml, but on a plugin at its defaults, so a convolution reverb plays without its impulse and a sampler without its sound. The preset files an Ableton import writes for its auxes' plugins are in the same folder and stay behind too. The original show is untouched; what is missing is only said by `wfg validate` or on the plugin's line once a cue asks for the file. The namespace draft (§17, decision 17) promises that a preset is copied by saveAs.

*Reproduce.* Put a plugin on a sound cue, open its window and change something that is not a parameter (load an impulse response), and wait two seconds: a file appears in &lt;show>/plugins/state/. File > New performance, or File > Save as to an empty folder. The new folder has no plugins/, and `wfg validate &lt;new folder>` says the insert names a state 'which this bundle does not have'. As a test: Bundle::saveCopy of a bundle holding fonts/a.ttf and plugins/state/a.state; only the font arrives.

*Fix.* In Bundle::saveCopy, copy plugins/ as fonts/ is copied, before the manifest is written, and report a failure. The template update has the same gap for the states of cues it brings across.

#### B19. Locking several picked sounds to a movie at once cannot be undone properly: Undo unlocks them, but the slices they had are gone and the movie's stay

**Seen.** `engine/document/DocumentCommands.cpp:1716`, `engine/document/ShowDocument.h:1287`, `engine/document/ShowDocument.cpp:2805`, `engine/document/ShowDocument.cpp:2931`

A set of values is first tried without history and then put back, and the putting back restores values but not the slices that locking to a movie adds and removes. The real write then finds that work already done, so Undo knows nothing about it. After Undo a sound that had its own slices has lost some of them, and one that had none keeps the movie's. Locking one sound at a time is not affected. A set sent by a script or the agent that changes a cut's edge and is then refused can remove slices in the same way, although nothing was applied.

*Reproduce.* Make a movie cue with one slice (5 to 9 s), a sound with none and a sound with two slices (1 to 2 and 3 to 4 s). Pick both sounds, choose the movie under 'locked to movie', then press Undo once. The first sound now has a slice 5 to 9, and the second has only 1 to 2.

*Fix.* Make ScopedKeep record and restore children added, removed and moved, or run the try on a throwaway UndoManager and undo that. Failing either, skip the follow-up work during the try.

#### B20. Dragging the join between two slices, or an EQ band or picture frame on a fade, makes hundreds of Undo steps, and a drag of a few seconds pushes every earlier edit out of Undo

**Seen.** `client/ui/WaveformEditorComponent.cpp:5131`, `client/ui/EqPanelComponent.cpp:877`, `client/ui/PicturePanelComponent.cpp:1114`, `client/ui/PicturePanelComponent.cpp:1074`

Undo joins a drag into one step only while the writes name the same address. These drags send two or three separate writes for each mouse move, on addresses that take turns, so each one becomes its own step. The history has JUCE's default size, which is about 416 such steps. After roughly four seconds of dragging, everything done before the drag can no longer be undone, and not even the drag itself can be undone to its start. A plugin window that moves two parameters together (a band's frequency and gain) goes through the same kind of separate writes.

*Reproduce.* On a sound with two slices that touch, rename the cue. Drag the join back and forth for five seconds, then press Undo as often as it will go. The join moves back by tiny amounts, never reaches where it began, and the old name does not come back.

*Fix.* Send both edges of the join as one node.setMany. For fades, let node.setMany take the fade's /moves/ addresses, or have these panels touch each address they drag as the fade mixer does, so that held writes join.

#### B21. Words being typed in a text cue are left out of a Ctrl+S, and closing the show straight after can lose them without the 'save the changes?' question

**Read.** *After the mend of A52.* `client/ui/Client.cpp:6817`, `client/ui/Client.cpp:7431`, `client/ui/Client.cpp:7477`, `client/ui/PicturePanelComponent.cpp:810`

The text cue's words box writes to the show only when it is left. Ctrl+S makes the inspector's notes commit first, but not this box, nor a Pure Data box being typed. The file is therefore saved without the new words while the show reads as saved. Closing the window does not commit them either: it sees a clean show and asks only whether to stop the engine. The question itself takes the keyboard, so the words reach the engine at that moment. If it is answered within about two seconds, before the autosave, they are gone; answered later, they are offered as recovered work at the next open.

*Reproduce.* Pick a text cue, open its Picture panel, type a new line in the words box. Without clicking elsewhere, press Ctrl+S, then the window's close button, and confirm at once. Open the show again: the old words are there, and nothing offers the new ones.

*Fix.* Give the foot panel a commitTyping() that passes to the picture, patch and script panels, and call it beside the inspector's in save(). Call both at the start of closeRequested(), and let one pass read the state again before asking.

#### B22. Pasting a cue's sends, or making a cue from a template, silently leaves out every send to an aux, so the new cue has no reverb

**Seen.** `engine/document/CueParts.cpp:532`

The copy holds all the sends, but the paste keeps only those that go to a mix and passes over those to an aux as if the destination were not in the show. If the target already sends to that aux its level is not updated, and if the source has no such send the target's is removed. Cue templates use the same code, so a template saved from a cue with a reverb send makes dry cues. The command answers applied and nothing is said.

*Reproduce.* Make an aux and a mix, and a sound cue that sends to both. On the Sends panel press Copy, pick another sound cue, press Paste: only the send to the mix arrives. Or save the first cue as a cue template and make a cue from it: no send to the aux.

*Fix.* Accept a shared rack channel (isAuxChannel) as well as a Bus at that line, and ask the feedback-loop question before the first write when the target is itself an aux.


### Sound and plugins

#### B23. A mono cue that has to wait for a free copy of its plugin plays out of the left side only, and a knob turned or an insert switched while it waits is lost for that run

**Seen.** *After the mend of A60.* `engine/audio/AudioHost.cpp:1515`, `engine/audio/AudioHost.cpp:1259`, `engine/audio/AudioHost.cpp:1553`, `engine/audio/HostPlayer.cpp:224`

Copies of a plugin are shared: two are made at the start and one more each time the last is lent. A cue armed when none is free waits, and what it is told meanwhile (how many channels go in and come back, a changed value, the switch) goes to a stand-in and never reaches the copy it is given. So the third cue armed close together with one plugin, the first time in a session, sends a stereo plugin its mono sound with an empty right side. Stereo cues keep their sound, but lose the edits. The next time the cue is played with a copy free it is right.

*Reproduce.* Three mono sound cues with the same stereo plugin in a scene that starts them together, in a session just opened. GO: the first two sound on both sides, the third on the left only. In a test: arm three tracks with one plugin, the feed 1 and the return 2, move a value of the third while it still waits, launch it once ready, and compare its two output channels and the value on its copy.

*Fix.* Keep the feed, the return and later edits in the waiting claim, or copy them from the stand-in lane when the copy is lent.

#### B24. If Go.dot's cached one-second silence file is left empty or damaged, no sound cue ever starts on that machine, in any two-channel show, and nothing says why

**Seen.** `engine/audio/AudioHost.cpp:2517`, `engine/audio/AudioHost.cpp:2507`, `engine/audio/AudioHost.cpp:2998`, `engine/Console.cpp:3202`

Empty places of each voice hold a silent file kept in the engine's own folder. It is written once, straight under its final name, without checking that the write worked, and from then on any file of that name is trusted. A cue is launched only when every place of its voice is readable, and an empty file never is, so every GO leaves its sound 'armed' for ever with no error. The file can be cut short by a full disk, a kill or a power cut during the first start on a machine. That is rare, but a restart does not mend it.

*Reproduce.* Quit Go.dot, empty the `silence.wav` in its engine folder (keep the file, 0 bytes), start it again and press GO on any sound: the run stays 'armed', silent, with no error. Delete the file and it is made again and the sound plays.

*Fix.* Open the file and check its length and channels before trusting it, and make it again if it is wrong. Write it to a temporary name, check, then move it, and refuse to build the graph with a sentence when it cannot be made.


### Timecode

#### B25. Incoming LTC can go unread for good: after code at about 1.6 to 2.5 times speed that stops dead, or after a tone near 2 kHz on the line, all later code at normal speed gives no frame

**Seen.** `engine/timecode/LtcDecoder.h:547`, `engine/timecode/LtcDecoder.h:459`, `engine/timecode/LtcDecoder.h:616`, `engine/audio/AudioHost.cpp:2336`

The decoder follows the length of a bit. When it has settled on one that is too short, every nought bit of normal-speed code is taken for silence, and going silent forgets the last edge but keeps the wrong length. The test that would drop the length therefore never runs again, however long the pause. It takes a fast code that ends or changes speed abruptly (a file player or a DAW, not a tape that winds down), or a steady tone near 2 kHz before the code; a click track did it in 3 of 30 tries. Time groups that chase LTC then do not start until the LTC input is chosen again or the audio is restarted.

*Reproduce.* Decoder test at 48 kHz, 25 fps: feed three seconds of LTC played at twice speed, one second of silence, then ten seconds at normal speed. No frame of the last ten seconds is read; at 1.4 times speed first, 249 of 250 are. By ear: play an LTC file at 2x into the LTC input, stop it, play it at normal speed, and watch the timecode readout stay absent.

*Fix.* Drop the followed period (`locked = false`) when the line goes quiet; the first intervals are read again once it is found, so no frame is lost. Add the 2x, silence, 1x case as a test.

#### B26. After Go.dot has heard LTC at 30 or 29.97, a later 25 fps code is read as 30 until the LTC input is changed or the audio restarts: cues of a time group set on a whole second do not start, and chasing cues are restarted every second

**Seen.** `engine/timecode/CodeWatch.cpp:220`, `engine/timecode/CodeWatch.cpp:271`

The LTC watcher works out how many frames a second the labels count to from the largest frame number it has ever heard. That number only goes up, and a code that stops does not reset it. A 25 fps code heard after a 30 or 29.97 one is therefore numbered at 30. The readout says 30 at speed 0.8333, times inside each second come up to about 0.2 s late, and the watcher announces a jump at the start of every second. Free-running members due exactly on a second are loaded, then dropped by that jump, and chasers are seated again each time. A 24 fps code after a 25 fps one stays nearly in place, but writes about twenty records a second to the log. One misread LTC frame with a frame number of 25 or more does the same to a steady 25 fps code.

*Reproduce.* Use a show with a time group on LTC, for example the `timegroup` fixture. Feed `wfg serve --hosted --input-wav` with 12 s of LTC at 30 fps, 2 s of silence, then LTC at 25 fps from 01:00:00:00, and arm the group. `/godot/sync/ltcInRate` stays at 30 with speed 0.8333. The log has a `code.heard ... jumped` every 50 ticks, and the free runner at 01:00:02:00 is spawned, then killed, and never fired. With 25 fps throughout there is one `jumped` and every member fires. For the misread frame, feed CodeWatch a steady 25 fps code and give one frame the number 28: it says `jumped rate 30 speed 0.8333` once a second from then on.

*Fix.* Forget the count (knownNominal, largestField, previousField) in sayStopped(), or let one whole second of labels correct it downwards: a wrap from 24 to 0 with nothing above 24 in that second means 25. Take a frame's number into account only once the frame has been believed, not when it is first heard. LtcHeard::parityOk is there to help and nothing reads it.

#### B27. Clicking at two places along the timeline of a stopped DAW that sends MTC can make Go.dot take the code as running: the cues of an MTC time group start and are heard

**Seen.** `engine/timecode/CodeWatch.cpp:283`, `engine/timecode/CodeWatch.cpp:327`, `engine/timecode/MtcReader.cpp:264`

A DAW that is stopped sends one MTC full frame each time its playhead is moved, meaning "the code is here, standing". Go.dot's reader marks such a message as a locate, but the watcher ignores the mark. Two locates count as a running code when the second is further on and the distance moved is between a quarter of and four times the time between the clicks. There is no limit on how long ago the first one was. Chasers are then seated and play, and members the false code passes are fired. About a quarter to half a second later the code is said to have stopped, but members already started play on, as decided for any code that stops. A slow drag of the playhead that sends full frames is read as running too.

*Reproduce.* Serve the `timegroup` fixture with `--midi-play` on its MTC port and arm the MTC group. Send only full frames: 01:00:00:00, the same again 14 s later, then 01:00:03:00 4 s after that. The log shows `code.heard mtc:... jumped ... d:0.7509`, a chaser started, both members at 01:00:02:00 fired, then `stopped`. One of those members is still `playing` seconds later.

*Fix.* Treat an observation with `locate` set separately in CodeWatch::hear: it may move where a standing code stands, or end a running line, but it must never confirm that a code is running. Only quarter frames should do that. Also drop a waiting candidate that is more than about a second old when no line is held; trim() returns early in that case and never does.


### Main and backup

#### B28. Once one machine's sound clock has stopped for a moment (Apply, Load now, an interface outage, a dropout), the backup plays late or early by that much for the rest of the link, while both screens say they are in step

**Seen.** `engine/pair/Follow.cpp:356`, `engine/pair/Follow.cpp:431`, `engine/cue/Runner.cpp:484`, `engine/Console.cpp:10543`

The backup measures once, over the first ten beats of a link, how its tick count relates to the main's. The count is the audio sample count, so it stands still during an Apply, a Load now, an interface outage or a dropped buffer while the other machine's goes on. The relation is never measured again. If the backup's count stood, every GO, stop and fade reaches it late by the gap, and the gaps add up. If the main's stood, sounds already playing are apart by the gap and the next sounds start that late on the backup. Realign puts back at most what is playing; later GOs go wrong again until the backup is restarted or a changeover. Apply and Load now are refused while a cue runs, so the common case is a link brought up during setup, one Apply on the backup, and a show played later with the backup behind. The dropout and outage cases were simulated, not run on hardware. The slow drift of two crystals leads to the same place in minutes and is recorded as known.

*Reproduce.* Start a main and a backup, let them link, nothing playing. On the backup press Apply in Show settings > Audio (or send audio.setup). GO a memo on the main and compare when it runs on each machine: the backup is late by the length of the Apply. Press Realign and GO again: still late. pair/inStep reads true throughout.

*Fix.* Keep measuring after the offset is fixed, and measure again with a new seat when beats stop agreeing with it by more than a tick, or whenever this machine's ticks were stopped, suspended or held.

#### B29. The backup keeps its last "in step" (and "same show") answer when it can no longer compare itself with the main, and the main repeats it

**Seen.** `engine/pair/Summary.cpp:255`, `engine/pair/ShowCheck.cpp:800`, `engine/Console.cpp:9705`

The main sends a summary every five ticks, and the backup compares it only if it arrives before its slot. Later ones are dropped and the last answer is kept with no age. When the main's messages start arriving after their slot, nothing is compared again, yet pair/inStep stays true and is sent to the main every half second, so the main's peerInStep says yes too. This happens after the main's sound clock has stopped for a moment, after some Pause and Play pairs, or when the network has become slower than when the link came up. The check that both machines have the same show drops late summaries by the same rule. The operator then has a green light for a changeover that nobody has checked.

*Reproduce.* In the two-engine rig of SameSampleTests, make the main's sound count stand still for 0.1 s twenty seconds in. From then on InStep::compared() no longer rises, while inStep() stays true with the bed 0.1 s apart. With two real serves: Pause and Play a few times, then move the standby on the main; pair/late rises with every move while pair/inStep stays true.

*Fix.* Give both verdicts an age: when summaries keep arriving and none has been compared for about a second, go to not known and say why. Mending the offset (the finding about the stopped sound clock) removes the usual cause, not this.

#### B30. With two healthy network paths of different speed, what is done on the backup can reach the main out of order: a fader ends on an older value, and a GO sent right after a standby change fires the cue before it

**Seen.** *After the mend of AG8.* `engine/pair/PeerLink.cpp:1842`, `engine/pair/PeerLink.cpp:1829`, `engine/pair/PeerLink.cpp:710`

Since the mend for a dead first path, a backup sends each command down whichever path it heard from most recently. With both paths alive that changes several times a second, so commands a few milliseconds apart travel separately, and the slower path's arrive late. The main applies them as they come. With a second path 12 ms slower, 17 of 200 edits arrived out of order; at 30 ms, half of the bursts left the main on an older value. It needs a cable and Wi-Fi, or two unequal networks, and somebody working from the backup; two wired paths of much the same delay are safe.

*Reproduce.* Start a main, and a backup whose peers are the main's address and the same address through a proxy that delays 30 ms. On the backup send twenty values to one address, 20 ms apart, and read the address on the main: in about half the tries it is not the last one sent. The main's log shows the order.

*Fix.* Stay on one path while it is alive, and move to another only when it closes or has been silent for some hundreds of milliseconds while the other has not. Or number the relays and have the main put them in order.

#### B31. EQ, sends and plugin values ridden under the lock are not given to a backup that joins afterwards, and both machines still say they match

**Seen.** *After the mend of AG4.* `engine/cue/RunnerSeat.cpp:230`, `engine/cue/LiveEdits.h:27`, `engine/cue/Runner.h:3099`, `engine/cue/Runner.cpp:19492`

While a show is locked, changes to a cue's EQ, sends and plugin parameters, an output's trim and a canvas's curve live in a layer over the show. The position a joining machine is seated from does not carry that layer, nor the level an aux fade left. The standby, playhead and saved-show comparisons cannot see it either, so the backup reads in step with the same show while it would sound as saved. It needs a backup started or restarted, or a main restarted behind its backup, after something has been ridden; rides made while both are linked are mirrored. Realign does not help. The aux half was read, not run.

*Reproduce.* On the main, GO a sound with its EQ on, lock the show, and ride an EQ band to -12 dB. Start the backup and wait for in step. Read the same band on the backup (/godot/cue/&lt;id>/eqB3Gain): 0. Press Realign: still 0, and nothing is said on either machine.

*Fix.* Carry the live layer and the auxes' moved values in the position. Until then, say on the seat, in a way that lasts, that ridden values were not taken.

#### B32. A backup started while the show is paused is not given the main's position until Play, and then starts too far ahead by the length of the pause; if the main dies meanwhile, the backup takes over with nothing

**Seen.** `engine/pair/PeerLink.cpp:1397`, `engine/pair/PeerLink.cpp:1415`, `engine/pair/Follow.cpp:356`, `engine/pair/Follow.cpp:451`

While the main is paused its beats repeat one tick number, and the backup counts only a new tick as a beat. It never gets the ten it needs to fix its delay, so the position the main sent waits unused. The banner says it is taking the other machine's position for as long as the pause lasts. If the main is lost or Take over is pressed in that time, the position is dropped: no cue running, no standby, not paused. When Play comes instead, the backup counts the pause as lateness and plays the sounds ahead by it, says it is not in step, and Realign puts it right. The same should happen while the main's interface is away (read, not run). It takes a backup started or restarted during a pause, which an interval makes plausible.

*Reproduce.* On the main, GO a long sound, then Pause. Start the backup: after 15 s it still has no running cue and no standby. Either stop the main's process, and the backup leads with nothing; or press Play, and read run/&lt;id>/position on both: the backup is ahead by about the time it waited.

*Fix.* When the leader's beats repeat one tick while its passes move, or the position says held, fix the offset against that standing tick and seat at once. On losing the leader before an offset is fixed, seat from the held position instead of dropping it.

#### B33. A backup that joins while a still picture, title or colour is up says "not in step" until that picture ends, and Realign cannot clear it

**Seen.** `engine/cue/RunnerSeat.cpp:917`, `engine/cue/RunnerSeat.cpp:144`, `engine/cue/Runner.cpp:4481`, `engine/cue/Runner.cpp:25140`

A picture, patch or script is fired again when a backup is seated, and its launch time is set to now instead of the main's. A movie is then sought to the right place, but a still, a title, a colour or a live input has no place in a file and its age is counted from its launch, so it stays younger than the main's by however long it had been up. Two ticks is the tolerance, so both machines' banners ask for a Realign that changes nothing. The comparison stops at the first difference it meets, so a real one in a later cue is hidden behind it. The picture itself is right. Patches and scripts should behave the same (read, not run).

*Reproduce.* On the main, GO a title or a colour and leave it up. Start the backup a few seconds later. Its banner reads "Following, but not in step: cue ...'s playhead is ... ms apart". Press Realign: the same sentence comes back with the same figure.

*Fix.* On a seat, give every refired run without a playhead of its own (a picture that is not a movie, a patch, a script) the leader's launch tick, also when the run already stands here.

#### B34. A backup that lacks the main's carried fonts, kept plugin states or plugin presets is still reported as having the same show and the same files, so after a changeover titles can be drawn in another font and inserts play without what their state file held

**Seen.** `engine/document/ShowFingerprint.cpp:262`, `engine/document/Bundle.cpp:1495`

At link-up and afterwards the pair compares the show's text, the device descriptions, and the files named by sound and picture cues. It never looks at the show's fonts/ or plugins/ folders, though decision ALC says the carried fonts are counted 'so a backup with other fonts is told at link-up'. The files part in normal use: carrying a font is done on one machine only, and changing something in a plugin's window that is not a parameter (an impulse response, a mode) writes a file on the main while only its name is mirrored to the backup. Taking the main's show does not bring these files either. Parameter values are safe, since they are in the show. The missing files are named by `wfg validate` run on the backup, but not by the pair.

*Reproduce.* 1. Copy one show into two folders. The show has a text cue in a font called Garamond and a sound cue whose insert names state/reverb.state.
2. In the first folder only, add a font file in fonts/, plugins/state/reverb.state, and the .vstpreset the plugin names.
3. Start `wfg serve` on the first with the role main, and on the second with the role backup and the main as its peer.
4. Once the backup follows, read /godot/pair/showMatch on it: true, with showDiffers and alarm empty. The main's /godot/pair/peerShowMatch reads yes.
5. /godot/engine/fonts lists the font on the main and is empty on the backup.

*Fix.* In `mediaListOf`, also list the carried font files, each insert's state file and each plugin's preset, with a kind word of their own and a hash, since they are small. `showDiffers` then names what is missing and the alarm already says to copy the files. Better still, send the state files down the link with `fx.capture` and with `pair.adoptShow`.


### Video

#### B35. A HAP movie that loops over a section of itself flashes black for a frame or so at most loop points

**Seen.** `engine/video/VideoRenderChild.cpp:508`, `engine/video/VideoRenderChild.cpp:1105`, `engine/video/VideoRenderChild.cpp:4182`, `engine/video/render/Painter.cpp:821`

The movie reader keeps the frame under the playhead and the three after it, and wraps round only at the end of the file, not at the end of the Range being looped. At the jump back to the in point nothing it holds is at or before the new frame, so it returns nothing and the layer is not drawn until that frame has been read from disk. In the test the gap was 10 to 21 ms with a small file already in the disk cache; a larger file on a slower disk may take longer. A loop over the whole file is clean.

*Reproduce.* Put up a white or bright HAP movie of ten seconds, give it a Range from 2 to 6 s with endless passes, and play it over a black canvas. Watch the wrap every four seconds, or sample the renderer's canvas probe: it reads black for one or two passes at most wraps. With the Range over the whole file it never does.

*Fix.* Read ahead along the layer's own time points, which are already placed a horizon ahead, so both sides of the step are held. When nothing at or before the frame is held, keep showing the last frame drawn.

#### B36. On Windows two projectors of the same model cannot be told apart, and plugging in a second one takes the picture off the first

**Read.** `engine/video/Displays.cpp:304`, `client/ui/ShowSettingsWindow.cpp:9197`, `client/model/Video.cpp:491`, `engine/tree/ParameterTree.cpp:5790`

On Windows an output is found by the name the monitor gives itself, which is normally the same for two units of one model. The display menu shows that name once, and choosing it stores the name with an empty identifier; the identifier that would settle it is never written back (the namespace draft notes that as not yet done). With two displays of that name present the output is bound to neither, and says so. An output that was working is bound again when the second display appears, and loses its window. The search itself was run; the Windows naming and the rebinding were read in the code.

*Reproduce.* On a Windows PC with one projector, choose it for a video output and check that the picture is up. Plug in a second projector or monitor of the same model, extended. Within about a second the first goes dark, with 'two displays are called ..., and neither is the one it was last on'. The Display menu in the show settings offers a single entry for the two.

*Fix.* Publish each display's identifier beside its name, list both in the menu told apart by number or position, and store the identifier when one is chosen. Write it back when an output is bound by name, so that a second display never takes the first away.

#### B37. The surround sound taken out of a long film plays short: a 5.1 track stops at 83 minutes while the picture goes on, and nothing says so

**Seen.** `engine/video/Conversion.cpp:349`, `engine/video/FfmpegSound.cpp:148`

The sound is written by FFmpeg as an ordinary WAV, which cannot describe more than 4 GB. Past that FFmpeg writes a file with a wrong size, prints a warning and still reports success; Go.dot reads only the success and deletes the warning. The file is then read as ending at the 4 GB mark. At 48 kHz that is 83 minutes for 5.1 and 62 for 7.1 when a movie is converted, 62 minutes for 5.1 when a compressed sound is imported through FFmpeg, and over four hours for stereo.

*Reproduce.* Convert a movie longer than 83 minutes that has a 5.1 track, with its sound brought in. The conversion says done, and the locked sound cue is 82.9 minutes long. By hand: ffmpeg -f lavfi -i anullsrc=channel_layout=5.1:sample_rate=48000 -t 5400 -c:a pcm_s24le -f wav long.wav, then open long.wav in Go.dot.

*Fix.* Add '-rf64 auto' to both FFmpeg commands. Compare the length of the file made with the length probed before saying done.

#### B38. Changing the bus a video card output carries for another of the same width silences the sound on that card until the output is reopened

**Seen.** `engine/video/VideoRenderChild.cpp:4088`, `engine/video/VideoRenderChild.cpp:3715`, `engine/video/VideoRenderChild.cpp:4607`, `engine/video/VideoHost.cpp:658`

The renderer opens its card outputs again only when a summary of their settings changes, and that summary holds how many sound channels an output has, not which ones. When a stereo bus is replaced by another stereo bus, or the bus is moved to other output channels, the audio side starts sending the new channels while the card's side goes on looking for the old ones and embeds silence. The output still reads as working. Switching it off and on puts it right. Seen with the built-in test card, not with DeckLink or AJA hardware.

*Reproduce.* With a DeckLink or AJA output carrying a stereo bus on its cable, choose another stereo bus in the output's Sound row, or change that bus's first channel, while sound plays through both. The embedded sound stops and no problem is shown. Switch the output off and on: it comes back.

*Fix.* Put the channel list itself in the comparison, or have the render thread take the channels from the current configuration so the card need not be reopened.

#### B39. When two projectors show different canvases, the renderer throws away and re-uploads the stills of each on nearly every frame, which can cost dropped frames with large pictures

**Seen.** `engine/video/render/Painter.cpp:1573`, `engine/video/VideoRenderChild.cpp:3390`, `engine/video/render/Projector_d3d11.cpp:364`, `engine/video/render/Projector_metal.mm:246`

After every drawing pass the painter lets go of every picture and canvas that this pass did not use. Displays that do not refresh at the same instant are drawn in separate passes, so each projector's pass throws away the other's canvas and stills, and the next pass uploads them again. An insert, a card output or a network sender keeping its own time has the same effect beside a single projector. The author measured one 3840x2160 upload at 16 to 28 ms in a Debug build, against 16.7 ms for a frame at 60 Hz. The re-uploading was seen in a test; its effect on real displays was not.

*Reproduce.* With two displays on two canvases, put a 3840x2160 still on each and watch the late-frame counts of both outputs, then compare with both stills on one canvas. As a test: with the painter, draw outputs O1 (canvas C1) and O2 (canvas C2) in alternate passes, calling endFrame after each, and check the image identifier of each canvas: it is new every time.

*Fix.* Let go of a picture, mesh or canvas only when no layer or output of the current configuration names it, or after it has been unused for a quarter of a second, not after one pass.

#### B40. If a graphics or capture-card driver hangs, the outputs freeze and the renderer is never restarted, because the watchdog watches a different thread

**Seen.** `engine/video/VideoRenderChild.cpp:4057`, `engine/video/VideoHost.cpp:235`

The engine restarts a renderer whose heartbeat stops for three seconds, meant for 'a renderer hung inside a driver'. The heartbeat is stepped by the renderer's message thread, while drawing, presenting and the video cards run on a separate drawing thread. If that thread is stuck in a driver call the heartbeat goes on, the status stays 'running', and the picture stays frozen until somebody restarts the renderer or Go.dot. It needs a driver call that never returns, which is rare.

*Reproduce.* In a test build, make the built-in test card's open or schedule call sleep for a minute, declare a card output on it and a projector, and start the show. No frame is drawn on any output, the renderer reads 'running', and nothing restarts it.

*Fix.* Have the drawing thread step a counter of its own on every turn, idle ones included, and let the heartbeat move only while that counter has moved in the last couple of seconds.

#### B41. When an NDI source or an insert's NDI return is lost, its last picture stays frozen on the wall instead of going black

**Seen.** `engine/video/render/Receiver_ndi.cpp:111`, `engine/video/VideoRenderChild.cpp:3081`, `docs/godot-prd-draft-0.8.md:2087`

Two seconds after the last frame the NDI receiver says that nothing arrives, but it keeps the last picture and the renderer goes on drawing it. The PRD says that an insert's lost return draws black, with a warning; the warning is given, the black is not. Cards, cameras and Spout let the picture go in the same situation, so NDI is the odd one out. For a capture cue the operator may prefer a held frame, but nothing in the documents says so.

*Reproduce.* Send NDI from a second computer, show it with a capture cue or as the return of a video insert, then pull that computer's network cable. After two seconds the Problems list says nothing arrives, and the last picture stays up for as long as the cue does.

*Fix.* In the NDI receiver's update, let the picture go when nothing is arriving, as the card and camera receiver does. If a held frame is wanted for captures, decide it and write it down, and still release it for an insert's return.

#### B42. The video renderer looks for every video card and camera once a second on the thread that draws, so on a machine where that takes longer than a frame, every output drops frames every second

**Seen.** `engine/video/VideoRenderChild.cpp:3024`

Once a second the drawing thread lists DeckLink cards, AJA cards and cameras before it draws the next frame, even when the show has no video input and no card output. Nothing limits how long the drivers may take, and every projector, sender and card output waits meanwhile. The time a listing takes was never measured on real hardware. If it stays within a few milliseconds nothing is seen; at 60 Hz a frame lasts 16.7 ms. With a listing made slow on purpose, frames reaching the test card fell from 21 a second to 11 (500 ms) and 2 (900 ms).

*Reproduce.* 1. On a machine with a webcam, a virtual camera or a DeckLink or AJA card, time the lines from card::system().find() to region::writeDevices in RenderLoop's takeIn, and watch the output's late frames with a movie playing and no video input declared.
2. Without hardware, on Linux: run a card output on the test card (WFG_CARD_FAKE=1, WFG_VIDEO_SOFTWARE=1) with open("/dev/video0") replaced by one that sleeps 500 ms. Frames reaching the card fall in proportion, once a second.

*Fix.* List cards and cameras on a thread of its own, and let the drawing thread only copy the last finished list into the region. Failing that, list only when a device menu is opened or the system reports a device change.


### Surfaces, MIDI and bindings

#### B43. With two Stream Decks plugged in, the first one opened can stay dead ("it is being opened") if the second takes longer than about a tick to open: its GO and Esc keys do nothing until it is unplugged or its surface is switched off and on

**Seen.** `engine/surface/DeckBridge.cpp:653`, `engine/surface/StreamDeck.cpp:297`, `engine/surface/StreamDeck.cpp:518`, `engine/surface/DeckBridge.cpp:2389`

The reader announces each deck as it opens, but publishes the list saying which decks are open only once all of them are done. If the tick thread takes the announcement and then looks at the old list on its next tick, it marks the first deck closed again, and nothing ever marks it open after that. The deck is then neither drawn nor heard, while the second one works. It needs the second deck's opening and reset to last more than about 20 ms, and is certain from about 40 ms. How often a real deck takes that long was not measured.

*Reproduce.* Put a 45 ms delay in the opening of a deck (a stand-in for `hid_open_path`, or a sleep in `StreamDecks::State::openWanted`), declare two Stream Deck surfaces with their show keys on, start the reader and tick the DeckBridge every 20 ms. After two seconds the first surface still says "it is being opened", and pressing its GO key gives no `go`. With a 1 ms delay both are connected.

*Fix.* Publish the list after each deck is opened, together with its event. Or let `resolve()` take the list's word in both directions, and redraw the deck when it turns open.

#### B44. Unplugging or powering off the extension of a Mackie surface stops the whole desk: PLAY (GO), STOP (Esc) and every fader of the master, still plugged in, do nothing

**Seen.** *After the mend of A40.* `engine/surface/SurfaceBridge.cpp:5193`, `engine/surface/SurfaceBridge.cpp:5280`, `engine/Console.cpp:10050`, `engine/midi/PortBinder.cpp:319`

A surface counts as connected only when every port it names has its device, and a surface not connected is neither driven nor heard. One extension on its own cable going missing therefore silences the healthy master too, and its presses do not reach triggers or bindings either. The surface's status names the missing port. Since the mend of A40 (BWJ) an unplugged cable is noticed at once, so this now happens in the middle of a show; before, the master went on working. It also happens when the show is opened without the extension. The rule is written in §16.2, before extensions existed as separate units, and §172 (BTC) says the opposite for a line whose port is not chosen yet. Setting the extension's port to (none) brings the master back.

*Reproduce.* Declare an `mcu` surface of sixteen strips on two MIDI ports, a master and an extension. Press PLAY on the first port: GO. Unplug the second port's device. Press PLAY, then STOP on the first port: no command comes, and the surface says "the port ... has no device behind it".

*Fix.* Judge each line on its own, as BTC does: a line whose port has no device keeps its place and is sent nothing, and the surface stays connected while any of its lines is. The status still names the missing one.

#### B45. While recording automation, pressing the bank arrow with a finger resting on a fader carries that finger to another send: that send jumps to the old fader's level, at once or at its next touch, and the jump is recorded

**Seen.** `engine/surface/SurfaceBridge.cpp:2114`, `engine/surface/SurfaceBridge.cpp:1829`, `engine/cue/LiveRows.cpp:182`, `engine/cue/Runner.cpp:27558`

With the faders flipped, the arrows move other mixes and auxes under the faders without checking whether a hand is on one; the ordinary bank change refuses in that case (BFN). The slightest movement of the resting finger is then written to the send that has just arrived, at the level of the one that left. If that send was already ridden in this pass, it jumps at once and is recorded. If its REC is on and it was not yet ridden, the value is kept, and the next touch of that fader jumps to it. With no pass running, or REC off for that send, nothing is heard. The recording can be undone; the jump has been heard.

*Reproduce.* A show with more mixes than faders, a cue sending to mix 1 at -3 dB and to mix 8 at -60 dB, both with REC on. Flip the faders and start a pass. Hold the fader of mix 1, press the right arrow so that mix 8 comes under the same fader, move the finger a hair, and let go. Touch the fader again without moving it: mix 8 goes from -60 to about -3 dB.

*Fix.* Refuse the arrows while a fader or knob on view is held, as `moveBank` does. Or make a strip deaf to its hand whenever the lane under it changes, which also covers a `lane.page` sent from another surface or client.

#### B46. On a D700, turning a rotary or the master dial UP on a level above +7 dB makes it drop: +10 dB becomes +7 dB on the first detent

**Seen.** `engine/surface/SurfacePages.cpp:321`, `engine/surface/FaderCurve.h:113`, `engine/surface/SurfaceBridge.cpp:2757`, `engine/surface/SurfaceBridge.cpp:3068`

On a D700 the dial and the rotaries move a level along the engraved fader scale, which ends at +7 dB. Stopping there is intended. But a level already set higher, up to +12 in the window, sits past the end of the scale, so the first detent in either direction brings it to +7 or below, even when turned up. It affects a cue's level on the master dial, the levels on the Send page and the level on the Loop page, and is heard at once on a sounding cue. A generic Mackie and the Stream Deck+ are not affected.

*Reproduce.* Set a cue's level to +10 dB in the inspector and click on it, so that it is on the D700's master dial. Turn the dial one step up: the level becomes +7 dB. In a test: `surface::turned (surface::Law::level, 10.0, 1, -120.0, 12.0, surface::FaderLaw::d700)` returns 7.

*Fix.* Use the generic law for the rotaries and the dial, which have no engraving. Or, above the scale's top, go on by the slope of its last segment, so that a detent never moves against the hand.

#### B47. A knob or fader bound with "Pick up" on can still make a level jump: if it was pulled to the bottom while the level was already at the bottom, its next touch yanks the level wherever something else has since put it (0 dB to -115 dB seen)

**Seen.** `engine/binding/BindingBridge.cpp:441`, `engine/binding/BindingBridge.cpp:938`

A bound control with no motor must meet the value before it moves it, and must meet it again once something else has moved the value. That second rule compares with the last value the binding wrote. When the control meets the value at exactly the same place there is nothing to write, so nothing is remembered, and the control stays in charge whatever happens next. The usual case is an end of travel: level at silence, fader pulled quickly to the bottom, level then raised from the window or by another control. The fader's next movement writes its own position straight away.

*Reproduce.* Bind a MIDI controller to a cue's level, absolute, Pick up on. With the level at -120 dB, send 40, then 12, 3 and 0 quickly, within one 20 ms tick. Set the level to 0 dB in the window. Send 5: the level goes to about -115 dB instead of staying until the control reaches it.

*Fix.* When the control catches the value, remember that value as last written even if there is nothing to write.

#### B48. With two MIDI interfaces of one name, the one that is unplugged and plugged back is not opened again and still reads as bound, and Rescan does not help

**Seen.** *After the mend of A40, A39.* `engine/midi/PortBinder.cpp:269`, `engine/midi/PortBinder.cpp:343`, `engine/midi/PortBinder.cpp:296`, `engine/midi/PortTable.h:189`

When the system says its MIDI devices changed, Go.dot opens a port again if its device went. It counts a device as there when either its identifier or its name is in the list, so the twin still plugged in answers for the missing one. The port is neither let go of nor opened again, by itself or by a rescan, and it still reads as bound. Two surfaces of one make, or two identical interfaces, are the case. Choosing the device again or reopening the show brings it back.

*Reproduce.* Two interfaces of the same name, each bound to a port of its own. Pull one cable and put it back: that port stays silent and reads as bound, and Rescan changes nothing. In a test, ask for the ports to retry with two ports of one device name bound by identifier and only the second identifier in the list: none is answered.

*Fix.* Where a port knows the identifier it was bound by, judge by that alone and use the name only when there is none. The retry must also not take a device another port holds, or the port would be put on the twin.


### Devices and the network

#### B49. A show opened from the start window, as on every new install, listens on random ports, so the web page on 5010, the Android remote and a backup dialling 5010 cannot reach it, and nothing says which ports it took

**Seen.** `engine/Console.cpp:3834`, `engine/Console.cpp:3892`, `engine/Console.cpp:3984`, `engine/Console.cpp:4333`

The start window opens a show through the same function as File > Open show..., which always picks free ports because it assumes another Go.dot holds 5010 and 8010. Here none does: the start window itself opens no port. The lines that print the web address go nowhere, because a window started this way has no output, and the window never shows its port. It happens on every first launch, and on any launch where the last show has gone or will not load. It puts itself right the next time Go.dot starts and reopens that show. Go.dot still announces its real port over mDNS, so a program that discovers it that way would find it.

*Reproduce.* On an account that has never run Go.dot, start it with nothing on port 5010, choose New show... or Open show..., then open http://localhost:5010/ui in a browser: the connection is refused. The new process's command line shows the random --http-port and --osc-port.

*Fix.* When the start window is the caller, pass no ports, so the new window uses its own rule: 5010 and 8010 unless another Go.dot holds them. Also show the web address in the window, in Show settings > Network for example.

#### B50. On macOS and Linux, a show opened from another show's window, or a Pure Data editor left open, keeps the first Go.dot's ports after it quits: remotes reach a dead port and the next Go.dot cannot have it

**Seen.** *After the mend of A37.* `engine/Console.cpp:11619`, `engine/Console.cpp:3910`, `engine/plugin/ChildLaunch.cpp:144`, `engine/process/PatchEditor.cpp:591`

A program started by Go.dot on these systems inherits its open network sockets. The last audit's mend has the plugin and renderer helpers close them, but a second show window, Pd or plugdata, and on Linux the text editor, still keep them. When the first Go.dot quits the system goes on accepting connections on its port and nobody answers. The next Go.dot started with a window takes that for another Go.dot and quietly uses other ports, so tablets and OSC remotes on the usual ones reach nothing; one started with a port named refuses to start.

*Reproduce.* On a Mac or Linux: open a show, edit a process cue's patch so that Pd opens, quit Go.dot with Pd still open, and start Go.dot again. `lsof -i :8010` shows Pd holding the port. Or open a second show from the File menu and close the first window.

*Fix.* Do it in the parent for every child: start it with nothing inherited but the three standard streams (posix_spawn with close-on-exec by default on macOS, closing everything above 2 between fork and exec on Linux).

#### B51. One OSCQuery device that is switched off or off the network makes a verified cue on another device fail with 'timeout'

**Seen.** `engine/tree/MountProbe.cpp:137`, `engine/tree/MountProbe.cpp:100`, `engine/cue/Runner.cpp:2129`, `engine/cue/Runner.cpp:19075`

After every GO, Go.dot asks each device with OSCQuery readback for every value the show writes to it. All these questions share one queue and one thread, and a device that does not answer at all costs two seconds per address. A verified cue on a healthy device waits behind them, so three addresses on the absent device are enough to use up its five seconds of patience, and it fails without its device having been asked. Turning Tx off on the absent device does not help.

*Reproduce.* Make a show with two devices on OSCQuery readback, each with a described namespace. Point the second at an address on your own network where nothing is, and give it four OSC cues on four addresses (they need not be fired). Press GO on any cue, then at once fire a cue with wait 'verified' on the first device: it fails with 'timeout' after five seconds although the device answers. Delete the four cues and it is confirmed at once.

*Fix.* Put verify questions ahead of observations and give each device its own queue or thread. After one unanswered question, drop the rest of that device's sweep, and skip devices whose Tx is off.

#### B52. After a desk on TCP is power-cycled, its link still says 'open', and the first message sent to it is lost and reported as sent

**Seen.** `engine/serial/TcpLink.cpp:40`, `engine/tree/MountListener.cpp:426`

A desk that loses power does not close its connection, and Go.dot has no check that finds this out on its TCP links to consoles and radio receivers (Yamaha RCP, OSC over TCP, telnet lines, Shure). The window goes on saying the link is open. The next message goes into the dead connection and the cue ends as done; only then does Go.dot notice and connect again, so the message after it arrives. The case that hurts is a desk restarted between rehearsal and show, when the first thing sent to it is the evening's first scene recall.

*Reproduce.* Make a device from the Yamaha RCP preset pointed at a console and wait for its link to read 'open'. Cut the console's power (do not shut it down from its menu) and switch it back on. Go.dot still says 'open'. Make a cue that writes a fader on it the first GO: the run ends as done and the fader does not move. Fire it again and it moves.

*Fix.* Turn on TCP keepalive with short timers on these sockets (a few seconds idle, one second apart, three tries). In MountListener, count the answers to its pings and drop a connection that missed two.

#### B53. Commands to a Sennheiser Spectera base station that is away are reported as sent, wait in a queue, and all go out when it comes back

**Seen.** `engine/net/SscV2.cpp:548`, `engine/net/SscV2.cpp:185`, `engine/net/SscV2.cpp:379`

While the base station cannot be reached, Go.dot still takes each command, reports the cue as done, and keeps up to 512 of them. When the connection returns they are all sent in order, however old, so a mute or a gain from minutes ago can undo what somebody has set by hand since. Every other TCP link refuses the message instead. While something is waiting, the pause between connection attempts is also skipped, so a station that is restarting and refusing connections gets hundreds of attempts a second.

*Reproduce.* Make a device from the Spectera preset, trust its certificate, turn Rx on and wait for 'open'. Restart the base station. While it is away, fire a cue that renames a pack: the run ends as done. When the base station is back, the pack takes that name although nobody has just asked for it.

*Fix.* Refuse a request while the connection is not open, as SerialTable::sendPacket does, and clear the queue whenever the connection is lost or opened. Let the retry pause end early only for stopping, not for a waiting command.


### Scripts and patches

#### B54. A script or a Pure Data patch cannot switch a mute, or any other on/off value, of a device made from a preset, and nothing says so

**Seen.** `engine/cue/Runner.cpp:17413`, `engine/cue/Runner.cpp:17785`, `engine/command/CommandRegistry.cpp:102`, `engine/tree/Mount.cpp:1419`

A script or patch can only hand Go.dot numbers and words, and every number becomes a 64-bit float. An on/off row of a described device accepts only a true/false or a 32-bit integer, so the write is refused, and the refusal is thrown away: the run shows no error, and its ports readout even shows the value as if it had gone. This covers every on/off row in the presets that have them: the channel mutes of the Allen & Heath presets, and rows of digico-s-osc, holophonix, Shure and Sennheiser. An OSC cue sending T or i:1 to the same address works, so firing such a cue from the script is a way round. Writing a true/false row of the show itself with `true` or `1` is also refused, but that one is reported, and the word 'true' or 'false' works there.

*Reproduce.* Make a device from the preset 'DiGiCo S21, S31' and point it at a listening UDP socket. Fire a script cue containing godot.send('/channel/1/input/gain_tracking', true); then try 1 and 'true': no packet arrives and the run shows no error. Fire an OSC cue at the same address with value i:1: a packet with type T arrives.

*Fix.* In patchValuesOf send a whole number as int32 (int64 when larger), or keep a boolean as a boolean through Atom. When writeToDevice refuses, say it once on the run.

#### B55. When a serial device prints two lines within the same tick (20 ms), a script or patch hears only the last one

**Seen.** `engine/process/ProcessHost.cpp:93`, `engine/process/ProcessHost.cpp:385`, `engine/cue/Runner.cpp:17515`

Each line that arrives is collected and logged, but the step that hands a tick's inputs to a script or patch keeps only the newest value per address, and every line of one port has the same address. MIDI is exempted from that rule and serial is not. An Arduino that prints one line per sensor in a loop loses all but the last of each group, every time, and a press and release close together arrive as the release alone. The help cards and the namespace draft promise every line. Putting all the values on one line avoids it.

*Reproduce.* Declare a serial port and fire a script cue with godot.hear('/godot/serial/&lt;id>/in', (...w) => print(...w)). Have the device print 'pot 1' and 'button 1' one straight after the other: only 'button 1' is heard, though the session log holds both serial.heard records.

*Fix.* Exempt /godot/serial/&lt;id>/in from the newest-per-address rule, as MIDI is, with a cap on how many wait. Add a test with two lines in one tick.

#### B56. A JavaScript script that sends an object or an array containing itself ends the whole of Go.dot

**Seen.** *After the mend of A28.* `engine/process/JsLanguage.cpp:106`, `ThirdParty/JUCE/modules/juce_javascript/detail/juce_QuickJSHelpers.h:278`, `ThirdParty/JUCE/modules/juce_javascript/detail/juce_QuickJSHelpers.h:389`

Before a sent value reaches Go.dot's own code, JUCE converts it, walking into every object and array with no depth limit and no check for loops. A value that leads back to itself (a cue object with a `parent`, a list holding itself) overflows the script thread's stack, and as scripts run inside the engine, the show goes with it. Passing an object instead of one of its fields is a mistake somebody has to make, but it can sit in a branch that first runs during the show. The previous audit's A28 was the same kind of fault and was mended for Lua only.

*Reproduce.* Fire a script cue whose source is: const show = { cues: [] }; show.cues.push({ parent: show }); godot.after(0.5, () => godot.send('/lights/x', show)); The process ends half a second later.

*Fix.* In the prelude, flatten the arguments before calling host.out: keep numbers, words and booleans, go one level into an array, and throw a TypeError naming the call for anything else.

#### B57. Numbers a script or patch sends to a device without a description leave as 64-bit OSC doubles, a type some devices do not read

**Seen.** `engine/cue/Runner.cpp:17413`, `engine/osc/OscCodec.cpp:533`, `engine/tree/MountSender.cpp:654`

With no description there is no declared type to convert to, so the number goes out as Go.dot holds it: type tag `d`, eight bytes, even for a plain 1. OSC 1.0 obliges a receiver to know only i, f, s and b, so a simple receiver may drop the message or misread it (general knowledge about OSC; no real device was tried). The script cannot ask for an integer or a float, the help cards do not mention it, and the device's Sent count climbs as if all were well. Devices with a description are not affected for number rows, because the value is converted to the declared type. An OSC cue with f: or i: is a way round.

*Reproduce.* Add a device by hand with prefix /lights pointing at a UDP listener. Fire a script cue with godot.send('/lights/blink', 1). The packet's type tag is ',d'.

*Fix.* For a device without a description send a whole number as int32 and any other as float32. The same change in patchValuesOf mends the on/off finding.

#### B58. On Windows, under an account whose folder name has an accent, no Pure Data process cue should be able to run

**Read.** `engine/process/PdInstance.cpp:365`, `engine/process/ProcessHost.cpp:77`, `engine/Console.cpp:5514`, `ThirdParty/pure-data/src/s_path.c:427`

The patch is written to a file in the user's own application folder before Pure Data opens it. That path is UTF-8 text, but it is turned into a std::filesystem::path, which on Windows reads it in the system's ANSI code page (general knowledge, not checked here), so C:\Users\Rémi becomes C:\Users\RÃ©mi. That folder does not exist and an ordinary user cannot make it, so every patch would fail with 'the patch could not be written to ...' as the run's last printed line. Script cues are not affected, since they are never written to disk to run. Read in the code only; it needs one try on such an account.

*Reproduce.* On Windows with a Western code page, log in as a user whose folder is C:\Users\Rémi, open the example show 'Process examples' and fire 'Sensor to cues'. Expect the run to say the patch could not be written.

*Fix.* Write the file with juce::File, as PatchEditor does, and hand libpd the UTF-8 folder and name directly instead of going through std::filesystem::path.

#### B59. A script or patch saved in the external editor while the show is locked never reaches the show, even when saved again after the unlock, and pressing Edit again overwrites the file with the old text

**Seen.** `engine/process/ScriptEditing.cpp:129`, `engine/process/ScriptEditing.cpp:108`, `engine/process/PatchEditor.cpp:681`, `engine/Console.cpp:8729`

An editor opened before the show was locked stays open. A save there is noticed and refused, as it should be, but Go.dot has already recorded that text as delivered: it is not offered after the unlock, and saving the same text again changes nothing, because it looks unchanged. Pressing Edit again then writes the show's old text over the file, so unless the editor still holds the work, it is gone. The refusal shows only in the log and the engine's last-error readout, never in the editor. It needs an editor left open across a lock, which is plausible in a rehearsal.

*Reproduce.* Open a script cue in the system's editor, lock the show, type something and save. Unlock: the cue still has the old text. Save again without changing anything: still the old text. Close the editor, press Edit: the file holds the old text. The same with a patch in Pd.

*Fix.* While the show is locked, leave a save's time and text unrecorded so that it is offered after the unlock, and say so. In Watch::open, when the file on disk differs from the text last exchanged, take it in instead of overwriting it.


### Importing from Live and QLab

#### B60. A Live set with Ableton's default routing is imported with its whole dry sound passing through the first return: that return's fader, EQ and plugins act on everything, and the master fader is counted twice

**Seen.** `engine/import/AlsWalk.cpp:479`, `engine/import/AlsWalk.cpp:534`, `engine/import/AlsWalk.cpp:347`, `engine/import/AlsWalk.cpp:359`

In Live's default set the returns and the master all end on outputs 1/2. The importer gives those outputs to the first return in Live's order and turns the master into an aux that feeds it, so every dry sound crosses that return. With every fader at 0 dB and only Live's own devices on the return, the level is still right. Turn the return or the master down and the dry sound drops by the return's fader plus the master's a second time. An EQ on that return, a third-party reverb carried over, or the plugin the report invites the user to add there, then processes the whole show. The report says the master is sent into that mix 'at 0 dB', but does not say that everything passes through the return.

*Reproduce.* In Live, take a set whose returns and Main go to outputs 1/2. Put a Reverb on return A and set its fader to -10 dB, set Main to -6 dB, and play one clip at 0 dB with no sends. Import it and press GO: the clip comes out at -22 dB instead of -6. Show settings, Rack lists 'Master' as an aux whose only send goes into 'Reverb'. Importing tests/fixtures/als/sidechain.als shows the same chain.

*Fix.* Do not let a return own a pair that the master or a plain mix also uses. Make a plain mix at 0 dB for those channels and send every one of them into it, counting the master's fader once.

#### B61. A Live clip that raises one bus is imported as a fade of the whole sound: a bed already heard by another path climbs by up to 12 dB

**Seen.** `engine/import/AlsWalk.cpp:2210`, `engine/import/AlsWalk.cpp:2202`, `engine/import/AlsWalk.cpp:1476`

A sound can reach the outputs by its own send and also through a bus with a fader of its own. When a later scene raises that bus, the importer moves the level of the whole cue by the bus's change instead of moving only the send concerned. If the bus was at the bottom, the change is counted from -70 dB, so the fade ends at the +12 dB limit and the dry sound rises with it; the bus's own path is not imported at all. If the bus was only partly down, the whole sound rises by that amount and nothing is said. In the first case the only note says the sound is 'quieter here than in Live', which is the opposite of what is heard.

*Reproduce.* In Live, send a looping track to return A (outputs 1/2) at 0 dB and also route its output into a bus track with monitoring In and its fader at the bottom. In scene 2, launch a clip on the bus whose volume envelope rises from the bottom to about -6 dB over 5 s. Import and press GO twice: the sound on outputs 1/2 climbs from 0 to +12 dB, where in Live it does not move. Repeat with the bus going from -10 to 0 dB: the whole cue fades to +10 dB and the report says nothing.

*Fix.* When the moved fader is not one that every heard path crosses, move only the sends of the paths that cross it, keeping a path that starts silent. Where that cannot be done, leave the level alone and say so. Never take a difference from a fader at the bottom.

#### B62. A Live sound launched under a closed bus fader and faded in by a later scene is imported with no output, and is never heard

**Seen.** `engine/import/AlsWalk.cpp:1476`, `engine/import/AlsWalk.cpp:1806`, `engine/import/AlsWalk.cpp:1591`, `engine/import/AlsWalk.cpp:2210`

The importer keeps only the paths that are heard while the launching scene's clips play. A sound started silently under a closed 'track in' or bus fader has no such path, so its cue gets no send. The next scene's fade-in is still made, but it acts on a cue with no output, and its level is the wrong +12 dB of the previous finding. The report flags the cue as reaching no output, but does not say that a later scene should bring it up. Starting a bed silent and raising it on the next GO is an ordinary way to work.

*Reproduce.* In Live, route a looping track into a bus with monitoring In. Scene 1 launches the loop together with a bus clip whose volume is held at the bottom. Scene 2 launches a bus clip whose volume rises to 0 dB. Import and press GO twice: nothing is heard. The media cue has no send, and scene 2's fade goes to +12 dB.

*Fix.* When no path is heard at launch, keep the paths a later scene can open, as if the closed faders stood at 0 dB, and start the cue at silence so the later fade can bring it to its true level.

#### B63. A fade-out on a Live bus fed by several tracks fades and stops only the first of them: the others play on at full level, and the report says nothing

**Seen.** `engine/import/AlsWalk.cpp:1118`, `engine/import/AlsWalk.cpp:2127`, `engine/import/AlsWalk.cpp:2108`

When a clip moves a bus's volume, the importer looks for the one track that feeds the bus and takes the first in set order. The other sounds playing into it get neither the fade nor the stop, and the import counts as having nothing to report. If the first track is silent and another is playing, no fade is made at all. The same happens when the bus is fed by another bus. Groups are handled correctly: their moves reach every sound that crosses them.

*Reproduce.* In Live, route two looping tracks, Rain and Wind, into one bus with monitoring In. Scene 1 launches both loops. Scene 2 launches a bus clip whose volume goes from 0 dB to the bottom. Import and press GO twice: Rain fades and stops, Wind keeps playing at full level until somebody stops it.

*Fix.* Treat a bus as a group is treated: apply the move to every playing sound whose path crosses its fader, buses in a chain included.

#### B64. Two Live tracks listening to the same interface input make Go.dot refuse the whole input patch, so the imported show's microphones all listen to inputs 1, 2, 3

**Seen.** `engine/import/AlsImport.cpp:1267`, `engine/import/AlsImport.cpp:1696`, `engine/import/AlsImport.cpp:1119`, `engine/audio/AudioSettings.cpp:35`

The importer makes a new input for each live track and writes all their channels as one patch. Go.dot refuses a patch that names a channel twice, so none of it is kept, and the inputs fall on the first channels of the interface in order. One shared microphone therefore displaces every other. A mono track inside another track's stereo pair does the same. The code does the same for a compressor keyed from an input that also has its own live track. The report's only line is a raw 'bad-value' message.

*Reproduce.* In Live, set two tracks to monitoring In on input 51, say a dry one and an effects one, and a third on input 52, with one ordinary clip in scene 1. Import: the show's inputs are on channels 1, 2 and 3, and the report ends with '/godot/audio/inputPatch could not be written (bad-value): 50 50 51'.

*Fix.* Make one input per Live input and share it between the mic cues and the sidechain keys that use it. Handle a mono input lying inside a stereo pair explicitly, and say in words what could not be patched.

#### B65. A Live group, return or bus that is switched off is imported as if it were on: sounds silent in Live play at full level, and the report does not say so

**Seen.** `engine/import/AlsWalk.cpp:561`, `engine/import/AlsWalk.cpp:1154`, `engine/import/AlsWalk.cpp:2807`, `engine/import/AlsWalk.cpp:851`

The importer respects the activator of the track a clip is on, and leaves such a clip out with a note. It never looks at the activator of the group, the bus or the return the sound goes through. A sound inside a muted group, or sent to a muted return, therefore comes over audible with nothing written about it. A muted group holding an earlier version of some sounds is a plausible thing to find in a working set.

*Reproduce.* In Live, put a clip in a group and switch the group's activator off; send a second clip only to a return that is switched off; route a third into a bus that is switched off. None is heard in Live. Import and press GO: all three play at 0 dB, and import-report.md does not mention the mutes.

*Fix.* Treat a switched-off track on a path as silencing that path, using the held state so that a clip can still switch it on, and say so as is done for the source track.

#### B66. A Live loop drawn longer than its sound file loses the silence at its end: a one-second sound looped every two seconds repeats every second, and the report does not say so

**Seen.** `engine/import/AlsWalk.cpp:1450`, `engine/import/AlsWalk.cpp:1455`

In Live a warped clip's loop can run past the end of the file, and the rest of the loop is silent. The importer cuts the loop at the end of the file, so it repeats too soon. A bell or a drip repeats at the wrong rate, and a musical loop whose file is slightly shorter than its bars drifts off the beat a little more at each pass. Go.dot has no way to loop silence, so an exact import needs another construction, but at present nothing is reported.

*Reproduce.* In Live at 120 BPM, take a warped one-second sound, set its loop from beat 0 to beat 4 (two seconds) and launch it: it sounds every two seconds. Import and press GO: it sounds every second. Its range ends at 1 s, and import-report.md says nothing about it.

*Fix.* At least write an 'approximated' note giving both lengths. Better, copy the file with the missing silence added at its end, so that the loop has Live's length.

#### B67. A QLab workspace where nobody touched the output routing is imported with no output at all: every sound is silent

**Seen.** `engine/import/QlabWalk.cpp:1773`, `engine/import/QlabImport.cpp:358`, `engine/document/ShowDocument.cpp:3515`

The importer makes outputs only for sounds whose crosspoints QLab stored. A sound left on QLab's own routing stores none, so it is promised Go.dot's default route, which needs an output that already exists. If no sound in the workspace has stored routing there is none, and every cue is written without a route; the report says so on each one. If only some sounds are routed, the untouched ones go to the lowest output those happen to use, even a monitor or surround pair, and the report does not name it. Simple shows are the ones most likely to be hit.

*Reproduce.* In QLab, make a workspace of two Audio cues without opening their level matrix, and import it with the files present. The show has no output and GO makes no sound; each cue carries 'the show has no output to give it'. Then route one of the cues explicitly to outputs 3-4 and import again: the other cue plays on 3-4 too.

*Fix.* When any sound takes the default route, make the output pair 1-2 of its own audio patch, through the same path as the routed ones, send it there, and name that output in the note.

#### B68. QLab settings that change what is heard are dropped without a word: fade and stop others, duck others, a sound's own fade envelope, second triggers, audio effects, and a mic cue's level

**Seen.** `engine/import/QlabReader.cpp:603`, `engine/import/QlabReader.cpp:456`, `engine/import/QlabReader.cpp:383`, `engine/import/QlabWalk.cpp:2083`

The QLab reader never looks at these settings, so the import can neither carry them nor report them. A show that relies on 'fade and stop others' to change music comes over with the pieces playing on top of each other, and ducking under a voice is gone. A mic cue set to -15 dB comes over at 0 dB. The report states that the import never hides an approximation, and the namespace draft (§46.4) says audio effects are reported; neither is true here. The names of the trigger settings inside a workspace file still have to be read off a real one.

*Reproduce.* In QLab, make two music cues, the second with 'fade and stop peers' on, a third with an audio effect, and a Mic cue at -15 dB. Import: the second music cue does not stop the first, the Mic cue stands at 0 dB, and neither the report nor any cue's notes mention the three settings.

*Fix.* Read these settings and flag the cue with a note for each one that is on. Carry a mic cue's main level onto the cue. Until then, correct §46.4.


### The window

#### B69. In the warp editor, removing a zone while one of its later points is picked makes the next arrow key write outside its memory, which can crash the whole show process

**Seen.** `client/ui/WarpEditorPanel.cpp:454`, `client/ui/WarpEditorPanel.cpp:249`, `client/ui/WarpEditorPanel.cpp:684`, `client/ui/WarpEditorPanel.cpp:642`

The editor remembers the picked point as a number and does not check it when the picked warp changes underneath it. When a zone with a fine grid is removed, the pick falls back to the output's own warp, which has four points by default, while the remembered number can still be 15. The arrow key then reads and writes past the end of the list. The same happens when '+ col' or '+ row' is undone from the main window after one of the new points was picked. The window, the engine and GO are one process, so a crash takes the show with it. It needs a grid larger than the one that replaces it, and is work done while calibrating projectors.

*Reproduce.* Show settings, Video, Warp... on an output. Add a zone, give it a 4 by 4 grid, click its last point, press Remove zone, then press an arrow key. On an AddressSanitizer build it stops at once; on an ordinary build memory is corrupted silently and may crash later.

*Fix.* In refresh(), forget the picked point when the picked warp is another one or has fewer points than the number held. Check the number against the point count in keyPressed and typedPoint as well.

#### B70. With Show settings, a monitor, an OSC grid or the surface window in front, F8 pauses the show but a second F8 does not let it go on, and F9 (Doh!) works only once, until the main window is clicked

**Seen.** *After the mend of A57.* `client/ui/TransportComponent.cpp:1068`, `client/ui/TransportComponent.cpp:1053`, `client/ui/TransportComponent.cpp:1106`, `client/ui/Shell.cpp:316`

The last audit's mend sends Space, F8 and F9 from those windows to the main window. F8 and F9 are held to one action per press by a latch that opens when the main window sees the key come up, and it never does, because the release goes to the window in front. So the first press works and every later one there is swallowed with no sign. Space is not affected. A click on the main window puts it right.

*Reproduce.* Play a cue, open Show settings and leave it in front. Press F8: the show is held. Press F8 again: nothing happens. Click the main window and press F8: it goes on.

*Fix.* Give F8 and F9 the latch Space has, which asks the keyboard itself whether the key is still down.

#### B71. In Load to time, a time typed as 1:30, 12,5 or 90 s is taken as 'before the cue', so GO starts the cue from its top

**Seen.** `client/ui/HistoryPanelComponent.cpp:396`, `client/ui/HistoryPanelComponent.cpp:36`

The box understands only plain seconds with a point. Anything else is read as the word 'before' and aims before the cue, with no refusal. The box keeps showing what was typed while it holds the keyboard; it changes to 'before' only when it is left. Every other time box takes 1:30, a comma and units, as decided on 2026-11-28, and a show whose times are shown as a clock invites 1:30 here. The panel does say 'loaded: ... before it' after Load, for whoever reads it.

*Reproduce.* Show, Load to time... on a cue longer than two minutes. Type 1:30, press Return, press Load, then GO: the cue plays from its beginning. Type 90 instead and it plays from a minute and a half.

*Fix.* Read the box with model::typedTime. Keep 'before' and an empty box as before the cue; for anything else that cannot be read, leave the aim alone and say so.

#### B72. A decimal comma typed in the Dynamics or Picture panel cuts off the decimals without a word: a ratio of 2,5 becomes 2, an attack of 0,5 ms becomes 0.05 ms

**Seen.** `client/ui/DynPanelComponent.cpp:405`, `client/ui/PicturePanelComponent.cpp:978`, `client/ui/ShowSettingsWindow.cpp:170`

The number boxes in these two panels use JUCE's own text reader, which stops at the comma. What is left is limited to the row's range and written to the show. The EQ, send and fade panels take the comma as a decimal point, so the same habit works in one panel and gives a wrong value in the next. In the Picture panel a gamma of 0,9 becomes 0.1, nearly black. The box shows the number it wrote, so it can be noticed.

*Reproduce.* Open the Dynamics panel of a sound, click the Ratio number, type 2,5 and press Return: it reads 2.0:1. In a video cue's Grade page, type 0,9 in gamma: it reads 0.10.

*Fix.* Give these sliders the shared reader the EQ and send boxes use (spatcore::ui::typed::number) as their valueFromTextFunction, keeping the present value when nothing can be read.

#### B73. A point of an OSC curve dragged for more than about a second jumps back to where it was, and the drag is lost

**Seen.** `client/ui/CurveLaneComponent.cpp:347`, `client/ui/CurveLaneComponent.cpp:721`, `client/ui/CurveLaneComponent.cpp:733`, `client/ui/CurveLaneComponent.cpp:743`

While a point is dragged, the lane shows its own copy of the curve and writes it only when the mouse is let go. A timeout, meant for a write the engine refused, throws that copy away after 25 passes of the window, about one second, and does not ask whether the hand is still dragging. From then on the drag moves nothing and letting go writes nothing. No sentence says so. A quick drag works, and typing the numbers works.

*Reproduce.* Open the curve lane of an OSC cue that has a curve. Press on a point, drag it for two seconds, let go: the point is back at its old place and the show has not changed. Do the same in half a second and it stays.

*Fix.* Count the passes, and compare with the old curve, only when no point is grabbed, as the waveform editor does.

#### B74. If a sound ends while you are scrubbing it, letting go of the mouse can stop another cue

**Seen.** `client/ui/RunPaneComponent.cpp:1545`, `client/ui/RunPaneComponent.cpp:990`

When the scrubbed run ends, the pane lets the head go while the mouse button is still down. The release is then treated as a plain click on whatever is under the pointer. On the right edge that is the stop cross of the row now there; elsewhere it can aim the surface's rotaries or open a big time. Scrubbing to the end of a file is what ends the run, and it leaves the pointer near that edge. Another cue is stopped only if the pointer is over the cross column on another cue's row, either because the hand strayed down a row for finer gearing or because the ended row has left and the rows moved up.

*Reproduce.* Play two sounds. Drag the first one's head to the right until it ends, finishing at the right edge of the pane one row lower, over the second sound's cross, and let go: the second sound stops. In code: RunPaneComponent with two playing media rows; mouseDown on the first row's strip, mouseDrag to the cross column of the second, `show()` with the first run done, mouseUp there. `actions.kill` is called with the second run.

*Fix.* Remember at the press that it took a scrub, and have released() do nothing more for that press once the scrub has ended.

#### B75. Picking from an inspector menu, stepping to the next cue and opening the same menu again within three quarters of a second changes the first cue, not the one on screen

**Seen.** `client/ui/InspectorComponent.cpp:1182`

After a menu is used, the inspector leaves that row alone for 750 ms so that a refresh cannot undo the pick. If the pick moves to another cue with the same rows in that time, the heading changes but the row keeps the previous cue's address and value. Opening the menu again within the 750 ms keeps the row held for as long as it is open, so the choice goes to the previous cue under the new cue's name, and nothing is said. The menu also shows the previous cue's value as the current one, so picking that same value sends nothing. A slower hand never meets it.

*Reproduce.* Two MIDI cues in a row. Pick the first, choose a message type in the inspector, press Down at once and click the same menu again without delay. Choose another type: the first cue gets it and the second is unchanged. In code: InspectorComponent on cue One, open and shut the popup and pick; 300 ms later `show()` on cue Two; 100 ms later open the popup, keep it open 1.2 s with `show()` running, pick: `actions.set` is called with cue One's address.

*Fix.* In show(), when the cue is another one, release every line's menuHold and close any open popup before refilling the rows.

#### B76. An imported movie is not asked about (convert to HAP, bring in its sound, download FFmpeg) as long as the standby is on a sound that is ready, and nothing says the question is waiting

**Read.** *After the mend of A50.* `client/ui/Client.cpp:5278`, `client/ui/Client.cpp:5296`, `client/ui/Client.cpp:5327`, `client/model/RunModel.cpp:585`

Since the last audit the question waits while the show is in use, and 'in use' is read as any run at all. The sound on standby is a run as soon as it is made ready, so an unlocked show at rest counts as in use whenever the standby is on a sound. That is the usual state of a show being built with its audio open. The movie then stays a preview without its sound until the standby moves to a cue that has none, or somebody finds the command in the Show menu.

*Reproduce.* Unlocked show, audio interface open, the standby on a sound cue and nothing playing. Drop an H.264 movie with sound into the list: no question comes. Move the standby to a memo: the question appears.

*Fix.* Count only runs that have been launched, leaving out those armed, being prepared, done or failed. Say on the notice line that a movie is waiting to be asked about.

#### B77. While the switch that lets an AI agent run the show is on, the main window does not say so, although it is meant to

**Seen.** `client/model/Problems.cpp:1123`, `client/model/Problems.cpp:630`

The warning "An agent program may run the show - GO, Esc, the standby..." is made, but the function that sorts warnings by settings page works from a fixed list of pages, and the AI Agent page is not in it. The warning is dropped before it reaches the title line or the marks in Show settings. Decision BNZ and the AI Agent page itself both say the main window tells you while the switch is on. The switch goes back to off each time Go.dot starts, so this matters only in a session where somebody turned it on.

*Reproduce.* Show settings, AI Agent: turn on the agent, then the switch that lets it run the show, and close the window. No warning appears on the title line. In code: `model::byPage (model::machineProblems (snapshot, model::indexObjects (snapshot)))` on a snapshot where `/godot/engine/agentRun` is true returns no page, while machineProblems returns one problem.

*Fix.* Add pageName::agent to order[] and give it an icon in iconForPage. Better, let byPage end with any page its list does not name, so a new page cannot be lost the same way. Make the test check byPage and not only machineProblems.

#### B78. Once the network and MIDI monitor holds 20 000 lines it stops moving on screen, as if the traffic had stopped, while it goes on recording

**Seen.** `client/ui/NetworkMonitorWindow.cpp:154`

At 20 000 lines each new line pushes out an old one, so the number of lines no longer changes. JUCE's list repaints a row only when its number or selection changes, so nothing is redrawn, and the count under it stays at "20000 shown of 20000 kept". Old messages stay on screen until somebody scrolls, resizes, changes the filter or presses Clear. With a filter on, the list still moves whenever the number of matching lines changes. The code's own comment says a busy page fills 20 000 lines in a few minutes.

*Reproduce.* Open the monitor with steady traffic (a web page connected, or a script sending OSC) and no filter, and wait for the count to reach 20000. The last line shown stops changing. Scroll up and down again: newer lines appear. In code: count repaint requests on the table's content while calling `add()` with five captures; there are none once lineCount() is 20 000.

*Fix.* Call table.repaint() after updateContent() in add() whenever lines were dropped from the front, as readFilter already does.


### The web page

#### B79. On a tablet's web page, a tap on GO, PANIC, Doh! or Pause does nothing while another finger or a palm is touching the screen

**Seen.** `clients/console/views/transport.js:29`, `clients/console/views/transport.js:47`, `clients/console/views/transport.js:57`, `clients/console/views/transport.js:66`

The transport's buttons listen for `click` only, and Chromium makes a click only from a one-finger tap. While one finger holds a dragged level, or a palm rests on the page, a second finger's tap on GO or PANIC reaches the button as a press and a release but never as a click. No command is sent, and the page says nothing. The tap works again once the other contact lifts. PRD §3.17 says a forearm on the screen is to be expected. Safari on the iPad was not tried.

*Reproduce.* Open the web page on a touch screen in Chrome or Edge. Rest one finger on an empty part of the page, or hold a level you are dragging sideways in the inspector, and tap GO or PANIC with another finger. Nothing is sent. Lift the first finger and tap again: it works.

*Fix.* Act on pointer events for the transport's buttons: `pointerup` on the button that took the `pointerdown`, or `pointerdown` itself for PANIC. Ignore the click that follows, and keep `click` for the keyboard.

#### B80. On a tablet, the first tap within 0.7 s of lifting a finger from a dragged number is thrown away, even if it is on PANIC or GO

**Seen.** `clients/console/gestures/touch.js:435`, `clients/console/gestures/touch.js:314`, `clients/console/gestures/touch.js:318`

When a number drag ends, the page arms a guard that swallows the next click anywhere for 0.7 s, meant for the click the drag itself leaves behind. A finger that has moved leaves no such click, so the guard takes the operator's next real tap instead. If that tap is PANIC or GO, no command goes and nothing is said. The guard is spent by that one tap, so a second tap works. With a mouse the problem does not appear.

*Reproduce.* On a touch screen, pick a sound on the web page, drag its level sideways in the inspector, lift, and tap GO or PANIC within half a second. Nothing is sent. Tap again: it works.

*Fix.* Swallow a click only when its target is the dragged box or the held row, or arm the guard only for a mouse. Never swallow a click inside the transport.

#### B81. On the web page, a tap on PANIC or GO while a cue's sheet is open only closes the sheet, and a GO tapped while the page asks for a list's name fires after the question is answered

**Seen.** `clients/console/views/sheet.js:57`, `clients/console/views/sheet.js:62`, `clients/console/styles.css:1452`, `clients/console/gestures/clicks.js:260`

A sheet covers the whole page, transport included. A tap where PANIC or GO stands closes the sheet and sends nothing, and in the first 0.4 s it does nothing at all, so the stop takes a second tap. The names of a new list or cart, and the revert question, use the browser's own boxes, which stop the page. While one is open neither GO nor PANIC can act, and in Chromium a GO tapped meanwhile was sent once the box was dismissed. The first case is the likelier in a show; the boxes belong to editing.

*Reproduce.* Fire a cue, tap its row in the running pane to open its sheet, wait a second and tap PANIC: the sheet closes and the cue plays on. Tap PANIC again: it stops. Then press the + tab for a new list, tap GO while the box asks for a name, and cancel: GO fires.

*Fix.* Keep the transport above the sheet's backdrop, so its buttons work with a sheet open. Ask for names and the revert question in the page's own sheet.

#### B82. A GO pressed on the web page while the network is silent is not lost: it can fire on the show seconds later, when the network comes back

**Seen.** `clients/console/plumbing/link.js:89`, `clients/console/plumbing/poll.js:113`, `clients/console/plumbing/poll.js:121`

The page sends whenever its socket is still open, and a network that goes quiet does not close it. The browser keeps the GO and delivers it when the link returns, and the engine runs it as if it had just been pressed. If someone else has fired the cue meanwhile, the next cue goes. The link line shows the silence, in red or as `receiving the tree, N s`, but nothing connects it to GO and nothing says a press is waiting. If the browser closes the socket during the dropout, which was not tested on a tablet, the press is lost instead.

*Reproduce.* Open the web page through anything that can hold traffic without closing connections, such as a pausing TCP proxy. Pause it for six seconds, press GO on the page, wait, then resume. The engine's log shows `go` only after the resume, and the standby moves on.

*Fix.* When the poll has had no answer for about two seconds, refuse to send commands that start something, and say so on the link line. Close the socket at that point as well, so anything queued in it is dropped and a fresh one is opened.

#### B83. On a tablet, touching a cue or another run while swiping a running cue freezes the running pane, which goes on reading "live"

**Seen.** `clients/console/gestures/touch.js:71`, `clients/console/gestures/touch.js:85`, `clients/console/gestures/touch.js:138`, `clients/console/views/gogo.js:372`

A swipe on a running cue holds the pane still, and the hold is let go when that finger lifts. There is one slot for the finger, and a second finger on a cue row, a running cue or a pill takes it over, so the first finger's lift is ignored and the hold stays. From then on ended cues still show as playing and new ones do not appear, while the link says `live`. It lasts until another swipe or playhead drag is completed, or the page is reloaded. In the same way, dragging a second number while holding a first leaves the first box showing an old value.

*Reproduce.* With a cue running, on a touch screen, start swiping its row sideways without passing the kill line, touch any cue in the list with another finger, and lift both. Stop everything. The running pane still shows the cue playing, with the link reading `live`.

*Fix.* Ignore a new press while one is swiping, or end the old one properly before replacing it. Do the same for the playhead's drag and for the number's drag, which should send its `node.release`.

#### B84. In the web inspector, the up and down arrows move a cue only once and then stop or jump two places, and a trigger just added is not shown

**Seen.** `clients/console/views/inspector.js:1143`, `clients/console/views/inspector.js:1259`, `clients/console/views/inspector.js:1174`, `clients/console/views/inspector.js:1199`

The panel is redrawn only when the picked cue, the details fold or its list of fields changes. The arrows' target places, the lists of triggers and sends, the `+` buttons for mixes and the name at the top are drawn once and then go stale. After one press of the up arrow, more presses do nothing, and the down arrow sends the cue two places down. After `+ osc` the list stays empty, which invites a second press and a second trigger. Picking another cue and coming back puts it right. On a tablet the arrows are the only way to reorder cues.

*Reproduce.* On the web page, pick a cue in the middle of a list and press the up arrow twice: it moves once. Press the down arrow: it moves two places. Press `+ osc`: no trigger appears under Triggers until you pick another cue and come back.

*Fix.* Include in the redraw test what the panel draws: the cue's parent and place, its triggers and sends, header and footer, and the shown name. Working out the arrow's index from the tree at the click would mend the arrows on its own.

#### B85. The web inspector does not show a MIDI cue's note and velocity, nor any of the four EQ bands of a sound, so they cannot be seen or set from the page

**Seen.** `clients/console/views/inspector.js:43`, `clients/console/views/inspector.js:121`, `clients/console/views/inspector.js:165`

The panel finds a cue's rows with a pattern that accepts only letters, so every row with a digit in its name is left out without a word. That drops `data1` and `data2` of a MIDI cue and all the `eqB1...` to `eqB4...` rows of a sound; the EQ switch and the two filters do show. The page can make a MIDI cue but cannot say which note, controller or program it sends. The desktop window is not affected.

*Reproduce.* On the web page, add a MIDI cue and pick it: the panel has port, channel and type but no data1 or data2. Pick a sound: eqHpf is there and eqB1Gain is not, though both are in the engine's tree.

*Fix.* Allow digits after the first letter in the pattern. Add a test that every name in the page's ordering table which the schema has comes out as a row.


### Installing, tests and documents

#### B86. On Linux the FFmpeg download that Go.dot offers always fails, so a machine with no FFmpeg of its own cannot convert or preview a movie that is not HAP, or bring in a Dolby file, until the user installs one by hand

**Seen.** `engine/video/FfmpegInstall.cpp:156`, `engine/video/FfmpegInstall.cpp:49`, `engine/video/FfmpegInstall.cpp:84`, `cmake/WfgThirdParty.cmake:268`

The archive is at an https:// address. Go.dot is built without libcurl, and without it JUCE's web stream on Linux speaks plain http:// only, so the download fails at once and is reported as "could not be reached", whatever the network. The update check already works around this limit by asking through curl or wget; the FFmpeg installer does not. The .deb recommends the system's ffmpeg, so this mostly touches the tarball, or a .deb installed without its recommendations.

*Reproduce.* On Linux x86_64 or arm64 with no ffmpeg on the path, start Go.dot and accept the offer to download FFmpeg (Show > Convert the movie to HAP > Download FFmpeg). It fails immediately with "the download could not be reached", although the same address works in a browser.

*Fix.* Fetch the archive through curl or wget on Linux, as UpdateCheck does. Until then make canDownload() false there, so the window says to install ffmpeg instead.


---

## Low


### The program and the show's clock

#### B87. Opening a patch or a script to edit is done on the show's clock, so a GO pressed at that moment waits; on Windows the clock may be held again every half second for some seconds while the editor comes up

**Read.** `engine/process/PatchEditor.cpp:652`, `engine/process/PatchEditor.cpp:576`, `engine/Console.cpp:8727`, `engine/app/Raise.cpp:130`

process.edit, process.help and script.edit write the file and start the program on the clock's thread. For a second patch the clock also tries to reach the Pure Data that is still starting, for up to 250 ms each half second, and on Windows it looks through all windows by title for up to ten seconds. Nothing is lost, but a GO in that time is late by as much. Editing a patch or script is refused while the show is locked, so this is a matter for rehearsals; only the help patch can be opened under the lock. How long each step takes on Windows was not measured.

<details><summary>Reproduce</summary>

On Windows, in an unlocked show with two process cues and no Pure Data running, open the first cue's patch and at once the second's, and watch /godot/engine/latenessMax: it should rise by up to 250 ms.

</details>

*Fix.* Give the editors' watch a thread of its own for the file, the launch, the connection and the window search. The command then answers at once, and a failure is reported when that thread says so.

#### B88. On Linux, for a user with real-time rights, patches, scripts and the text editor or Pure Data that Go.dot opens all run at the show clock's own real-time priority

**Seen.** `engine/app/RealtimeRights.cpp:79`, `engine/process/PatchThread.cpp:121`, `engine/process/ScriptEditing.cpp:89`, `engine/process/PatchEditor.cpp:625`

The clock's thread takes the real-time class without the flag that keeps it from being inherited, and on Linux every thread and program it starts then has the same class. That covers patches and scripts, device connections, the copying of sounds on Save As, and the editors opened for a patch or a script. Usually nothing shows. A program that is busy or stuck in a loop would take processors away from the window and from every ordinary thread, up to the kernel's 95 % cap, and the clock could not push it aside. It applies to users in the audio or pipewire group, the setup Go.dot's own warning recommends.

<details><summary>Reproduce</summary>

On Linux, as a user in the audio group, open a show with a script cue, choose to edit the script in the system's editor, and run chrt -p on the editor's process id: it says SCHED_FIFO, priority 50. After a GO on the script cue, the list of wfg's threads shows one more at that priority.

</details>

*Fix.* Ask for SCHED_FIFO | SCHED_RESET_ON_FORK in bySystem. Threads and programs made afterwards then return to the ordinary class.

#### B89. A script stuck inside one regular expression, or one Lua pattern, is not really ended: its run fails, but it keeps a processor core busy, in practice until Go.dot quits

**Seen.** `engine/process/ScriptInstance.cpp:277`, `ThirdParty/JUCE/modules/juce_javascript/choc/javascript/choc_javascript_QuickJS.h:6326`

A stuck script is interrupted between its own instructions, but a regular expression or a Lua pattern match runs as one call that never looks at the interrupt. A pattern that backtracks badly on a long line can therefore run for hours. The run is marked process-stuck and the show goes on, but the thread stays at full load, and each new firing that meets the same text adds another. It takes a badly built pattern and a text that nearly matches it, so it is uncommon.

<details><summary>Reproduce</summary>

Fire a script cue with: godot.after(0.5, () => /^(\w+\s?)*$/.test('front of house left main fader level xyzzy abcdefghijkl!')). The run fails process-stuck after about a second, and a processor monitor shows one thread of Go.dot at 100 % from then on.

</details>

*Fix.* Have QuickJS's regular-expression loop and Lua's pattern matcher look at the interrupt every so many steps, in the build's own copies. At the least, say on the run that its thread could not be ended.


### GO, stops, sequences and Doh!

#### B90. A cue deleted while its pre-wait is counting down never ends: it stays 'waiting' and writes 50 records a second to the log

**Seen.** `engine/cue/Runner.cpp:5943`, `engine/cue/Runner.cpp:19714`

When the wait runs out, the engine asks for the cue to fire, finds it gone from the show and does nothing, then asks again on the next tick, for as long as the session lasts. A sequence waiting on that member does not go on. Stopping the run, or Esc, clears it.

<details><summary>Reproduce</summary>

1. Give a cue a pre-wait of 10 s and GO it. 2. Delete it while it counts down. 3. After ten seconds the running pane still shows it waiting, and the event log grows by 50 records a second.

</details>

*Fix.* In fireNow, when the cue is no longer in the document, end the run and release its voice and slots, as the group and curve jobs already do.

#### B91. Load to time inside an automatic sequence counts a MIDI fade, or an OSC cue with curves, as taking no time, so what follows is seated too far on

**Seen.** `engine/cue/ShowWalk.h:655`, `engine/cue/Solver.cpp:117`, `engine/cue/Solver.cpp:209`, `engine/cue/Runner.cpp:18777`

In a real run an automatic sequence waits for a MIDI fade or an OSC curve to end before starting the next member. The calculation behind load to time and the scrub counts both as instantaneous, so every later member of that scene is placed early by the length of the fade. A group's length, and that of a looping round, are short by the same amount. Scenes with no such cue ahead of the aimed point are not affected.

<details><summary>Reproduce</summary>

1. Make an automatic sequence with a 10 s MIDI controller fade, then a sound. 2. Load to 5 s inside the scene and GO: the sound is playing five seconds into its file, where a run from the top would still be in the fade.

</details>

*Fix.* Let ShowWalk::lengthOf return the end of the curves for an OSC cue with curves (no length when they loop) and the fade time for a MIDI cue that fades, using the readers the solver already has.

#### B92. A fade that should take a picture out is lost if it fires while the picture is still in its pre-wait, and the picture comes up anyway

**Seen.** `engine/cue/Runner.cpp:24092`, `engine/cue/Runner.cpp:23580`

During a picture's pre-wait there is no layer for the fade to act on, so the fade finishes at once and its 'stop when done' is forgotten. When the wait ends the picture comes up and stays. A sound in the same position is stopped, and so is a picture when a stop cue is used instead of a fade.

<details><summary>Reproduce</summary>

1. Give a picture cue a pre-wait of 5 s. 2. Add a fade aimed at it with opacity 0 and 'stop when done'. 3. GO the picture and GO the fade a second later: the picture still appears at five seconds and stays up.

</details>

*Fix.* When a picture fade that stops when done finds its target still waiting, ask the target to stop, as a sound's fade does. A fade that does not stop can wait for the layer to exist.

#### B93. If you cancel a 'fade out and stop' by killing the fade, the sound it was taking out is no longer stopped by the act's Gapless or Crossfade join

**Seen.** `engine/cue/Runner.cpp:19416`, `engine/cue/Runner.cpp:25549`, `engine/cue/Runner.cpp:2333`

Killing the fade cue in the running pane puts the sound back to playing, but leaves the mark saying a stop was already asked for. When the next member of a Gapless or Crossfade act takes over, the outgoing sound is turned down but the stop is skipped because of that mark. It plays on silently, holding its voice until its file ends; if it loops, the act does not finish and its footer does not run. By reading, a persistent bed handed back this way would also lose its place at Esc. A stop cue or Esc still ends it.

<details><summary>Reproduce</summary>

1. In a manual act joined Gapless, GO a looping sound. 2. Fire a 10 s fade aimed at it with 'stop when done', then kill that fade in the running pane. 3. GO the next sound: the first goes silent but stays in the running pane, and the act does not end after its last cue.

</details>

*Fix.* When the sound is handed back, clear the stop marks as Doh!'s hand-back does, unless another cue or hand had also asked for the stop.

#### B94. An Esc that lands within about 20 ms after a start cue has fired still does not stop its target: the sound or picture starts just after the Esc and plays on

**Seen.** *After the mend of A8.* `engine/cue/Runner.cpp:30418`, `engine/cue/Runner.cpp:30664`, `engine/cue/Runner.cpp:11057`, `engine/cue/Runner.cpp:22672`

A start cue's target is fired on the tick after the start cue itself. The last audit's mend makes Esc forget a fire still to be submitted, which covers an Esc in the same tick as the GO. An Esc arriving between that tick and the next is applied first, and the engine's own fire follows it in the same tick. A double Esc is guarded against exactly this and a graceful Esc is not. By reading, a jump cue set to 'and Go' has the same gap. The window is short, and a second Esc stops what started.

<details><summary>Reproduce</summary>

In a test rig: submit cue.fire for a start cue aimed at a sound or picture, run one tick, submit run.stopAll, then run 120 ticks. The target is playing. Submit both before the same tick and it never starts, which is the only order the present test tries.

</details>

*Fix.* In cue.fire and standby.jump, let an engine-origin record do nothing when runner.escapedInDrain(tick) is true, as run.assert already does. Add the second timing to the test.

#### B95. On a device set to be taken back, Doh! can return a fader to the value from before the previous scene, not the one it held at the GO

**Seen.** *After the mend of A68.* `engine/cue/Runner.cpp:13730`, `engine/cue/Runner.cpp:13298`, `engine/cue/Runner.cpp:21447`

A verified cue in a scene's header may be sent ahead of the GO. If the scene before writes the same address afterwards, the last audit's mend sends the value again at the GO. The first, stale send still carries the value it had replaced, and Doh! takes that one in preference to the value the desk held at the GO. So the fader goes back one scene too far, and the report does not say so. It needs a device or cue set to take back, which is not the default, and a GO that has already begun to be heard.

<details><summary>Reproduce</summary>

Set a device that can be asked to take back. Its fader stands at 0.2. Put scene two on standby with a verified header cue sending 0.8, and let it be pre-sent. Fire a cue from the scene before that writes 0.5. GO scene two (0.8 is sent again), let its sound start, then Doh!. The fader goes to 0.2; it should go to 0.5.

</details>

*Fix.* When preSendStands finds the pre-send overwritten, clear restoreAddress, restoreAtom and preSentAtom on that stale run. The value captured by the second send is then the only one Doh! sees.

#### B96. On a device whose rate cap was lowered below 50 Hz, two curves of one cue on the same OSC address do not share the turns: the first moves and the second jumps to its end value

**Seen.** `engine/tree/MountSender.cpp:60`, `engine/tree/MountSender.cpp:106`, `engine/tree/MountSender.cpp:240`

Two messages of one cue may go to the same address, such as two EQ bands told apart by their arguments. Under a cap only one message per address may leave each turn. The queue puts the message written last behind the other, and both curves are written every tick in the same order, so the same one is always in front. The second is sent only once the curves have ended. It concerns a device without a description, or a described command, and only when its cap is below the default of 50 Hz; the window has no control for that cap.

<details><summary>Reproduce</summary>

Make a device with no description and set its rate cap to 25 (/godot/mount/&lt;id>/rateCap). Make an OSC cue to /lx/eq with 3 1 0 and a second message 3 2 0, each with a 2-second curve on its last value, one to 10 and the other to -10. GO: the listener hears the first move about 50 times and the second once, at -10. At the default cap both are heard about 100 times.

</details>

*Fix.* Under a cap, let the messages waiting on one address take turns: remember when each last left and send the one that has waited longest. Add two curves to the sender's cap test.

#### B97. An insert's sidechain source changed, or a plugin value withdrawn by Undo, in the moment a cue is being made ready is not heard on that run, though the cue shows it

**Seen.** *After the mend of A60.* `engine/cue/Runner.cpp:28609`, `engine/cue/Runner.cpp:28669`, `engine/cue/Runner.cpp:28701`, `engine/audio/HostPlayer.cpp:217`

The last audit's mend sends an insert's settings again once the cue is ready: its switch, its width and the values it has. It leaves out the sidechain source, and it does not take back a value the cue no longer has. Go.dot believes the voice already holds both, so nothing corrects them until the cue is made ready again. The window is only the moment between putting the cue on standby, or firing it, and its being ready.

<details><summary>Reproduce</summary>

In a test rig: a sound with one insert and values '0:0.5 1:0.25'. Fire it and, before its arm completes, set the insert's key to 'self' and its values to '0:0.5'. Complete the arm and run some ticks. Value 0 is sent again; the key is not, and parameter 1 is never put back to the preset.

</details>

*Fix.* In the block that sends again, also call setFxKey, and send -1 for every value the arm carried that the cue no longer has. Simpler: hand the whole insert to holdFx, which goes through the same queue as the arm and so lands after it.

#### B98. Seeking a running scene to within a fiftieth of a second before an OSC cue of several messages leaves every address but its first at the previous cue's value

**Seen.** `engine/cue/Runner.cpp:15587`

After a seek, Go.dot sends the desk the values the scene held at that second. It skips any address that a cue firing in the same tick is about to write, because that write is the newer one. The list of such addresses holds only the cue's own address, not those of its further messages. For these the older value goes out just after the cue has fired, and stays. It needs two OSC cues that share a further address, and a seek landing less than one tick (20 ms) before the second one. Seeking to that cue's own time, or a little earlier, is correct.

<details><summary>Reproduce</summary>

Make a timeline scene with two OSC cues, each writing /lx/a and, as a further message, /lx/b: the first sets 0.2 at 0 s, the second 0.8 with a pre-wait of 1.01 s. Add a memo with a long pre-wait to keep the scene alive. Fire the scene, wait two seconds, then `run.seek` it to 1.0. On the wire /lx/a ends at 0.8, while /lx/b receives 0.8 and then 0.2.

</details>

*Fix.* Fill `firing` from every message of the waiting cue: its own address and the address of each `&lt;Message>` child.

#### B99. Switching off, adding or deleting a sound trigger while a hold clip started by a later one is sounding can leave that clip playing after its source has gone quiet

**Seen.** `engine/cue/Runner.cpp:28188`, `engine/cue/Runner.cpp:28106`

Each sound trigger is heard by a numbered detector, given out in the show's order. When an earlier trigger is switched off, added or deleted, the later ones move to another detector, which does not know that their source had already pressed. If the source is then between the two levels, its fall is never announced and a hold clip plays on until the source rises and falls again, its bank closes, or Esc. If the source is still above the start level, the trigger presses a second time. A fall is also lost when that trigger's own levels are changed in the same instant: a stream of level writes from the network does it, but one drag of a mark in the window does not, because it writes once on release.

<details><summary>Reproduce</summary>

Serve the `sound-trigger` fixture with a longer held.wav and an input file whose second channel is at -6 dB from 6 to 8 s, at -25 dB from 8 to 12 s, then silent. Press GO to arm the bank. At about 9.5 s, set `/godot/trigger/SND00021/enabled` (the other clip's trigger) to false. At 18 s the held clip is still `playing` and the log has no `trigger.release`. Without that edit it is released at 12 s. With the edit made at 7 s instead, the log shows a second `trigger.heard`.

</details>

*Fix.* Keep a trigger on the detector it has for as long as it exists, and give only free detectors to new ones. Accept a fall with an old serial when the slot still holds the same trigger and that trigger is in soundPressed: letting go is always safe.

#### B100. Doh! says it has put back a short sound that would already have finished, and the cue then shows as failed

**Seen.** `engine/cue/Runner.cpp:14724`

If a GO stops a sound that is still in its pre-wait, Doh! starts it again where it would have been by now. For a sound already playing, Go.dot first checks whether it would have ended, and says so; for one stopped in its pre-wait that check is missing. When Doh! comes after the moment the sound would have finished, the sound is asked to start beyond the end of its file, and the audio side refuses it. The operator reads "put back where it would be now" beside a run failed with `range-outside`. Nothing wrong is heard. The Doh! must still fall inside its window, ten seconds by default.

<details><summary>Reproduce</summary>

Make a list with a 1 s sound with a 2 s pre-wait, then a transport cue that hard-stops it. Press GO, press GO again half a second later, then Doh! four seconds after that. The log shows `list.dohReport ... "The bed: put back where it would be now"`, followed on the next tick by `run.failed ... "range-outside"`.

</details>

*Fix.* In that branch, once wants.offset is known, ask notOver (cue, wants.range, wants.offset) for a media cue, and say "would have ended by now - not put back" as the other branch does.

#### B101. A sound fired again within about 50 ms of a double Esc does not play: the command is recorded as applied, and the run it names is the one just killed

**Seen.** `engine/cue/Runner.cpp:1168`, `engine/cue/Runner.cpp:10416`

A killed run stays unfinished for about two ticks, until its voice confirms it has stopped. A `cue.fire` of the same sound in that time finds that run, takes the sound for one still playing, and does nothing, by the rule that a running sound is not started again. A run taken back by Doh! is excepted from that rule; a killed one is not. It needs a machine to meet it: a control system or a macro that sends 'stop everything' then 'play this' back to back, for a sound that is playing. A hand is too slow, and a different cue is not affected.

<details><summary>Reproduce</summary>

1. Serve a show with one sound cue of 30 s and fire it.
2. A second later, send /godot/cmd/run/killAll and at once /godot/cmd/cue/fire with the same cue, over OSC.
3. Nothing plays. The log shows `run.killAll`, then `cue.fire` with the killed run's identifier, then that run's `run.ended`.
4. Repeat with a gap between the two. With a 48 kHz hosted render and 64-sample blocks, gaps of 0 to 50 ms made no run, and 60 ms and more made a new one.

</details>

*Fix.* In `armInternal`, do not count a run whose kill still stands (`beingKilled`) as running, as is done for one Doh! took back, so the fire makes a fresh run. Where every track is in use, let that run wait for the dying one's track instead of failing with `no-track`.


### The show document

#### B102. Two 'Save As' with sounds into the same folder run at the same time, so the older version of the show can be the one left there, with a false 'could not copy' message

**Seen.** *After the mend of A10.* `engine/document/DocumentWriter.cpp:254`, `engine/document/DocumentWriter.cpp:300`, `engine/document/Bundle.cpp:1419`, `engine/document/Bundle.cpp:812`

Copies with sounds used to wait for one another; since the last audit's mend each runs on a thread of its own. Two into one folder write the same sounds through the same temporary file, so one of them can report a sound as not copied although it is there. The copy that finishes last writes the show, and that can be the one asked for first. The newer version is then found in the folder's replaced/ subfolder. The show being worked on is not affected.

<details><summary>Reproduce</summary>

In a show with a few hundred megabytes of sounds, Save As into an empty folder and choose 'Copy the sounds too'. While it copies, add a cue list and Save As into the same folder again, with sounds. The result depends on timing. In the run made here, with one 300 MB file and the second request 30 ms after the first, the copy opened without the new list and the first copy reported 'could not copy big.wav'.

</details>

*Fix.* Run copies to one folder one after the other, in the order asked, those without sounds included. Or refuse the second while the first is under way, with a sentence.

#### B103. If the agent cuts a sound, the operator clears the cuts, the agent cuts it again and the operator presses Undo, the sound ends with both sets of cuts under one identifier and the show does not open again

**Seen.** `engine/document/ShowDocument.cpp:5279`, `engine/document/ShowDocument.cpp:5343`

The first section of an edit takes a name worked out from the cue, checked only against the names in use at that moment. The agent's steps and the operator's are kept on two separate histories, so the operator's Undo can bring back an old section beside a newer one of the same name. The reader refuses a file in which an identifier appears twice. It happens only with the agent and the operator working on the same cue in that order. A save says the show would not open again.

<details><summary>Reproduce</summary>

Through the agent: section.split on an uncut sound. As the operator: clear the cuts. Through the agent: section.split again, at another second. As the operator: Undo. The cue has four sections, two of them with the same id; save and reopen: refused, 'duplicate id'.

</details>

*Fix.* Have derivedIdFor also avoid identifiers still held by either history, or salt the derived name with the identifier the command drew.

#### B104. A cue created already carrying a malformed curve, or a processor input whose address or width does not fit its device, is accepted and saved into a show that does not open again

**Seen.** *After the mend of A9.* `engine/document/ShowDocument.cpp:3201`, `engine/document/ShowDocument.cpp:3623`, `engine/document/ShowDocument.cpp:743`, `engine/document/ShowDocument.cpp:8905`

Writing a curve onto an existing cue checks that it is a curve; creating a cue with the same curve among its settings checks only that the elements are numbers. The reader then refuses the file. A device's declared inputs are checked nowhere but in the reader: an address outside the device's prefix, a width that does not fit its output, or a device whose prefix is retyped while its inputs keep the old addresses are all accepted. The curve needs a wrong command from a script, OSC or the agent. Retyping the prefix is the one an operator can do in the settings window. A save says the show would not open again.

<details><summary>Reproduce</summary>

Send /godot/cmd/cue/create with list, 0, 'fade', a name, an id, then 'points' '5 5 3': applied. Or give a device at /wfs an input at /wfs/input/1, then change its prefix to /wfs2. Save and reopen: refused in both cases.

</details>

*Fix.* Move the row judges of setAttribute into one function that insertObject calls too, and add the slot rules to reopenRefuses, or carry the slots' addresses along when the prefix changes.

#### B105. In a pasted scene, a cue that sends a sound to one named slice goes to the next slice instead

**Seen.** `engine/document/CanonicalXml.cpp:743`, `engine/cue/Runner.cpp:7776`

Copying a group gives every cue and slice in it a new name and re-points what refers to a cue, but not what refers to a slice. An 'advance' cue told to jump to the outro keeps naming the original sound's outro, does not find it in the copy, and moves on to the next slice, as if none were named. It matters only when the named slice is not the next one anyway. Choosing the slice again on the pasted cue mends it. That the pasted cue keeps the old slice was seen; what it then plays was read in the code.

<details><summary>Reproduce</summary>

In a group put a sound with three slices and a transport cue 'advance' aimed at the sound, with the third slice named. Copy and paste the group. The pasted transport's range is still the original's slice; GO it while the pasted sound plays its first slice, and it goes to the second.

</details>

*Fix.* In repointReferences, follow every row whose `refers` is not empty when its value is one of the renamed identifiers, not only those that refer to a cue.

#### B106. Splitting a slice that plays back and forth leaves its second half playing forwards only

**Seen.** `engine/document/ShowDocument.cpp:4728`, `engine/document/ShowDocument.cpp:5150`, `engine/document/ShowDocument.cpp:5171`

A split gives the new half the loop count and the end of the old one, but not the back-and-forth setting. The second half then loops in one direction. Switching it on again on that slice mends it.

<details><summary>Reproduce</summary>

Give a sound one looping slice set to play back and forth. Put the playhead in the middle and add a slice there. The first half still bounces, the second does not.

</details>

*Fix.* Copy pingPong beside loops in splitRange, as sliceSpan does.

#### B107. Copying a cue's sends and curves in one command makes a clip that no paste accepts

**Seen.** `engine/document/CueParts.cpp:275`, `engine/document/DocumentCommands.cpp:1403`

The command that copies part of a cue says it takes several parts at once. Sends and curves are both kept on the cue's sends, so asking for the two together writes each send twice, and the paste refuses the clip as malformed. The copy had answered applied. Copying them one after the other works, and that is all the window does.

<details><summary>Reproduce</summary>

On a sound cue with one send, send cue.copyPart 'sends curves' and the cue's id. Then cue.pastePart with the text at /godot/document/partClipboard and another sound cue: refused, bad-value.

</details>

*Fix.* When two parts use the same kind of child, write one child per original holding the rows of both.

#### B108. Dragging an EQ band on a cue for about four seconds cuts Undo back to its last 30 steps

**Seen.** `engine/document/ShowDocument.cpp:1205`, `client/ui/EqPanelComponent.cpp:867`

The drag is one step of Undo, as it should be, but every one of its writes is kept inside that step because frequency and gain take turns. After about 416 writes the step alone passes the history's size limit, which is JUCE's default, and the oldest steps are dropped until 30 remain. The history then stays at 30 until that large step has itself gone. Nothing says so. It matters only to somebody who wants to go back further than 30 steps.

<details><summary>Reproduce</summary>

Make 60 small edits. Drag an EQ band of a sound in both directions for five seconds. Press Undo until it stops: about 30 steps come back, not 61.

</details>

*Fix.* Create the histories with a much larger size and a larger minimum number of steps. Better still, let a joined step replace the earlier value of the same row instead of adding to it.

#### B109. Ctrl+Z also wipes out what the agent wrote afterwards on the same value, although the agent's work is promised to be safe from it

**Seen.** `engine/document/ShowDocument.cpp:2050`

If the operator changes a value, the agent then changes the same one, and the operator presses Ctrl+Z, the value goes back to what it was before the operator's change. The agent's later value is lost, while its step is still listed as if it stood. It takes the two of them editing the same row, one after the other. The design notes hold two sentences that disagree here (BNR and BNW), so the author should say which one holds.

<details><summary>Reproduce</summary>

With the AI Agent on, rename a cue in the window, have the agent rename the same cue with `node.set`, then press Ctrl+Z. The cue has its first name back, not the agent's, and 'What the agent did' still lists the agent's change as not taken back.

</details>

*Fix.* When undoing a value, compare it with what that step wrote; if an agent's step has written it since, leave it alone and say so. Otherwise keep today's behaviour, mark the agent's step as overwritten, and correct section 159.1.

#### B110. Hidden files that macOS leaves in a show folder are taken for part of the show: a backup says 'the show differs' over a .DS_Store, and a renamed show with a `._` file beside its manifest will not open

**Seen.** `engine/document/ShowFingerprint.cpp:213`, `engine/document/Bundle.cpp:842`

Every file in namespaces/ is counted as a device description, hidden ones included. A .DS_Store that Finder leaves there on one machine makes the backup say 'the show differs: the device description .DS_Store differs' and offer to take the main's show. Taking it clears the message, at the cost of the backup's undo history. Separately, when a show's folder has been renamed, Go.dot looks for any .wfg inside it, and the `._Show.wfg` that macOS can write beside a file on an exFAT stick or a share counts as a second one: the show is refused with 'has more than one manifest'. Nothing is lost, and deleting the hidden file mends both, but the second message does not say which file. The files were made by hand for this test, not by a Mac.

<details><summary>Reproduce</summary>

Backup:
1. Run a main and a backup on copies of one show and wait until /godot/pair/showMatch is true.
2. Put a file called .DS_Store in the backup's namespaces/ folder.
3. Within about six seconds showMatch is false and the alarm names .DS_Store.

Renamed show:
1. Save a show as 'Show night 1' and rename the folder 'Show tour'. It opens.
2. Add a file named '._Show night 1.wfg' in the folder and open it again: refused, 'has more than one manifest; it is not clear which show this folder is'.

</details>

*Fix.* Skip names beginning with a dot, and Thumbs.db and desktop.ini, in one helper used by `descriptionsIn`, `Bundle::contentHash` and the manifest search in `Bundle::open`.


### Sound and plugins

#### B111. A cue waiting for its plugin copy can, rarely, be launched before it has one: it plays silent and comes in part-way. The tick thread reads a list the message thread is rewriting, with no lock

**Seen.** `engine/audio/AudioHost.cpp:1565`, `engine/audio/AudioHost.cpp:1392`, `engine/audio/AudioHost.cpp:1515`, `engine/audio/AudioHost.cpp:1553`

While a cue waits for a free copy of its plugin, the message thread takes its entry off the waiting list and puts it back every ten milliseconds. If the tick asks in between whether the cue is ready, the answer is yes. The cue is launched with its insert silent until the copy arrives, which is what the wait is there to prevent. It needs a GO on a cue whose plugin copy is still loading, and then a very small window; it is also a data race.

<details><summary>Reproduce</summary>

Test with sanitizers: arm eight tracks with one plugin and stop the plugin processes so that no copy comes up; poll the pool every 10 ms on one thread while another asks in a loop whether the tracks are settled. Every 'yes' is wrong; several thousand appear in a few seconds.

</details>

*Fix.* Leave an entry in place while it is retried and take it off only once the copy is lent, with a per-voice atomic count (or a short lock) for the tick thread to read.

#### B112. When a plugin that crashed or hung comes back by itself, its cue first plays a short burst, at most eight buffers, of the old unprocessed sound from before the failure

**Seen.** `engine/plugin/ProxyLane.cpp:424`, `engine/plugin/ProxyLane.cpp:719`, `engine/plugin/ProxyLane.cpp:924`, `engine/plugin/ProxyLane.cpp:994`

What a cue sent to a plugin and has not had back stays in the shared memory. The restarted plugin process marks all of it as answered without having touched it, and Go.dot plays it. In a run with the real plugin process at 512 samples the burst was 74 ms after a hang and 31 ms after a crash, at the full dry level where the plugin was turning the sound down by 12 dB. It breaks the rule that a failed insert is silent and never dry. It happens once per automatic restart.

<details><summary>Reproduce</summary>

Play a cue through a plugin that turns it well down, record the output, and freeze or kill that plugin's `plugin-host` process. After about two seconds of silence it is restarted: the first tens of milliseconds are the cue's dry sound from the moment of the failure, at full level.

</details>

*Fix.* Have the audio thread empty the lane's queue and put its lateness back when the call to the plugin comes back on, for example with a counter moved in `forgetState`. Test it with a restarted child.

#### B113. When the disk fills in the last two seconds, or the last fiftieth, of a compressed sound's conversion, the shortened WAV is reported as good

**Seen.** `engine/audio/CompressedSound.cpp:165`, `engine/audio/InputCapture.cpp:317`, `engine/audio/InputCapture.cpp:328`, `engine/audio/TakeWriter.cpp:210`

A compressed file may be a little shorter than it says, so a stop near the end is taken as its end. A refused write looks the same to that test, so a disk that fills there leaves a WAV up to two seconds short, or up to 2 % on a long file, with no message. When it fills earlier the failure is said, but as a fault of the source file and not of the disk. Keep on a loop, and the `--capture` option, do not notice a full disk in their last buffer or at all.

<details><summary>Reproduce</summary>

Convert a three-minute MP3 or FLAC into a show on a volume with room for all but the last second and a half of the WAV. It is reported converted; the WAV ends early.

</details>

*Fix.* Ask the output stream's own status when a write is refused and after the last flush, and treat only a clean stream as the source ending. Do the same in the loop's Keep and in the capture, and say 'the disk is full'.

#### B114. One absurdly large sample from a plugin that blows up, or from a damaged float file, leaves an RMS gate shut and an RMS compressor doing nothing until the stage is reset

**Seen.** *After the mend of A2.* `engine/audio/CueDyn.cpp:230`, `ThirdParty/spatcore/dsp/EnvelopeFollower.h:61`

In RMS mode the detector squares each sample. A finite value above about 2e19 becomes infinite when squared, and the level is not a number from then on: a gate closes to its range and stays there, and a compressor stops compressing. A filter that runs away passes through such values, as can a corrupt 32-bit float file. The next cue on the voice starts clean, but an aux or a rack channel stays wrong until its stage is switched off and on or a double Esc. Peak mode recovers by itself.

<details><summary>Reproduce</summary>

Unit test on the cue dynamics: RMS mode, gate at -50 dB with an 80 dB range, a steady 0.2 signal, one sample of 1e20 in one block. The output falls to 0.00002 and does not come back.

</details>

*Fix.* Limit what the detector hears to a sane range, with nought for anything not finite, before it is handed to spatcore; or have spatcore's follower start again when its envelope is not finite.

#### B115. Opening a performance with hundreds of files from a slow share can show the cue on standby as media-missing though its file is there

**Seen.** *After the mend of A7.* `engine/audio/MediaLocator.cpp:118`, `engine/audio/MediaLocator.cpp:81`, `engine/Console.cpp:6982`, `engine/cue/Runner.cpp:21667`

At the open the place of every file is looked up in one queue, and the cue on standby waits at most 40 ms from the moment its name was queued, not from when it is asked for. On a share that takes 2 ms or so a look, a file far down the list has not been reached by then. Go.dot goes on with the performance's own media folder, while the sounds of a performance are usually in the show's folder around it, so the cue reads media-missing. The standby is not tried again by itself; a GO looks again and plays, but cold.

<details><summary>Reproduce</summary>

Test on the media locator with a look that takes 2 ms: hand it 300 names, then ask for the 250th. It answers 'not known' without waiting, with a path in the performance's own media folder. In product terms: a performance of some hundreds of sounds on a slow share, saved with the standby near the end, then opened.

</details>

*Fix.* Move a name that is asked for to the front of the queue and count the 40 ms from the question. Make the standby ready again when the answer lands, as is done for pictures.

#### B116. A knob or OSC control bound to a parameter of an aux's insert moves nothing, and nothing says so; the same binding on a sound cue's insert works

**Seen.** `engine/tree/ParameterTree.cpp:4096`, `engine/binding/BindingBridge.cpp:118`

Each parameter of an insert should be published as `/godot/fx/&lt;id>/p&lt;n>`, with the plugin's own words for it at `t&lt;n>`. The tree makes them by walking the cue lists only, so the inserts of an aux, which sit under the rack, have none. A binding takes its range and current value from that node; without one it writes nothing and shows no fault. OSCQuery clients, the web page and the agent cannot see these parameters either. Writing to the address directly does work, and so do the plugin's own window and a fade aimed at the aux.

<details><summary>Reproduce</summary>

1. Make an aux and put a plugin with known parameters on it. Put a plugin on a sound cue as well.
2. List /godot/fx/&lt;cue's insert> and /godot/fx/&lt;aux's insert> over OSCQuery: only the first has p0, p1, t0 and t1.
3. In Show settings > Bindings, make two OSC bindings with pickup off, one to each insert's p0, and send each 0.1, 0.2 and 0.3.
4. The cue's `values` row follows. The aux's does not move, and the log holds no write by its binding.
5. `node.set /godot/fx/&lt;aux's insert>/p0 0.8` is accepted and shows in `values`.

</details>

*Fix.* Walk the rack's channels as well as the lists when these nodes are made. Separately, have a binding whose target is not in the tree say so in its row.

#### B117. When a plugin window's change cannot be written to the show folder it is dropped without a word, and the cue goes on playing without it

**Seen.** `engine/plugin/PluginEditorChild.cpp:728`

What a plugin window changes beyond its parameters (an impulse response, a sample, a mode) is written to a file under plugins/state/ a second and a half after the last change, then named on the cue. If the file cannot be written, because the disk is full, the folder is read-only or the share has dropped, the helper gives up as if it had been kept. It does not try again until something else is changed in that window, and it says nothing. The window goes on showing the new setting while the cue keeps its old one. Turned parameters are safe, since they reach the show another way.

<details><summary>Reproduce</summary>

1. Open a show and make its plugins/state/ folder impossible to write, for instance by putting an ordinary file named `plugins` in the show folder.
2. Open a plugin's own window from a cue's FX panel and change something that is not a parameter, such as an impulse response.
3. Wait two seconds: the cue's /godot/fx/&lt;id>/stateFile does not change, and neither the window nor the FX panel says anything.
4. With the folder writable, the same steps fill `stateFile`.

</details>

*Fix.* On a failed write keep the change pending, try again every few seconds and once more on closing, and pass a sentence back for the FX panel, such as 'this plugin's setting could not be written to the show folder'.


### Main and backup

#### B118. A GO given on the backup within the last tenth of a second before a dropped link is noticed can still be played by the main when the link returns, seconds late

**Seen.** *After the mend of AG7.* `engine/pair/PeerLink.cpp:656`, `engine/pair/PeerLink.cpp:736`, `engine/pair/PeerLink.cpp:1944`, `engine/Console.cpp:7203`

The main judges a passed-on command by how late the last ping on that connection was, and pings go ten times a second. A GO sent after the cut but before the next ping is first in the queue when the link returns, and the last ping known is the punctual one from before, so it is played. It needs the press in that short gap and a link back before the system drops the connection. When the main is the one following, after the backup took over, no pings travel its way and no late command is refused at all.

<details><summary>Reproduce</summary>

Test on the pair stream: ten pings 100 ms apart arriving on time, then a relayed `go` that arrives eight seconds after the last of them, then the late pings. The `go` is handed on and the count of late relays stays at nought.

</details>

*Fix.* Also refuse a relay when the connection has had no ping for longer than the link's timeout. Send pings in the other direction too when the main follows.

#### B119. A sound that starts in the few tenths of a second after Play begins on the backup as far into its file as the pause was long, and the backup says it is in step

**Seen.** `engine/Console.cpp:9594`, `engine/Console.cpp:7279`, `engine/cue/Runner.cpp:484`, `engine/cue/Runner.cpp:597`

To start a sound on the main's sample, the backup joins the main's clock line, sent every half second, with its own. After a pause both lines have to start again. The backup's does so after about 0.16 s, but the main's is the one from before the pause until its next message. Between the two, a launch looks late by the whole pause, and the sound is moved that far into its file. The comparison takes the same wrong figure back off, so nothing is reported. A GO, or a timeline member or follow-on falling due in that window, is affected. A pause longer than the rest of the file should put the sound at or past its end (read, not run).

<details><summary>Reproduce</summary>

Two linked serves with real or hosted audio. Standby on a sound, Pause, wait 4 s, Play, and GO about 0.24 s after Play. Read run/&lt;id>/position on both a second later: about 0.9 s on the main, 4.8 s on the backup, with pair/inStep true. Repeat a few times: the width of the window varies.

</details>

*Fix.* Send the main's clocks at Play and on the tick its line restarts, and have the backup treat the map as untrusted from a pause until a line made after it has come. Refuse to move a sound into its file by far more than a tick could ever be late.

#### B120. The warning that a seated backup shows its pictures as written, not as fades left them, is gone after a third of a second

**Seen.** *After the mend of AG4.* `engine/Console.cpp:9658`, `engine/pair/Summary.cpp:271`, `engine/cue/RunnerSeat.cpp:860`

After the previous audit a backup says, when it is seated with pictures up, that they show as their cues write them. That sentence is held in the same place as the in-step comparison's, and the first summary that matches clears it, 0.3 s after the seat. A picture's opacity is not compared, so the backup then reads in step with no alarm although a backdrop faded out on the main is at full on the backup. With a still picture up, another sentence takes its place. The warning is not written to the log, and only the first of several seat notes is ever shown.

<details><summary>Reproduce</summary>

On the main, start a movie cue and fade it out without stopping it. Start the backup, or press Realign, and watch its banner or pair/differs: the sentence about pictures appears and is gone in about 0.3 s, pair/inStep reads true, and the picture is at full.

</details>

*Fix.* Keep the seat's notes in a place of their own, shown on both machines until the pictures they are about have ended or somebody puts them away, and write them to the log.

#### B121. A backup that joins while quantised clips play starts the next quantised clip at once instead of on the bar, though it does say it is out of step

**Seen.** `engine/cue/RunnerSeat.cpp:230`, `engine/cue/Runner.cpp:10277`

The beat grid (where its bars count from, its tempo, which runs are on it) is not in the position a joining backup is seated from. The backup believes nothing is on the grid, so the next quantised GO starts there immediately and anchors a new grid, up to a bar ahead of the main. The backup says it is not in step, and Realign puts that clip where the main's is. The wrong grid stays, so the following quantised clip should be off again, and a tempo set by a Tempo cue should be lost too (both read, not run). Only quantised cues, such as an imported Live set, and only a backup that joined while they played.

<details><summary>Reproduce</summary>

Two media cues with "starts on" set to bar, sync/bpm 60. GO the first on the main, start the backup and wait for in step. GO the second in the middle of a bar: the main waits for the bar, the backup plays it at once and says so.

</details>

*Fix.* Carry the grid and each run's place on it in the position, moved to the backup's clock as a timecode's map is. Until then, note it on the seat when the main's grid is live.

#### B122. If one of the main's two addresses is a name and its name server does not answer, the working path stalls for seconds: the main reads the backup as gone and GOs pressed on the backup play late

**Seen.** `engine/pair/PeerLink.cpp:1662`, `engine/pair/PeerLink.cpp:1909`, `engine/pair/PeerLink.cpp:656`

One thread looks after every path of the link. Giving up a path that has not opened after 2 s waits for the name look-up still going on, for as long as the system takes. Meanwhile the good path sends no pings and no commands, and this repeats at every redial. Commands pressed on the backup in that time leave when the look-up ends; the main takes the connection for a prompt one and plays them, up to 8 s late in the test, although the backup has already given them up as unconfirmed. It needs two addresses, one typed as a host name, and that name's server away. The guide asks for IP addresses, which avoid it.

<details><summary>Reproduce</summary>

On the backup, set the main's addresses to a working IP address and a host name whose look-up hangs (a DNS server that drops queries). The main's pair/linked goes true and false every few seconds. Press GO on the backup while it is false: the main plays it when the look-up ends.

</details>

*Fix.* Resolve names on a thread of their own and dial the numbers, or hand a path being given up to another thread to close. Drop a command that has waited in the backup's queue longer than the link timeout.


### Video

#### B123. A movie conversion whose source stops answering cannot be cancelled, and Go.dot then does not finish quitting

**Seen.** *After the mend of A33.* `engine/video/Conversion.cpp:249`, `engine/video/Conversion.cpp:239`, `engine/video/Conversion.cpp:590`

The previous audit's A33 was mended for the step that takes the sound out. The step that converts the pictures still looks at the cancel request only between frames, and waits for the next frame with no time limit. If FFmpeg stops sending without ending, as it may when a network share or an external drive hangs, Cancel does nothing and quitting waits for that thread for ever, so the process must be killed by hand. A source that fails with an error is handled properly.

<details><summary>Reproduce</summary>

Point WFG_FFMPEG at a folder holding a stand-in ffprobe that describes a 320x180 movie and a stand-in ffmpeg that writes ten raw frames and then sleeps. Start a conversion, wait until its progress stands still, then cancel it: it stays 'converting'. Quit: the process does not end.

</details>

*Fix.* Wait for a frame at most 200 ms at a time and look at the cancel flag each time; on a cancel kill FFmpeg before joining the reader, as the code after the loop already does.

#### B124. Rarely, dragging a warp corner or another output setting while a live capture is up closes and reopens the captures and inserts, and the picture drops out for about a second

**Seen.** `engine/video/VideoRenderChild.cpp:3400`, `engine/video/VideoRenderChild.cpp:3207`, `engine/video/VideoRenderChild.cpp:2991`, `engine/video/VideoRenderChild.cpp:3104`

The engine rewrites the video configuration as an output is edited, and the drawing thread reads it on each frame. If a read falls inside a write it gives up after 64 immediate tries, and the code goes on with an empty configuration, which reads as no input and no insert declared: every camera, card input, NDI receiver and insert is closed, then opened again on the next frame. The window is a fraction of a millisecond per write, so it is rare: one reviewer saw it twice in 37 seconds of dragging, and three further runs of 40 seconds never did. Forced, the camera was dark for 0.9 s.

<details><summary>Reproduce</summary>

As a test: run the renderer with the test camera as an input, mark the configuration as being written for one second and then finish the write. The input reads not connected and is opened again. By hand: with a camera capture up, drag a warp corner for some minutes and watch for a drop-out.

</details>

*Fix.* Keep the last configuration read well and use it when a read fails. A short pause between tries would also make failures rarer.

#### B125. An AJA output at 59.94 Hz loses its embedded sound after about 43 hours without being reopened

**Read.** `engine/video/render/Card_aja.cpp:820`, `engine/video/VideoRenderChild.cpp:3821`

The time since the card's output was opened is worked out in 64-bit whole numbers whose intermediate product overflows after 42.7 hours at 59.94 Hz and about 85 hours at 29.97. The card's clock then reads as negative, no further sound is placed, and nothing is reported. The shared code has a similar overflow, after 43 to 51 hours depending on the rate, which on a DeckLink only stops an output that has fallen behind from being moved forward. Reopening the output starts the count again. Worked out from the code, not run.

<details><summary>Reproduce</summary>

In a small test, evaluate (frame * 1001 * 1000000000) / 60000 in signed 64 bits for frame 9 214 157 and 9 214 158: the second is negative. On hardware: leave an AJA output at 59.94 carrying sound open for 43 hours.

</details>

*Fix.* Work out whole seconds first and then the remainder, in both places, so that no product goes near the limit.

#### B126. A still wider or taller than 16384 pixels draws nothing, while its cue reads as ready and no problem is shown

**Seen.** `engine/video/render/Painter.cpp:532`, `engine/video/render/Painter.cpp:586`

The painter uploads a still at its own size without comparing it with the largest picture the graphics card takes, 16384 pixels on most cards, and does not check that the upload worked. The layer then draws nothing, although the read-ahead counts the still as ready. No message is given. It concerns only very large stills, such as a panorama prepared for a wide blended wall.

<details><summary>Reproduce</summary>

Make a PNG 17000 pixels wide and 200 high, all white, and put it up with a video cue. The canvas stays black and the cue reads ready. The same picture at 16000 wide shows.

</details>

*Fix.* Scale a picture past the card's limit down as it is read, or report it as failed with its size and the limit.

#### B127. Adding a font file to the show silently replaces a different font whose file has the same name

**Seen.** `engine/video/ShowFonts.cpp:374`, `client/ui/PicturePanelComponent.cpp:833`

A font is copied into the show under its own file name, and a file already there under that name is overwritten without comparing the families. With plainly named files such as Regular.ttf, the second font removes the first from the show, and the answer says only that the file is carried. Text cues in the first font then fall back to an installed copy or to the default font. The namespace draft has the window ask before a face of the same family is replaced; no such question exists either.

<details><summary>Reproduce</summary>

Take two font files of different families and rename both to Regular.ttf, in two folders. In a text cue's font menu choose 'Add a font file...' and add the first, then the second. Only the second family is left among the carried fonts.

</details>

*Fix.* When a file of that name holds another family, copy under a free name, such as 'Regular 2.ttf'. When it is the same family and style, ask before replacing it, as the draft says.

#### B128. If a cue's start is moved earlier while the 'used part' of its movie is being converted, the cue ends up starting at the wrong picture

**Seen.** `engine/video/Conversion.cpp:815`, `engine/video/Conversion.cpp:836`, `engine/video/Conversion.cpp:720`

Converting only the part the cues use keeps ten seconds either side of what they need, worked out when the conversion is asked for. When it finishes, every cue on that movie is moved onto the shorter file and its times are shifted by the old cut. A cue moved in the meantime to a point before what was kept, or a new cue there, is set to the first frame of the shorter file, and nothing says that its material is missing. One undo brings the original file back.

<details><summary>Reproduce</summary>

Set a movie cue to start at 60 s and convert the movie to Hap, the part the cues use. Before it is done, set the start to 20 s. When the conversion finishes the cue starts at 0 of the new file, which is second 50 of the original.

</details>

*Fix.* When the conversion finishes, work out the used part again. If a cue now reaches outside what was kept, leave it on the original file and say so.

#### B129. A plain Hap movie whose encoder writes black as DXT1's fourth code shows the layer below through those black pixels

**Seen.** `engine/video/render/Painter.cpp:634`

Plain Hap has no transparency, but its frames go to the graphics card in the DXT1 format that has a transparent code, and the movie shader reads it. In a file whose encoder uses that code for black, those pixels show whatever is on the layer below. Over an empty canvas nothing is seen. Files made by Go.dot do not use the code, two files made by FFmpeg did not either, and no real file that does was found. The processor's own decoder makes the same mistake and was seen doing so; the graphics-card path was read, not run.

<details><summary>Reproduce</summary>

Decode the DXT1 block 00 00 FF FF FF FF FF FF (first end below the second, every pixel index 3) with hap::pixelAt as Texture::dxt1. It returns alpha 0. Laid as a movie over an orange fill through Compositor.h's colourAt, the pixel is #ff8000 where it should be #000000. On the graphics card, play a Hap1 file holding such a block over a fill.

</details>

*Fix.* Draw a dxt1 movie frame with its alpha not read (grade_b.w = 1 for Hap1, whatever useAlpha says), and remove the 'a = 0.0' for dxt1 in Hap.h's decodeBlock. Add a test with a three-colour block.


### Surfaces, MIDI and bindings

#### B130. In an unlocked show, a D700 whose dial is set to act as a fader loses part of its turns, up to half, when it moves a number of the show

**Seen.** `engine/surface/SurfaceBridge.cpp:5217`, `engine/surface/SurfaceBridge.cpp:2043`, `engine/surface/SurfaceBridge.cpp:3826`, `engine/Console.cpp:10169`

The guide asks for "volume encoders act as fader/Pitchbend" to be unticked in the Configurator, and says Go.dot reads the ticked dial too. Ticked, the dial sends a position and Go.dot counts the difference from the last one. Every number it writes is an edit to the show, after which the surfaces are declared again and the dial's last position is forgotten, so the next position only says where the dial is and turns nothing. The dial's colour is also sent again at every edit, ticked or not. Under the lock nothing is lost.

<details><summary>Reproduce</summary>

Declare a D700 with a cue's level on the master dial. Send pitch-bend positions on channel 9 rising by 256 every tick, and declare the surfaces again after each write, as `wfg serve` does. From -20 dB, 48 detents reach -8.6 dB; without the new declaration they reach -0.6 dB.

</details>

*Fix.* Carry the dial's last position, its remainder, its pending recentre and its colour over with the rest when the surface has kept its shape.

#### B131. A joystick bound in Rate mode to a whole-number parameter does not move it unless the step per tick reaches half a unit: at the default speed a 0 to 40 parameter never moves, and a 0 to 100 one only from half a push

**Seen.** `engine/binding/Scaling.cpp:193`, `engine/binding/BindingBridge.cpp:938`

In Rate mode the push adds a small step every 20 ms. When the parameter is a whole number the sum is rounded, and the part lost is not kept, so any step under one half brings it back to where it was, for ever. Steps between one half and one count as one, so the speed is wrong too. Continuous parameters are not affected.

<details><summary>Reproduce</summary>

Bind a MIDI controller in Rate mode, at the default speed 0.5, to a device's whole-number parameter with range 0 to 40. Hold it at full push for five seconds: the value stays where it was.

</details>

*Fix.* Keep the unrounded position with the binding while the push lasts, reset it when something else moves the value, and write only its rounded value.

#### B132. If a MIDI binding or trigger on a lower pad's note is added or switched on while a pad is held, letting that pad go is not heard: a clip set to stop on release plays on until Esc or another press

**Seen.** `engine/surface/SurfaceBridge.cpp:5109`, `engine/surface/SurfaceBridge.cpp:898`, `engine/surface/SurfaceBridge.cpp:1780`, `engine/Console.cpp:6791`

A pad surface gives its strips the notes no binding or trigger has taken (§162). When a note is taken, every pad after it moves by one strip, and a pad held at that moment is released on the wrong strip, or not at all if its own note was the one taken. Only a clip whose release is set to `hold` is affected, and only when the show is edited while a hand is on a pad.

<details><summary>Reproduce</summary>

A pad surface from note 36, a clip on the fifth pad with release `hold`. Hold note 40. Meanwhile add a MIDI trigger on note 37 of the same port. Let note 40 go: no `strip.release` is sent and the clip plays on.

</details>

*Fix.* Remember the note each strip was pressed by and release by that. Or, when the notes differ after a new declaration, release every held pad first.

#### B133. If a MIDI Esc button loses its cable or its power while held down, Go.dot takes it as held for three quarters of a second and does Esc Esc: everything is cut and the footers are skipped

**Seen.** *After the mend of A44.* `engine/binding/BindingBridge.cpp:993`, `engine/binding/BindingBridge.cpp:418`

An Esc held for 750 ms on a control that says when it is let go is the immediate stop, as on the keyboard. When the port closes in between, no release can ever arrive, and Go.dot goes on counting the button as held. The mend of A44 (BWK) lets go of a rate control in this case but not of a button. It needs the connection to go within 750 ms of the press, so it is rare.

<details><summary>Reproduce</summary>

Bind a MIDI note as a Button that does Esc. Send note-on, then close that port's input without a note-off, by unplugging the interface. After 750 ms `run.killAll` is submitted.

</details>

*Fix.* Remember the port a button's press came in on and, when that port closes, take the button as let go, with no command.

#### B134. A Mackie desk connected through a separate MIDI interface or network MIDI, switched off and on during a show, stays blank with its faders wrong until each value changes

**Seen.** `engine/surface/SurfaceBridge.cpp:2503`, `engine/surface/SurfaceBridge.cpp:3424`

Go.dot paints a surface whole when its MIDI port comes back. When the desk loses its power but the interface it is plugged into does not, the port never goes, and Go.dot goes on believing the desk shows what it was last sent. If the desk introduces itself again when it starts, Go.dot reads that message and repaints nothing, because the serial is the one it knows. Whether a given desk does so was not checked on hardware. Desks on their own USB are not affected, and switching the surface off and on in Show settings brings it back.

<details><summary>Reproduce</summary>

Declare an `mcu` surface and let it settle. Send it the handshake message F0 00 00 66 14 01 &lt;serial> &lt;challenge> F7 once, then again a second later. Nothing is sent back the second time: no names, lights or fader positions.

</details>

*Fix.* Remember when Go.dot last asked a unit who it is; a handshake that arrives without having been asked for means a unit that has just started, and the surface is painted whole.

#### B135. When the port of a D700 or Mackie is put on another unit while its Pan page is up, or while the faders are flipped, everything is painted on the new unit except the Pan button's light, which stays dark

**Seen.** `engine/surface/SurfaceBridge.cpp:3441`, `engine/surface/SurfaceBridge.cpp:3892`, `engine/surface/SurfaceBridge.cpp:5058`

Painting a surface whole starts by forgetting what each light was sent. The Pan light, added with §113, is missing from that list, so Go.dot thinks it is already lit. It shows only when the port is opened again with the surface connected before and after, as when it is moved to another device in Show settings. A cable pulled and put back goes another way and is not affected. The light comes right at the next change of page.

<details><summary>Reproduce</summary>

Open the Pan page on a D700: note 0x2A is lit. Put its port on another D700 or Mackie in Show settings. The new unit receives its names, faders and other lights but no message for note 0x2A. The same test on the Send page lights note 0x29 again.

</details>

*Fix.* Add `bank.panLed = -1;` beside the other lights in the repaint.


### Devices and the network

#### B136. A client that stays connected but stops reading makes Go.dot's memory grow until its connection ends

**Seen.** `engine/oscquery/OscQueryServer.cpp:1083`, `engine/oscquery/OscQueryServer.cpp:1174`, `engine/oscquery/OscQueryServer.cpp:968`, `ThirdParty/juce_simpleweb/websocket/server_ws.hpp:163`

If a tablet or OSCQuery program hangs or is suspended with its connection open, everything meant for it waits in memory. Go.dot stops the live stream to it after two seconds, but never closes the connection itself, and news of every cue starting or ending goes on being queued. The growth per cue is small, so it matters for an installation that runs for days, or for a client that listens to a value moving all the time. The show clock is not held up.

<details><summary>Reproduce</summary>

Connect a WebSocket client to the port, send `{"COMMAND":"STREAM","DATA":"/godot"}` and never read again, keeping the socket open. Fire cues repeatedly and watch the process's memory: it keeps growing after the client has been dropped from the stream, and falls only when the client's connection ends.

</details>

*Fix.* Count unsent frames per connection whatever they carry. Past the bound, shut the socket itself a moment after the close frame.

#### B137. A device found on the network that changes its IP address can go on being offered at the old one until Go.dot is restarted

**Seen.** `engine/oscquery/Discovery.cpp:742`

Discovery adds each new address of a device to its list and never removes the old one; each announcement renews them all together. When both addresses are on a network this computer is on, the old one is offered, and picking the device then asks an address where nothing answers. A device that is away for more than two minutes, or that withdraws its old address properly, is listed correctly. Typing the address by hand is the way round.

<details><summary>Reproduce</summary>

With Go.dot open and a device listed under the discovered ones, change that device's address on the same network without switching it off for long. The list still gives the old address. Without a device: send Go.dot's discovery an mDNS answer for a host at 192.168.77.10, then others for the same host at .50 with the cache-flush bit set; the list still says .10.

</details>

*Fix.* When an A record carries the cache-flush bit, drop the addresses of that name that are not in the same message or heard within the last second. Give each address its own expiry.

#### B138. After a USB or Thunderbolt network adapter is unplugged and plugged back with the same address, devices on that network are no longer discovered until Go.dot is restarted

**Seen.** `engine/oscquery/Discovery.cpp:324`, `engine/oscquery/Discovery.cpp:577`

Go.dot joins the discovery group once per network address and remembers which ones it has joined. When the adapter goes, the system forgets the membership but Go.dot does not, so when the adapter returns with the same address it is skipped. Announcements on that network are then not heard, and Go.dot no longer answers when others look for it there. Devices already in the show are not affected. Seen on Linux; the other systems were not tried.

<details><summary>Reproduce</summary>

On a Linux laptop using a USB Ethernet adapter with a fixed address, open Go.dot, unplug the adapter, wait a few seconds and plug it back. `/proc/net/igmp` shows 224.0.0.251 joined on it before, and no longer after, even past the next 30-second look. A device started on that network then does not appear in the list.

</details>

*Fix.* At each look, take out of `interfaces` the addresses that are no longer present. To catch a quick return as well, try the join again each time and treat 'already a member' as success.

#### B139. A client of Go.dot's own MQTT broker is disconnected every time it subscribes to more retained messages than the system takes in one go (about 140 KB here)

**Seen.** `engine/mqtt/Broker.cpp:448`

When a client subscribes, the broker sends it all the matching retained messages in a single write. If the system's send buffer takes only part of it, the broker treats that as a dead connection and closes it. The client reconnects, subscribes and is dropped again. It takes a large set of retained messages and a client that subscribes to everything, such as Home Assistant or Node-RED on `#`; ordinary use stays far below this.

<details><summary>Reproduce</summary>

Turn on Go.dot's broker, publish 300 retained messages of 1 KB from one client, then subscribe to `#` from another computer on the network: it receives part of them and is disconnected, each time. With 20 messages it stays connected.

</details>

*Fix.* Keep what was not written at the front of the client's queue and go on when the socket is ready for writing. Drop the client only when a write really fails or its queue passes a bound.


### Scripts and patches

#### B140. On Linux, a second save within the same second as the first can go unnoticed, so the show keeps the earlier text until the next save

**Seen.** `engine/process/ScriptEditing.cpp:128`, `engine/process/PatchEditor.cpp:674`, `ThirdParty/JUCE/modules/juce_core/native/juce_SharedCode_posix.h:350`

Go.dot notices a save by the file's modification time, which JUCE gives in whole seconds on Linux. If the half-second look falls between two saves made in the same second, the second one has the same time and is never read. A script looked at in the instant an editor has emptied the file but not yet written it can likewise be taken as empty, and on Linux stay so (read in the code, and very rare). Saving once more with any change brings the text in.

<details><summary>Reproduce</summary>

On Linux, open a script cue in an editor. Save twice with different text inside one clock second, half a second or more apart. The cue often keeps the first text while the file holds the second.

</details>

*Fix.* Compare the file's size or text as well as its time, or read the time in nanoseconds. For scripts, leave the time untaken when the read comes back empty, as the patch editor does.

#### B141. In a JavaScript script, nothing after an `await` or inside a `.then` ever runs, and an error inside an async handler is not reported

**Seen.** `engine/process/JsLanguage.cpp:58`, `engine/process/JsLanguage.cpp:285`, `ThirdParty/JUCE/modules/juce_javascript/choc/javascript/choc_javascript_QuickJS.h:11765`

Promises queue their continuation for the host to run, and neither Go.dot nor JUCE's JavaScript engine ever runs that queue. An async handler therefore stops at its first await without a word, and a mistake in it, which would normally be printed with its line, disappears. The queue is also never emptied, so an async handler on a busy address should slowly use more memory (not measured). A script author who writes async by habit sees a script that half works and says nothing.

<details><summary>Reproduce</summary>

Fire a script cue with: godot.hear('/dev/in', async (v) => { print('before', v); await null; print('after', v); }); and send a value to /dev/in from that device. Only 'before' is printed.

</details>

*Fix.* Run the pending jobs at the end of each tick and print rejections. Or, when a handler returns a promise, say 'a script cannot wait; use godot.after', and add it to the help card.

#### B142. In the DiGiCo SD preset the Multis and the matrix inputs cannot be controlled: they are listed only under the literal name `*`, and a cue aimed there finishes as if it had worked while nothing is sent

**Seen.** `scripts/presets/digico_sd.py:89`, `scripts/presets/digico_sd.py:569`, `engine/osc/OscCodec.cpp:581`

The preset's generator numbers the channel strips it has a count for and copies the rest as written, so six rows of the console's list kept their `*` as a name: solo, fader, mute and name of a Multi, and the matrix inputs' send level and on. Go.dot never sends an address with a wildcard, so such a cue goes to done, sends nothing and shows no error. Typing the real address, /sd/Multis/1/mute, fails bad-address because the description has no such row. Every other section of the preset is numbered correctly.

<details><summary>Reproduce</summary>

Make a device from the preset 'DiGiCo SD, Quantum' and point it at a UDP listener. GO on an OSC cue to /sd/Multis/*/mute with i:1: the cue ends normally and nothing arrives. Change the address to /sd/Multis/1/mute: the run fails bad-address.

</details>

*Fix.* Give Multis and Matrix_Inputs counts in the generator, regenerate and raise the preset's version. Have `wfg presets --check` refuse a name containing `*`.


### Importing from Live and QLab

#### B143. In a set saved by Live 10 or older, a scene that sets its tempo by its name ('Song 90 BPM') is imported at the set's tempo, and the report does not mention the tempo

**Seen.** `engine/import/AlsReader.cpp:853`, `engine/import/AlsReader.cpp:840`, `engine/import/AlsWalk.cpp:1370`

Before Live 11 a scene set the tempo, or the time signature, by having it in its name. The import's Live 10 branch reads the name, the annotation and the colour and nothing else, so the song's warped clips are stretched to the set's tempo and the GO gets no tempo cue. Live 11 and later sets are right, since they store the tempo separately. The report may say that a clip is warped to some speed, but not that a scene's tempo was missed. Unwarped clips keep their speed.

<details><summary>Reproduce</summary>

In a Live 10 set at 100 BPM, name a scene 'Song 90 BPM' and launch a warped 120 BPM clip in it. Import the set. The cue's speed is 0.833 instead of 0.75, the GO has no tempo cue, and the report says nothing about 90 BPM. Without Live: edit tests/fixtures/als/live10.als.xml the same way (scene name, IsWarped true), read it and walk it.

</details>

*Fix.* In the SceneNames branch, look in the name for a number followed by BPM and for a signature such as 6/8, and set tempo and timeSignature with their enabled flags, as the Live 11 branch does.

#### B144. An unwarped Live clip that is transposed is imported untransposed and at the wrong speed, though Go.dot could play it as Live does

**Seen.** `engine/import/AlsWalk.cpp:1410`, `engine/import/AlsWalk.cpp:1370`

With Warp off, Live transposes by playing the file faster or slower, which is what Go.dot's varispeed does. The import treats every transposition as a pitch shift it cannot make and leaves the speed at 1. A drone taken an octave down in Live plays an octave higher and in half the time. The report says the clip plays untransposed, but gives as the reason that Go.dot only moves pitch with speed, and does not say that the length is wrong. For warped clips the note is correct.

<details><summary>Reproduce</summary>

In Live, turn Warp off on a clip, set Transpose to -12, and import the set. The cue's speed is 1, where 0.5 varispeed would match Live, and the report reads 'transposed -12 semitones in Live; Go.dot moves pitch only with speed, so it plays untransposed'.

</details>

*Fix.* For an unwarped clip, set the rate to 2^((coarse + fine/100)/12) in varispeed, and count the pre-wait and any fade at that rate. Keep the present note for warped clips.

#### B145. When a bypassed EQ Eight comes before the active one on a Live track, or on a return, the import leaves out the EQ that was heard

**Seen.** `engine/import/AlsWalk.cpp:1841`, `engine/import/AlsWalk.cpp:330`, `engine/import/AlsImport.cpp:402`, `engine/import/AlsImport.cpp:1420`

The import takes the first EQ Eight on the sound's path without asking whether it is switched on. If that one is bypassed nothing is written, and the active EQ behind it is never looked at, nor are its automation curves. It happens on the clip's own track, across a group (a bypassed EQ on the track, an active one on its group), and on returns. The report says 'the first is the cue's EQ, the others are reported', while the cue has no EQ at all.

<details><summary>Reproduce</summary>

In Live, put two EQ Eights on a track, the first switched off, the second with a -9 dB bell at 1 kHz. Import. The cue's EQ is flat, and its note says that the first of 2 EQ Eights is the cue's.

</details>

*Fix.* Skip an EQ Eight that is off and not switched on by the clip, both where a sound's EQs are gathered and where a return's are, as is already done for the compressor and the gate.

#### B146. The import report does not mention follow actions on Live clips, grooves, or a pan set on a group, a return, a 'track in' or the master, although the documentation says it does

**Seen.** `engine/import/AlsWalk.cpp:2725`, `engine/import/AlsReader.cpp:683`, `engine/import/AlsWalk.cpp:1917`, `docs/godot-namespace-draft-0.1.md:19007`

Leaving these out of the show is decided and documented; not saying so is the fault. The namespace draft (§29.4, and BCH in §113) promises that follow actions and grooves are reported and that the pans of carrier, group, return and master tracks are noted. Only a scene's follow action and the clip's own track's pan reach the report. A set whose ambience chains clips by follow action stops after one clip, and a group panned to one side plays centred, with nothing in the report to point at either.

<details><summary>Reproduce</summary>

Import a Live set where one clip has its follow action on and where a group holding a sound is panned hard left. The cue has no pan, and import-report.md contains no line about the follow action or the group's pan.

</details>

*Fix.* Add a 'not imported' note on the cue for a clip's follow action or groove, and one note per track for a pan away from centre on any track, return or master a heard path crosses.

#### B147. A QLab network fade with `#v#` in two arguments is imported as a fade of the last one only; the other stays at its start value, and the report says nothing

**Seen.** `engine/import/QlabWalk.cpp:2369`, `engine/import/QlabWalk.cpp:2402`

The import remembers one faded argument and overwrites it at each `#v#` it meets. A message such as '/pan `#v#` `#v#`' becomes a cue whose second value moves while the first is sent at its start value throughout. With no duration, only the last argument gets the end value. Messages with a single `#v#`, by far the usual case, are right.

<details><summary>Reproduce</summary>

In QLab, make a network cue '/pan `#v#` `#v#`' as a 1D fade from 0 to 1 over 5 s, and import the workspace. The OSC cue has the values 0 0 and one curve, on the second argument, and the report has no line about it.

</details>

*Fix.* Keep a list of the faded arguments and give each the same curve, or the end value when the fade has no duration.

#### B148. An import that fails after copying its sounds, on a full disk for instance, leaves the folder and its copies behind, and the window then refuses to import again under that name

**Seen.** `client/ui/Client.cpp:6554`, `engine/import/AlsImport.cpp:1749`, `engine/import/QlabImport.cpp:963`, `engine/import/ImportCommon.cpp:389`

The importer makes the folder and copies the sounds first, and writes the show last. If that last step fails, nothing is removed. The message shows the path that could not be written, but does not say that the copied sounds are still there. The window refuses any folder that already exists, not only one holding a show, so the same name works again only once the folder is deleted by hand. The command line accepts the same folder. Seen from the command line on a full disk; the window's refusal is read in the code.

<details><summary>Reproduce</summary>

Import a Live set or a QLab workspace into a folder on a nearly full disk, so that show.xml cannot be written. The folder and its media/ remain. Free some space and import again from the window under the same name: '&lt;name> is already there - choose another name'.

</details>

*Fix.* Remove the folder on failure when the import itself created it, or have the window refuse only a folder that holds a show, as the importer does. If the copies are kept, a cut-short file should be deleted when its copy fails.

#### B149. The note on a QLab 'start first' group whose members are all linked by auto-continue or auto-follow says each needs its own GO, when one GO plays them all

**Seen.** `engine/import/QlabWalk.cpp:1384`, `docs/godot-qlab-extraction-0.1.md:369`, `docs/godot-namespace-draft-0.1.md:808`

The import counts the group's members before it folds linked ones into a single chain. A start-first group whose cues all follow on from each other therefore ends up with one member and plays on one GO, as in QLab, yet its cue is marked as approximated with a note that the others each need a GO. Playback is right. QLab 4 has no playlist, so such chains are common there, and an operator may trust the note and plan GOs that are not needed.

<details><summary>Reproduce</summary>

In QLab 4, make a 'start first and go to next cue' group of three network cues, the first two set to auto-continue, and import it. The group holds a single 'Chain from ...' group, and its note says 'each of the others needs its own GO here'.

</details>

*Fix.* Build the members first, then choose the advance and write the note from the number of items they became.


### The window

#### B150. With the Import window or the Update the show's template window in front, Esc does not stop the show, nor do Space, F8 and F9 work; About answers Esc but not the other three

**Read.** *After the mend of A57.* `client/ui/ImportWindow.h:42`, `ImportWindow.cpp:582`, `client/ui/TemplateReviewWindow.h:40`, `client/ui/AboutWindow.cpp:103`

Every secondary window has to hand the show's keys on by itself, and these three were missed when the last audit's mend was made. With a cue sounding and one of the first two in front, Esc does nothing until the main window is clicked. They are normally open only while a show is being built.

<details><summary>Reproduce</summary>

Play a sound, then choose File > Import and leave its window in front. Press Esc: the sound goes on. Click the main window and press Esc: it stops. In About, Esc stops it, but Space, F8 and F9 do nothing.

</details>

*Fix.* Give the two windows the key handling the others have (Esc to the stop, the rest handed to the main window), and end About's the same way.

#### B151. A choice made in some panel menus is now and then lost, and has to be picked again: the dynamics detector and key, the insert's sidechain key, the picture's key, the curve and warp menus, the mixdown layout

**Seen.** `client/ui/DynPanelComponent.cpp:658`, `client/ui/DynPanelComponent.cpp:725`, `client/ui/ChannelsPanelComponent.cpp:625`, `client/ui/ChannelsPanelComponent.cpp:525`

JUCE selects the item picked and tells the panel one message later. If the window's pass falls in between, it puts the engine's old value back and the panel reads that instead. The same fault was reported on 2026-10-24 and mended for the inspector, the EQ and some settings tabs, but these menus did not get the mend. It needs a pass already waiting when the menu shuts, so it is occasional, and the menu shows the old value again. In the Channels panel a lost pick fills the grid again from the old layout, so levels typed by hand go without the new layout arriving; Undo brings them back.

<details><summary>Reproduce</summary>

Pick another detector in the Dynamics panel many times on a busy window: now and then the menu returns to the old word. As a test: call setSelectedId with an asynchronous notification on the menu, call the panel's show() with the old reading, then let the message loop run; the old value is written.

</details>

*Fix.* Give each of these menus a MenuHold, as the EQ's shapes have. In chooseLayout() do nothing when the layout picked is the one the cue already has.

#### B152. On a locked show, a repeat count set on a sound that has no range stays on screen although it was refused, and is put later on the first range somebody makes

**Seen.** `client/ui/RangeTableComponent.cpp:333`, `client/ui/RangeTableComponent.cpp:279`, `client/ui/RangeTableComponent.cpp:538`

A sound with no range shows one row for the whole file. Changing it asks for a range and keeps the value until the range arrives. A locked show refuses the range, but the value is never dropped, so the table goes on showing 5 repeats or 'for ever' while the sound still plays once. The refusal does appear on the window's notice line. If the show is unlocked and a first range is made another way, the old value is written to it. Picking another cue clears it.

<details><summary>Reproduce</summary>

Lock the show, pick a sound with no range, open its waveform and type 5 in the row's repeats: it stays at 5. Unlock and drag an edge of the waveform to make a range: that range has 5 repeats.

</details>

*Fix.* Grey the table's controls when the show is locked, and drop the pending value after about a second without a range, as the waveform does for the edge it is waiting on.

#### B153. If a member of a timeline group is deleted or moved by somebody else while a bar is being dragged, letting go can give another cue the new start time

**Seen.** `client/ui/TimelineComponent.cpp:168`, `client/ui/TimelineComponent.cpp:177`, `client/ui/TimelineComponent.cpp:217`

The drag remembers the bar's place in the list and not which cue it is. If the members change during the drag, that place holds another cue, and the start is written to it. Two people, or a person and an agent, have to be editing the same group at the same moment. One Undo takes it back.

<details><summary>Reproduce</summary>

Open a timeline group of three cues in the window. Hold the first bar mid-drag and delete that cue from the web page, then let go: the second cue's pre-wait changes.

</details>

*Fix.* Remember the cue's identifier at the press and find its bar again on each pass; end the drag when it is gone.

#### B154. Several number boxes refuse a decimal comma: the warp editor's opacity and point boxes without a word, the curve, waveform level and OSC value boxes with a sentence that does not name the comma

**Seen.** `client/ui/WarpEditorPanel.cpp:179`, `client/ui/WarpEditorPanel.cpp:677`, `client/ui/CurveLaneComponent.cpp:102`, `client/ui/CurveLaneComponent.cpp:211`

These boxes read what is typed with the strict reader made for logs and files, which knows only the point. The value is left as it was, so nothing wrong is written, unlike the Dynamics and Picture panels. In the warp editor nothing happens and nothing is said. The curve lane's time box also refuses 1:02, which decision BKM says any time box takes.

<details><summary>Reproduce</summary>

Open the warp editor, pick a point, type 0,5 in its x box and press Return: the old number comes back and nothing is said. In the waveform's level lane, type -3,5 for a point: it is refused, while -3.5 is taken.

</details>

*Fix.* Read typed numbers in the window through one shared reader that takes a comma for the point, and the curve's time box through model::typedTime. Say something when a warp box refuses.

#### B155. The waveform's curve menu shows garbled characters in 'Paste ... - not this kind of curve'

**Seen.** `client/ui/WaveformEditorComponent.cpp:843`

The dash in this menu line was encoded twice in the source, so the menu draws an a with a circumflex and two invisible characters in its place. It is cosmetic, and shows only when a copied curve does not fit the one picked.

<details><summary>Reproduce</summary>

Copy a level curve in the waveform editor, change to the pan curve and open the curve menu: read the greyed Paste line.

</details>

*Fix.* Write the dash as the escaped bytes \xe2\x80\x94, as the other strings do, or use a plain hyphen.

#### B156. In a picture's grade, the red, green and blue curves that are not picked can be told apart only by their colour, against law 8

**Read.** `client/ui/PicturePanelComponent.cpp:650`, `client/ui/PicturePanelComponent.cpp:638`, `client/ui/PicturePanelComponent.cpp:552`

The curve view draws every curve that has been set, the picked one bright and the others as thin faint lines in red, green, blue or the ink colour. Nothing else says which is which. Somebody who does not see red from green has to press each button in turn to find out. Nothing is played wrongly.

<details><summary>Reproduce</summary>

On a video cue's Grade page, give the R and G curves a point each, then pick B: two faint lines differ only in their colour.

</details>

*Fix.* Write the curve's letter at the end of its line, or give each its own dash.

#### B157. The first time PRESET is opened after a file was added to the presets folder, the device made is not the one picked

**Seen.** `client/ui/ShowSettingsWindow.cpp:3577`, `client/ui/ShowSettingsWindow.cpp:3520`, `client/ui/ShowSettingsWindow.cpp:3398`

Opening the menu asks for your presets folder to be read again. The new list arrives while the menu is open, and the pick is then looked up by its position in the new list, not in the one the menu showed. Your own presets come first, so one added file shifts every preset after it and the device made is the one listed just before the one picked. The next opening is right. The device's row shows which preset it came from, so the mistake is visible and can be undone.

<details><summary>Reproduce</summary>

Show settings, Network. Press "Show presets folder", copy a valid preset file into it, go back to Go.dot, press PRESET and pick a shipped preset. The row that appears is made from the preset listed before it. In code: open the menu on one PresetTable, publish a table with one more user preset, then pick: `preset.createFromPreset` carries the neighbour's slug.

</details>

*Fix.* Keep the slugs the menu offers in a member filled as it opens, and commit from that list.

#### B158. A range outside its file, a multichannel cue with no layout, a lost sidechain key or a deaf sound trigger shows on the title line as "Missing files", numbered 0, and pressing it does nothing

**Seen.** `client/model/Problems.cpp:1149`, `client/ui/TransportComponent.cpp:432`, `client/ui/TransportComponent.cpp:451`, `client/ui/Client.cpp:3876`

The warning that belongs to no settings page was made for missing files. Four other kinds of problem now use it too, but its number, its heading and the cue it takes you to are still worked out from missing files alone. With none missing it reads 0 and a press does nothing. With some missing it counts and steps through those only. The sentence in the tooltip is right, and the cue carries its own mark in the list, so the problem can still be found by hand.

<details><summary>Reproduce</summary>

On a sound with ranges, swap the file for a shorter one so that a range ends past the new end. The title line shows a warning numbered 0, its tooltip starts "Missing files - press to pick the next cue whose file is missing:", and pressing it does nothing.

</details>

*Fix.* Keep the cue's identifier in Problem and collect it for every problem without a page. Word the button for cues that need something, not for missing files.

#### B159. If a finished cue leaves the running pane while you are clicking a cross, the next cue down is stopped instead of the one you aimed at

**Seen.** `client/ui/RunPaneComponent.cpp:1260`, `client/ui/RunPaneComponent.cpp:1416`, `client/ui/RunPaneComponent.cpp:1545`

The stop cross acts when the mouse button comes up, on the row under the pointer at that moment. If a row above disappears or gets shorter between press and release, everything moves up and the kill goes to the cue below. The window is only the length of a click, so it is rare, but the wrong sound stops. A press on a part of a row that does not scrub, slid onto the cross column before letting go, also stops that row's cue.

<details><summary>Reproduce</summary>

Three rows A (finished), B and C. Press the mouse on B's cross and hold it until A leaves the pane, then let go without moving: C stops. In code: RunPaneComponent, mouseDown on B's cross, `show()` without A, mouseUp at the same point; `actions.kill` is called with C.

</details>

*Fix.* Note the run's identifier when a cross is pressed. On release, kill that run only if the pointer is still on the cross of the same run, and never kill for a press that began elsewhere.

#### B160. For a cue playing backwards, elapsed and remaining time are swapped in the running pane: it starts with nothing remaining, and the remaining time then grows

**Seen.** `client/model/RunModel.cpp:396`, `client/model/RunModel.cpp:413`, `client/model/RunModel.cpp:448`

The two times are worked out from the position in the file as if it always moved forwards. At a speed below nought the position falls from the end to the start, so the pane shows the full length as elapsed at the start and counts the remaining time up from nought. The way back of a bouncing range is handled, but a negative speed is not, with or without ranges. The same figures are used for the big time across the pane. Playback itself is right.

<details><summary>Reproduce</summary>

Set a 45 s sound's speed to -1 and press GO. The pane shows about 45 s elapsed and 0 remaining. Five seconds later it shows 40 s elapsed and 5 s remaining, where it should be the other way round.

</details>

*Fix.* In countOf, when row.rate is below nought measure from the end: elapsed is playTo minus the position and remaining is the position minus playFrom. Do the same inside a range, flipping the bounce's test.

#### B161. On a locked show, a click on a group's "loop" or "for ever" box stays shown although it was refused, and the next groups picked show the same false tick

**Seen.** `client/ui/InspectorComponent.cpp:1270`

The inspector resets the loop boxes only when the engine's count differs from the one it last read. After a refused click the engine's count has not moved, so the boxes keep the click. The row is reused for the next cue with the same rows, so another group with the same count is also shown as looping. The document is unchanged and playback is right; only the panel is wrong, until a group with another count is picked or the panel is rebuilt.

<details><summary>Reproduce</summary>

Lock the show, pick a group that plays once and click "loop". The box stays ticked. Pick another group that plays once: its box is ticked too.

</details>

*Fix.* Compare the engine's count with what the boxes say now, not with the last count read, leaving a short hold for a click still on its way to the engine.

#### B162. Show settings goes on saying "Unlock the show to change the show settings." after the show has been unlocked

**Seen.** `client/ui/ShowSettingsWindow.cpp:11378`

The sentence is written on every refresh while the show is locked, and nothing removes it when the lock comes off. The window is kept when closed, so the sentence is still there when it is opened again. The tabs and Apply do work; only the sentence is wrong. It goes when an Apply, a save or an error writes something else on that line.

<details><summary>Reproduce</summary>

Lock the show and open Show settings. Unlock the show: the sentence stays under tabs that now work.

</details>

*Fix.* Remember that the line holds the lock's sentence, and clear it on the first refresh that is not locked.

#### B163. In the inspector a decimal comma works only in boxes of seconds: a level, trim or speed typed as -3,5 is refused as "type-mismatch"

**Seen.** `client/ui/InspectorComponent.cpp:1415`, `client/ui/ShowSettingsWindow.cpp:9129`

Only rows measured in seconds go through the reader that takes a comma for a point. Every other number is sent as typed, and the engine reads a point only. The edit is lost, the box goes back to its old value, and the message is the engine's "type-mismatch", which does not mention the comma. So the same panel takes 0,5 in Pre-wait and refuses it in Level. Nothing wrong is written.

<details><summary>Reproduce</summary>

Pick a sound and type 0,5 in Pre-wait: it is taken. Type 0,5 in its level or its speed: it is refused and the old value comes back.

</details>

*Fix.* In commitField, for a numeric row, turn a single comma between digits into a point before sending. Use the same reader as for the other number boxes already reported.

#### B164. A cell opened in the cue list and closed without typing puts back its old text if another client changed it meanwhile

**Seen.** `client/ui/CueListComponent.cpp:660`

On closing, the box is compared with the cue's present value, not with the text it opened with. If a tablet, a second operator or an agent changes that name, number or time while the box is open, the untouched old text looks like an edit and is sent, undoing their change without a word. It needs two hands on the same cell at the same moment, and Undo brings the other value back.

<details><summary>Reproduce</summary>

Double-click a cue's name in the list. Rename that cue from the web page. Click elsewhere in the desktop list without typing: the old name comes back.

</details>

*Fix.* Keep the text the box opened with, and send nothing when the box still holds it.

#### B165. Typing a fade's target as a number or name says no cue has it when that cue is inside a folded group

**Seen.** `client/model/Reorder.cpp:638`, `client/ui/Client.cpp:665`

What is typed is looked up only among the rows the list is drawing, and a folded group or section hides its members from it. The window then says "no one cue is numbered or named 12" although the show has one. For the same reason, if two cues share a number and one is folded away, the visible one is taken without the usual refusal. Unfolding the group makes it work.

<details><summary>Reproduce</summary>

Put a cue numbered 12 in a group and fold the group. Pick a fade and type 12 as its target: the notice says no one cue has that number. Unfold the group and type it again: it is taken.

</details>

*Fix.* Look the text up among all the list's cues in the snapshot, not among the drawn rows.


### The web page

#### B166. On a Mac, a cue bound to a Cmd+key chord probably fires only once from the web page, until the browser window loses focus

**Read.** `clients/console/gestures/keys.js:280`, `clients/console/gestures/keys.js:292`, `clients/console/gestures/keys.js:152`, `clients/console/gestures/keys.js:156`

The page remembers a bound key as held until that key's release arrives, and ignores further presses until then. Browsers on macOS are known not to report the release of a letter let go while Cmd is down; this was not checked on a Mac here. The key then stays held: the next presses do nothing, and a sampler clip that plays while its key is down is never let go. Clicking away from the browser clears it. Plain keys, function keys and Ctrl chords are not affected, nor is the desktop window.

<details><summary>Reproduce</summary>

On a Mac, bind a cue's key trigger to Mod+K, open the web page in Safari or Chrome, and press Cmd+K twice. The second press should do nothing. On any system it can be simulated by sending the page Meta down, K down, Meta up, without a K up, twice.

</details>

*Fix.* When the Meta key comes up, release every held key that was pressed with it. Treating a fresh, non-repeating press of a held key as a release followed by a press would also cover it.

#### B167. Clicking a cue's trigger or send in the web inspector, or a cue on a cart, replaces the show list's load-to-time aim with something it cannot load

**Seen.** `clients/console/gestures/clicks.js:408`, `clients/console/views/inspector.js:1177`, `clients/console/views/inspector.js:1213`, `engine/cue/Runner.cpp:29308`

Every plain click on something that can be picked also aims the list GO acts on. Triggers, sends and a cart's cues can be picked too, and the engine accepts any identifier it knows, so an aim already set is overwritten. The page does say `the aim names nothing this list holds`, but the load button stays lit and does nothing when pressed. The standby and what is playing are not touched, and picking the cue again restores the aim, though not an offset changed since.

<details><summary>Reproduce</summary>

On the web page, pick a cue that has a trigger and note the aim bar. Click the trigger's row in the inspector: the aim bar shows a bare identifier. Press `load to time`: nothing happens.

</details>

*Fix.* Aim only when the clicked row is in the cue list and the list shown is the one GO acts on. The engine could also refuse an aim at anything that is not a cue of that list.

#### B168. If one of several picked cues is deleted from another client, F on the web page flags none of the others until you pick again

**Seen.** `clients/console/gestures/keys.js:372`, `clients/console/views/inspector.js:1001`, `engine/document/DocumentCommands.cpp:1668`

The page keeps the deleted cue in its pick, although the panel counts only those still there. F writes every picked cue's flag as one all-or-nothing edit, and the missing cue makes the engine refuse the lot. The page shows the refusal, naming an address and not a cue. Picking the cues again puts it right.

<details><summary>Reproduce</summary>

Pick three cues on the web page, delete one of them in the desktop window or on another page, then press F on the first page. The panel says 2 cues, a `bad-address` refusal appears and neither cue is flagged.

</details>

*Fix.* Have one function answer which picked cues are still in the show, and use it for F as the inspector already does.

#### B169. The web page cannot make a radio cue: its row of new-cue buttons has no "+ radio"

**Seen.** *After the mend of A73.* `clients/console/views/inspector.js:671`, `client/model/NewCue.cpp:32`, `engine/document/SchemaTable.generated.h:48`

The desktop window offers a radio cue and the engine makes one, but the page's list of kinds was not extended when the kind was added. The earlier mend of A73 gave the page the order of a radio cue's rows and not the button. A radio cue made elsewhere can be picked and edited on the page. It matters only when building a show from the page.

<details><summary>Reproduce</summary>

Pick any cue on the web page and look at the add buttons under Structure: there is no `+ radio`. The desktop window's new-cue row has one.

</details>

*Fix.* Add `radio` to the page's list of kinds, with a test that holds that list to the engine's.

#### B170. A cue that ran without sending, because its device or MIDI port is switched off, or that played dry for want of its rack channel, looks the same as one that worked

**Read.** `clients/console/views/gogo.js:297`, `client/model/RunModel.cpp:622`, `engine/cue/Runner.cpp:6495`, `engine/cue/Runner.cpp:18238`

The engine publishes a warning on the run in these cases: `not-sent`, `no-channel`, `left-to-operator` after a Doh!, and `sought` for a timecode member. The schema says it is there to be read in words. Neither the web page nor the desktop window reads it; both show only a run's error. The one most likely to matter in a show is a sound playing without its plugins because another cue holds the rack channel, since it goes on for as long as the cue does.

<details><summary>Reproduce</summary>

Switch off sending on a MIDI port, run a MIDI cue on it, and look at the running pane in the window and on the page: nothing says the message was not sent. A search for `not-sent` or `no-channel` in the two clients' code finds nothing.

</details>

*Fix.* Show the warning's words on the run's row in both clients, apart from the error, for example `not sent: sending is off` and `without its rack channel`.


### Installing, tests and documents

#### B171. On Linux, choosing a show that will not load, from the start window or File > Open show..., gives no reason: the start window just closes, and nothing is written in any log

**Seen.** `engine/plugin/ChildLaunch.cpp:146`, `engine/Console.cpp:3817`, `engine/Console.cpp:3967`, `engine/Console.cpp:4680`

Go.dot opens the show in a second process whose output is thrown away. If the show is damaged, or was saved by a newer version, that process writes its reasons to the discarded output and ends. The alert that would show them exists on Windows and macOS but does nothing on Linux. The start window has closed by then, so the user sees Go.dot vanish. For the same reason, on every system a show opened this way leaves none of its messages in the launch log that README.txt asks testers to attach.

<details><summary>Reproduce</summary>

On Linux, copy a show, damage its show.xml, start Go.dot so that the start window appears, and open that copy. The window goes after a few seconds; there is no message on screen, on the terminal, or in the log folders.

</details>

*Fix.* Load the show in launchShowWindow before starting the process, as is already done for the last show, and return its problems to the window that asked. Also give the new process a log file for its messages.

#### B172. On Windows, installing a new version replaces an example show that was edited and saved in the install folder, and uninstalling deletes it, without warning

**Read.** `packaging/windows/go.dot.iss:91`, `cmake/WfgInstall.cmake:99`, `cmake/WfgInstall.cmake:95`, `engine/Console.cpp:3707`

The example shows are installed inside the program's folder, by default one the user may write to, and a double-click opens them there for editing. The next setup copies its own show.xml and state.xml over them without asking, and the uninstaller removes them. It only touches somebody who builds on the example where it is instead of using Save as..., so it is uncommon, but no copy is kept.

<details><summary>Reproduce</summary>

On Windows, open Examples\Process examples from the install folder, add a cue, save, then run the setup of a newer version and open the show again: the cue should be gone.

</details>

*Fix.* Install Examples and Untitled with onlyifdoesntexist and uninsneveruninstall, or have Go.dot treat a show inside its program folder as it does one in its data folder: say so when it opens and offer Save as...

#### B173. On Linux and macOS, started from the menu or a double-click, Go.dot does not start and says nothing when its log folder cannot be created

**Seen.** `packaging/go.dot.sh:65`, `packaging/go.dot.sh:40`, `packaging/macos/launch.sh:23`, `packaging/macos/launch.sh:47`

Both launchers stop at the first error, and they create the log folder and file before starting the program. If the home folder is read-only, the log folder belongs to root after an earlier run with sudo, or HOME is not set, the script ends there and its error goes nowhere visible. Go.dot itself takes the opposite view of a session log it cannot write: it says so and the show goes on. Rare.

<details><summary>Reproduce</summary>

On Linux: run  HOME=/proc/none ./go.dot.sh >out 2>&1  from the tarball folder. It exits with code 1, "mkdir: cannot create directory" is in out, and no window opens.

</details>

*Fix.* Make the log optional in both scripts: redirect to it only if the folder and file can be made, give HOME a fallback, and always go on to start wfg.

#### B174. The licence notices in every download leave out libraries that are in the program and one of the Tracktion patches, point to licence texts that are not in the download, and are out of date about JACK, spatcore and the number of submodules

**Seen.** *After the mend of A70.* `THIRD_PARTY_NOTICES.md:10`, `THIRD_PARTY_NOTICES.md:85`, `THIRD_PARTY_NOTICES.md:99`, `THIRD_PARTY_NOTICES.md:264`

The file does not name the audio, image and plugin libraries that JUCE compiles in (FLAC, Ogg, Vorbis, WebP, PNG, JPEG, zlib, LunaSVG, PlutoVG, VST3 and, on Windows, ASIO), nor the third Tracktion patch. Several licences ask that their text go with the program; the file gives paths inside the source tree instead, and those folders are not in a download. It says JACK is kept out, which is no longer true on Linux, that Go.dot uses JUCE 8.0.13, and that there are nine submodules where there are twelve. No effect on a show; it matters to whoever redistributes Go.dot.

<details><summary>Reproduce</summary>

Search THIRD_PARTY_NOTICES.md for "redistribution", "FLAC", "libpng" or "0003": nothing is found. Compare it with patches/tracktion_engine/series, JUCE's JUCE.spdx.json, the JUCE_JACK line in cmake/WfgThirdParty.cmake and the output of git submodule status.

</details>

*Fix.* Correct the entries, and install a licences folder holding each library's own licence file. Have check-pins.py also require every patch in each series to be named in the notices.

#### B175. The tester's guide, in both languages, tells a first-time user to press a "media" button that is labelled "audio", and leaves the "radio" button out of its list

**Read.** `docs/Go.dot_TryItOut_English.md:59`, `docs/Go.dot_TryItOut_English.md:111`, `docs/Go.dot_TryItOut_Français.md:61`, `docs/Go.dot_TryItOut_Français.md:113`

Step 4 of the ten-minute introduction lists the buttons of the Add row with "media" among them, and the cue templates line sends the reader to a "media" menu. In the window that button says "audio". A reader will probably work it out.

<details><summary>Reproduce</summary>

Open a show, look at the Add row above the cue list, and compare it with step 4 of "Your first show in ten minutes" in either guide.

</details>

*Fix.* Write "audio" for "media" in the two places of each guide, and add "radio" to the list.

#### B176. The README says CI tests Linux, macOS and Windows under both locales; macOS and Windows are tested under C only

**Seen.** `README.md:329`, `.github/workflows/ci.yml:49`, `.github/workflows/ci.yml:428`, `.github/workflows/ci.yml:503`

The French-locale run is made on Linux alone, on purpose, and the workflow file explains why. The README still promises both locales on all three systems. No effect on the program.

<details><summary>Reproduce</summary>

Compare the sentence on CI in the README with the filters of ci-macos and ci-windows in CMakePresets.json.

</details>

*Fix.* Write "on Linux under both locales, on macOS and Windows under C".

#### B177. The two failures left on Linux's optimised build come from the tests, not from the product; until they are mended that step cannot stop a real release-only fault

**Seen.** `tests/ProcessTests.cpp:1009`, `tests/InputCaptureTests.cpp:86`, `.github/workflows/ci.yml:290`, `engine/process/ProcessHost.cpp:208`

The stuck-patch case counts on 50 million passes of [until] lasting seconds. Optimised, they take about 120 ms on a 2.1 GHz machine, and a patch is called stuck only after 100 ms, so on a faster machine the loop simply ends in time and the patch is rightly not stuck. The capture cases work out each expected value twice, `channel + n * 1.0e-4f`, once to write the file and once to check it, and an optimising compiler may round the two loops differently in the last bit. With only the test file optimised for a newer x86-64 and the product left unoptimised, the check at InputCaptureTests.cpp:296 fails in the same way, while the product code between the two only copies samples. What was not shown is why CI's own GCC does it, since that compiler was not at hand. Nothing given to users is wrong, but the optimised suite on Linux stays report-only because of these two.

<details><summary>Reproduce</summary>

Capture: compile tests/InputCaptureTests.cpp alone with g++ -O3 -march=x86-64-v3, link it with the ordinary Debug engine and test main, and run the case "input capture: a ring too small for a held writer...": line 296 reports several hundred to over a thousand mismatches. Process: time a patch of [msg 50000000] into [until] in Pure Data built at -O3 (about 120 ms at 2.1 GHz), then change the case's count to 5000000 and run it optimised: the patch goes late and then running, and `state == failed` is false.

</details>

*Fix.* In InputCaptureTests compute the values once into a table used for both writing and checking, or use values exact in float such as channel + n / 8192.0f. In ProcessTests choose the [until] count from a short timed run so that the loop lasts a second or two on any build. Then remove continue-on-error from the step.

#### B178. If the engine crashes by itself after a driver's last question, the driver does not notice and reports ok

**Seen.** `tests/blackbox/common.py:747`

The black-box harness reads how the engine ended only when the engine was still running at the moment the driver asked it to leave. An engine that had already died, in a fade's tail, an Esc's teardown or a last autosave, has an exit code nobody looks at, on any system. Drivers that ask a further question after the crash do go red, so what is missed is the last stretch of a session. The mend of section 192 (BXG) covers only a death during the quit itself.

<details><summary>Reproduce</summary>

Write a driver that opens common.Server on a copy of tests/fixtures/bundles/pool, reads /godot/engine/tick once and records a passed check, then sends SIGSEGV to server.process.pid to stand for a crash, sleeps a few seconds and leaves the `with` block. The driver prints ok and exits 0, although server.process.returncode is -11.

</details>

*Fix.* In Server.stop(), when the process had already ended and the driver did not say it ended it on purpose, raise with its return code, on Windows too. The drivers that kill or expect the end of an engine (crash_during_write, device_serve, redundancy_failover, pair_link) say so with a flag.

#### B179. The pool's driver judges timing but is in neither timing list, so it runs beside other work and goes red on a loaded machine with nothing wrong in Go.dot

**Seen.** `tests/CMakeLists.txt:2571`, `tests/blackbox/pool.py:326`, `engine/cue/Runner.cpp:16096`

blackbox.pool requires each clip to follow the last by 0.8 to 2.5 seconds, and each press of the shuffled pool to play exactly the next clip drawn. On a loaded machine neither holds. A clip cut two presses before may not be ready again after the driver's one second, and the engine then plays another that is ready, which is what BQY decided. Run here on a very loaded machine, the unchanged driver went red three times of four. The driver is missing from the list of those that take turns, where sound-trigger, key-output and key-self were added for the same reason. This may explain its red on hosted Windows in CI run 51756334453, which the namespace draft records as still to be looked at, but that log was not read.

<details><summary>Reproduce</summary>

On a machine kept very busy (several builds at once, load well above the number of cores), run tests/blackbox/pool.py against a Debug or sanitizer build of wfg, several times. Red checks seen: "each press of the shuffled pool plays the next clip drawn", "the shuffled pool is heard in the order the log drew" and "a clip a press, each the next a second on". Alone on a quiet machine it should be green.

</details>

*Fix.* Add `pool` to WFG_REALTIME_DRIVERS. In pool.py, before each press, wait until the clip due next is armed again rather than for 50 ticks, and measure the gap against the times the log gives for the starts.

#### B180. No CI run tests the compiler and system the Linux download is built with

**Read.** `.github/workflows/release.yml:120`, `.github/workflows/ci.yml:163`

The Linux package is built on Ubuntu 24.04 on purpose, so that it runs on that system and later ones. The test suite runs on ubuntu-latest, which by ci.yml's own note has been 26.04, with a newer GCC and C++ library, since 2026-11-18. The release job runs no suite, so what people download has had only its version, its self-test and two shows validated under that compiler. The CI step that says it tests the build people are given does not do so on Linux. No fault caused by this is known; it matters the day one is particular to the older compiler or libraries.

<details><summary>Reproduce</summary>

Compare runs-on in the Linux job of ci.yml (ubuntu-latest) with the Linux job of release.yml (ubuntu-24.04), read the note on the image in ci.yml's rtsan job, and see in CMakePresets.json that the `package` preset sets WFG_BUILD_TESTS to OFF.

</details>

*Fix.* Run at least the Release build and its unit shards on ubuntu-24.04 in CI, as the release does, and leave the sanitizer job on the latest image. Or run the unit shards once in the release's Linux job before packaging.

#### B181. The build's advice to someone whose submodules are missing fetches only some of them, and the errors that follow name the wrong cause

**Seen.** `cmake/WfgGuards.cmake:81`

The message shown when the submodules are missing names two of the twelve, and the bootstrap script it also offers fetches four. The next configure then stops on Pure Data. CMake says a file cannot be opened, and Go.dot's own message tells the reader to rework the build for a new Pure Data. The pin check calls the empty folders 'at the wrong commit' and leaves out sokol, Syphon and Lua, so it says 'ok' while the configure still fails on Lua. The README's own instructions, `git submodule update --init` and then bootstrap, are right.

<details><summary>Reproduce</summary>

1. Clone without submodules and run `cmake -S . -B build/x`: the guard names JUCE and tracktion_engine, or bootstrap.
2. Fetch what bootstrap fetches (JUCE, tracktion_engine, spatcore, juce_simpleweb with its asio) and configure again: it stops with 'ThirdParty/pure-data/src/s_loader.c no longer holds ...'.
3. Run scripts/check-pins.py: five submodules are 'at the wrong commit'. Fetch them; the script says ok.
4. Configure again: 'Cannot find source file: ThirdParty/lua/lapi.c'.

</details>

*Fix.* Have the guard test one file of every submodule and say `git submodule update --init`. Run that same command in bootstrap.sh and bootstrap.ps1 before the juce_simpleweb line. In check-pins.py add sokol, Syphon and lua to check (a), and report an empty folder as not checked out.

#### B182. `wfg video-probe --report` says 'Written to' a file it could not write

**Seen.** `engine/video/VideoProbe.cpp:367`

The report file is opened and written without checking that either worked, then 'Written to' is printed and the exit code stays that of the probe. A tester who names a folder that does not exist, one that cannot be written to, or a full disk is told the report is there when it is missing or cut short. The report's text is still on the console, unless the window has been closed.

<details><summary>Reproduce</summary>

Run `wfg video-probe --report=/nonexistent/dir/r.txt` (WFG_CARD_FAKE=1 and WFG_CAMERA_FAKE=1 give it something to list). It prints 'Written to /nonexistent/dir/r.txt' and exits 0, and there is no file. `--report=/dev/full` does the same.

</details>

*Fix.* Close the file and test the stream before saying 'Written to'. If it failed, say the report could not be written and where, and return a non-zero exit code. Better still, open the file before a long --run starts.


---

## Not counted above

- **Known and still open.** Two faults found again are already in the namespace draft, but may deserve another
  look now that their cost is known.
  - Deleting the cue on standby when the next cue is switched off leaves GO, next and previous refused until
    somebody clicks a cue. The draft calls it "not blocking". The repair built for undo (A11) could serve here.
  - A sampler bank holding a clip whose file is missing tries to arm it 25 times a second for as long as the bank
    is armed (§31.1). Measured: about 0.4 GB of memory an hour for each missing clip, and about 60 MB of log an hour
    for four.
- **Not settled.** A QLab sound with moved output faders and no crosspoint stored is imported at full level, with a
  note that its routing was left as it was. Whether QLab ever writes such a file needs a real workspace.
- **Refuted**: one, about the list of outputs in a QLab import.

## What held up

- No allocation, lock or system call was found in the audio callback, the plugin lanes, the loopers, the
  takes, LTC or the meters, read line by line. The looper and take code also held under random presses at
  block sizes of 1 to 512.
- About 120,000 random document commands, in both locales: undo gave back the show as it was, redo did it
  again, and what was written read back the same. The exceptions are in the findings.
- Law 6: all 958 rows of the parameter table were checked. Every one has a panic value (`park`), and every default lies
  in its range. The last audit had left this unchecked.
- Esc runs footers and a double Esc skips them. Pause holds everything Go.dot starts. Claimed inputs are released
  on every path that was followed.
- The readers of HAP movies, fonts, QLab property lists, OSC, OSCQuery, MQTT, SLIP and MCU messages check their
  bounds. No fault was found there.
- LTC generation across midnight, at all six rates, forwards and backwards.
- `CLAUDE.md` against PRD §4, the submodule pins, the client boundary, the hidden-comment check and the unit
  shards all pass their own scripts. The page's 174 tests pass.

## The suite under sanitizers, for the first time

The unit suite and the drivers that start the real `wfg serve` were built with Clang 18 on Linux, Debug at `-O1`, C locale only,
and run once under AddressSanitizer with UBSan, and the unit suite again under ThreadSanitizer. A race planted on
purpose was caught first, so silence means something.

**No memory error was found in Go.dot's own code.** What was found:

- **One race in the product**, that of B2: the show's clock walks the list of clients while the server's thread changes it.
  B111 is another, found by reading; no test in the suite reaches it.
- **One fault in a test**: `tests/TrafficTapTests.cpp:173` keeps a view of a temporary that has gone, and the next two lines
  read it. Keep the text itself in a variable.
- **Harmless as used, worth tidying** if the sanitizers are ever to run in CI:
  - `isConnected`, `isConnecting` and `port` in juce_simpleweb's server are plain variables shared by two threads
    (`engine/oscquery/OscQueryServer.cpp:881`, `:910`);
  - `engine/video/VideoRegion.h:732` calls `memcpy` with a null pointer and a length of nought.
- **Not Go.dot's**: Tracktion's file cache fills in a file's details while another thread reads its sample rate, and
  Pure Data shares a few globals between patches (`canvas_dspstate`, `sched_counter`). JUCE's JSON reader, JPEG
  writer and JavaScript engine each have an overflow or a shift UBSan objects to.
- **The tests' own helpers** race in the mDNS, WebSocket client, pair link and serial cases.

| | Passed | Not passed |
|---|---|---|
| Unit shards, AddressSanitizer | 8 of 10 | `audio-3`, `video-host` |
| Unit shards, ThreadSanitizer | 9 of 10 | `audio-3` |
| Drivers, AddressSanitizer | 67 of 71 | `big-cue`, `mqtt`, `pool`, `timegroup` |

None of these points at the product:

- `audio-3`: two controls of the allocation counter count nothing (`tests/AudioTests.cpp:1909`, `:1945`), because the sanitizers
  put their own allocator in its place. The real-time check of law 2 is therefore not made in these builds.
- `video-host`: one movie seen late at `tests/VideoHostTests.cpp:4238`. It passed three times of three alone.
- `mqtt` and `pool` passed when run again alone.
- `timegroup` judges timing and is kept off the gate in CI for that reason. It was not run again.
- `big-cue` failed twice: the clock fell 6.2 s behind on a cue of 7500 messages, where the driver allows one. That limit
  is a release build's and this build is several times slower, so it says nothing either way. It is worth
  one run on an optimised build.

## What was not covered

- Nothing was run on Windows or macOS, or with real hardware.
- Lightly read or not read: about 2,500 lines of `client/model/Inspector.cpp`, the end of `client/model/Gestures.cpp`,
  the old OpenGL output window, the Direct3D and Metal output of the shaders, spatcore, and the vendored libraries
  except where Go.dot calls them.
- No preset was checked against its maker's own documentation.
- The iPad's Safari and Android were not tried: the page was driven in Chromium only.
- What a tick costs in a very large show was not measured on an optimised build.
- The Android remote is another repository and was not read.

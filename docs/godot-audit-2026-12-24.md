# Code audit, 2026-12-24

Audited at commit `483ba546` (v0.2.10 plus three commits). Nothing in the product was changed.

**In short.** The foundations are sound: file replacement on save, the audio thread, the
snapshot-based tree and the stop paths all held up. What was found clusters in four places:

- values accepted at the door that something downstream cannot stand (A9, A38);
- slow work that has crept onto the tick thread (A10, A38, A7, A45);
- copies of one thing that share, or fail to share, a fate (AG6, A60);
- newer features not reached by a rule older ones obey, pictures above all (AG1, AG2, AG4).

| | High | Medium | Low |
|---|---|---|---|
| Described here | 6 | 38 | 34 |
| Security findings, held back | 0 | 3 | 7 |

Three more were behaviour already decided in the namespace draft; they are at the end.

**The details of the security findings are not in this file**, because the repository is public
and they are not fixed. They were handed to the author separately. They are ranked for a closed
show network, where most hardly matter. Two are still worth an early fix, because they do not
depend on a hostile machine on that network, or cost the whole process.

## How to read it

Each finding was made by one reviewer and then handed to another whose job was to refute it.

- **Seen**: reproduced, on Linux, against a Debug build or a small program linked to the real code.
- **Read**: traced through the code only. Treat the cause as likely and the fix as unproven.
- **Logs**: worked out from CI logs.

Line numbers are those of `483ba546`. Paths under `engine/` and `client/` are in `src/wfg/`.
Identifiers (A38, AG6) are only labels; gaps in the numbers mean nothing.

Windows, macOS, real audio interfaces, capture cards, MIDI hardware and a real JACK server were
**not** available. Findings about them are marked Read, or say what stood in for the hardware.

## What to do first

1. **A9**: ADD DEVICE then Save, before typing a port, makes a show that does not reopen.
2. **A38**: a device host typed as a name can stop GO for ten seconds.
3. **AG6**: trimming a pasted copy of a cut sound silences the original.
4. **A49**: holding Space for just over half a second fires a second cue.
5. **A28**: a script error can end the whole process.
6. **AG1**: overlapping picture fades fight, and the older one wins.
7. **A59**: the real-time safety gate in CI has checked nothing since 2026-10-19. A few lines of
   YAML, and the first honest run may be red.
8. The first two security findings, in the separate file. Both fixes are small.

---

## High

### A9. Accepted edits are saved into a show that then refuses to open
**Seen.** `engine/document/CanonicalXml.cpp:650`, `engine/document/ShowDocument.cpp:2062` and `:6161`, `client/ui/ShowSettingsWindow.cpp:3228`

Loading refuses anything `validate()` refuses, but the write doors accept some of it, and neither
save nor autosave runs the check. The autosave copy is refused for the same reason. Namespace
draft line 5133 states the rule this breaks: "The door refuses what validate() refuses".

*Reproduce* (then stop, and run `wfg validate <show>`):
- press ADD DEVICE and save before typing a port. By command: `/godot/cmd/mount/create "/desk" ""`,
  `document/save`. Answer: `<Mount> must carry "port"`;
- set an OSC cue's `wait` to `verified` on a device that declares no readback;
- set a trigger's address to `/godot/cmd/go`;
- put a trigger at `/desk/go`, then make a device at `/desk`;
- `bus.width` a stereo route's bus to 3.

*Fix.* Give a new device a port when it is made, or load one without as broken. Have each door ask
the same judge as `validate()`, including for edits that break *another* object. As a net, run
`validate()` on the snapshot at save and say so loudly. A test that every accepted command
round-trips through `CanonicalXml::read` would hold it.

### A38. A device host typed as a name can stop the tick thread for the whole DNS timeout
**Seen.** 10.03 s with no tick, against 0.03 s normally. `engine/tree/TreeCommands.cpp:366`, `client/ui/ShowSettingsWindow.cpp:4219`, `engine/tree/MountSender.cpp:293`, `engine/osc/UdpEndpoint.cpp:174`

The schema says a UDP device's host must be a literal address, for exactly this reason. Only
device discovery checks it. The Address cell, `node.set` and a show file all accept a name, and
the send then resolves it on the tick thread.

*Reproduce.* Point the machine's DNS at an address that never answers. Type `desk.example` in a
UDP device's Address cell, GO an OSC cue aimed at it, then press GO or Esc on anything.

*Fix.* Refuse a non-literal host for `udp` in the loader, the update path and the cell
(`isIpv4Address` exists). Also make `UdpEndpoint::send` refuse what `inet_pton` does not take, so
that no path, `RawSender` included, can resolve on the tick thread.

### AG6. Editing or deleting one copy of a cut sound silences its other copies
**Seen.** `engine/audio/EditRenderer.cpp:406`, `:431`, `:456`, `engine/Console.cpp:10393`

Rendered cuts are named by source and edit, so identical cues share one file in `media/.edits`.
When one cue's edit changes, the old file is discarded unless a live run, picture or monitor tile
names it. Nobody asks whether another *cue* needs it. Movies take the same path.

*Reproduce.* Cut a sound, copy and paste the cue, trim the copy, wait a few seconds, GO the
original: the run fails `media-missing`, while `/godot/engine/editRender` still says `done 100`
for both. Editing the original's cuts or reopening the show renders it again.

*Fix.* Keep a stale file that any entry of `renderer.snapshot()` names. And let `offer()` treat
`done` as done only while the file exists.

### A49. A held Space fires cue after cue
**Seen** at the engine: three GOs in 1.1 s at the default 0.5 s debounce. `client/ui/TransportComponent.cpp:994`, `client/ui/CueListComponent.cpp:3033`, `engine/cue/Runner.cpp:10283`, `clients/console/gestures/keys.js:378`

Space has no key-repeat latch; the comment beside F9's latch says so. The debounce counts from the
last GO that *fired*, so a repeat gets through each time it expires. The web page has the same gap.

*Reproduce.* Hold Space for a second on a list of memos.

*Fix.* Latch Space once per key-down in all three places, as F8 and F9 are.

**For you to decide:** Esc has no latch either, but §162.2 rules that a held Esc is the immediate
stop. Only the threshold is open: BPC speaks of a hold through the 750 ms window, while the
keyboard stops at the operating system's first repeat, which can come sooner.

### A28. A script error can end the whole process
**Seen**, exit by SIGABRT within 0.1 s. `engine/process/LuaLanguage.cpp:281`, `:309`, `:326`, `:402`, `ThirdParty/lua/ldo.c:129`

Some Lua calls that can raise are made outside any `lua_pcall`: building each tick's inputs, and
turning an error value into text. An error there has nothing to catch it, so Lua calls `abort()`.
Scripts run inside the engine, so the show goes with them. AMX says a script past 64 MB fails by itself.

*Reproduce.* A Lua script cue whose source is
`error(setmetatable({}, {__tostring=function() return nil end}))`; fire it. The memory form is a
script that logs all it hears:
`local log={} godot.hearAll(function(a,v) log[#log+1]={address=a,value=v,text=a.." "..tostring(v)} end)`.
In a stand-alone harness that aborted after minutes at busy rates. Two such scripts under a real
`wfg serve` had not after 50 s.

*Fix.* Build the inputs and make the call inside one `lua_pcall`. Read plain strings directly in
`said()` and convert anything else inside its own `pcall`. As a last resort set `lua_atpanic`.

### AG1. Two fades on one picture both keep writing
**Seen** with the test rig. `engine/cue/Runner.cpp:23428`, `:23833`, `:23900`

A picture fade never takes over from an earlier one, as sound, speed and value fades do
(`resolveTakeover`). When the newer fade ends, the picture snaps back to the older one, which can
then remove it.

*Reproduce.* Picture up; fire a 10 s fade-out with stop when done; a few seconds later fire a 1 s
fade to 100 %. It reaches 100 %, jumps back down and goes. As a test: `VideoRig`, a 4 s
`opacity:0 stopWhenDone` fade, 50 ticks, then a 0.5 s `opacity:100` fade.

*Fix.* In `fireVideoFade`, take the properties the new fade names away from earlier fades on that
run, and carry a pending stop by the rule sounds use.

---

## Medium

### GO, stops and Doh!

**A5. A full event queue drops its oldest entry, even a GO or a stop, and says nothing.**
*Seen.* `engine/command/EventQueue.cpp:33`, `engine/command/EventQueue.h:39`. Drop-oldest is deliberate and tested,
but its reasoning covers only a GO pressed *after* the flood. With one UDP sender flooding, 3 or 4
of 60 fired cues never arrived. The header promises the loss shows in `errorCount`;
`droppedCount()` has no caller. It takes more than 4096 events between two ticks, so a real flood
or a stalled tick. *Fix:* give go, stopAll, killAll and Doh! a lane that is never evicted, and
report the count.

**A11. Undoing the creation of the cue in standby leaves GO dead.** *Seen.*
`engine/document/ShowDocument.cpp:1810`. `remove()` repairs the standby; `undo()` and `redo()` do
not. *Reproduce:* make a cue, stand by on it, undo, press GO: accepted, nothing fires, on every
press. *Fix:* repair after undo, redo and agent undo; and have GO refuse a standby that names no cue.

**A10. Revert or Recover during a Save As with sounds stops GO until the copy ends.** *Seen:* GO
waited 3.0 s behind a 3 GB copy. `engine/document/DocumentWriter.cpp:589`, `engine/document/Bundle.cpp:1418`, `:1914`.
Media is copied in the same queue as saves, and revert drains that queue on the tick thread. The
draft (line 5966) allowed the wait when the queue held only small writes. A locked show is safe.
Saves and autosaves also wait behind the copy, every time. *Fix:* copy media on a thread of its own.

**A60. An EQ, dynamics, mixdown or insert edit made while a cue is arming can be lost.** *Seen* with
the EQ, 1 pass in 18. `engine/cue/Runner.cpp:28350`, `:28411`, `:5236`, `engine/cue/RunCommands.cpp:58`.
The arm is a snapshot; an edit that lands before it is applied is overwritten, and nothing resends
it. The cue row shows the new value and the sound has the old. The same race was mended for the
level only. This probably explains the Windows `phase9a-fx` red. *Fix:* when `audio.armed` arrives,
mark those as owed beside `levelOwed`.

**A68. A value prepared for the next scene can be overwritten by the current GO.** *Seen:* 12 of 120
parallel runs of an existing test. `engine/cue/Runner.cpp:18882`, `:18896`. If the desk answers the
pre-send's reading quickly, scene two's value goes out *before* scene one's own write to the same
address, and is never sent again. *Reproduce:*
```
seq 1 120 | xargs -P 8 -I{} build/ci-linux/tests/Debug/wfg_tests \
  -tc='go.doh: a value the next scene pre-sent after the GO goes back*' \
  -sc='the next scene inside*' | grep -E 'FATAL|1 passed' | sort | uniq -c
```
*Fix:* hold a pre-send while a run of the current GO still has to write that address, or compare
and resend on entering the scene.

**A4. A group left looping slows the tick as its history grows.** *Seen.* `engine/cue/Runner.cpp:20991`,
`engine/cue/GroupJob.h:168`. Each tick searches every member the group has ever run, once for each.
A Release tick is full at roughly 3500 members, by a stand-in measurement. A preshow of songs never
gets there; an all-day installation or a fast loop of OSC cues does. *Reproduce:* a `timeline`
group, `loops=0`, four memos; watch `/godot/engine/tick` fall behind 50 a second. *Fix:* a set of
taken identifiers, visiting only new children.

**AG2. Doh! does not bring back a picture the GO stopped, and does not say so.** *Seen.*
`engine/cue/Runner.cpp:14548`, `:23908`. PRD §3.32 asks for both. *Reproduce:* picture up, GO a stop
or a fade-and-stop aimed at it, Doh!: the picture stays gone and the report is empty. *Fix:* seat
the picture again; until then add a "not put back" line.

**AG3. Doh! does not undo the stop of a fade that moves only sends, EQ or plugin values.** *Seen.*
`engine/cue/Runner.cpp:8586`, `:8680`. Its two sibling functions call `noteGoStop`; `beginMoveFades`
does not. *Reproduce:* a fade with its level off, `eqB2Gain:-12`, stop when done; GO, then Doh!:
the sound still stops.

**A44. A rate binding runs to the end of its range if its controller goes silent while pushed.**
*Seen* with OSC: a level climbed from -40 to +12 dB. `engine/binding/BindingBridge.cpp:463`. A still
joystick sends nothing, so holding is right; a lost controller is not handled. *Fix:* let go when
the MIDI input is lost, and offer a silence timeout for OSC.

### Audio

**A1. On JACK, a buffer made smaller mid-show freezes the clock, GO, Esc and double Esc.** *Seen*
with a stand-in JACK library. `engine/audio/DeviceLayer.cpp:320`, `engine/Console.cpp:10984`. A
callback of another size is silenced and not counted, but still looks alive, so no outage is
declared and status stays `running`. Larger buffers do not freeze it, because JUCE splits them.
Linux with JACK only. *Reproduce:* open at 256 frames, start a cue, `jack_bufsize 128`, press GO.
*Fix:* treat it as an outage, so the existing recovery rebuilds at the new size. Test with fewer
frames, not more.

**A2. One infinite sample silences an EQ until it is reset.** *Seen* in the EQ alone: 100 s of clean
sound later it still gave NaN. `engine/audio/CueEq.cpp:243`. Tracktion's guard replaces NaN, not Inf. On an
aux that means silence until the EQ is toggled or a double Esc. *Fix:* test the filter state once
a block and clear it if not finite; scrub what a plugin lane returns.

**AG10. Where Linux grants real-time through RealtimeKit, small buffers should get the plugin host
killed.** *Read.* `engine/plugin/PluginHostChild.cpp:365`, `:377`, `engine/app/RealtimeRights.cpp:84`.
At 32 samples at 48 kHz or 64 at 96 kHz the worker never sleeps, and passes the 200 ms limit
RealtimeKit imposes. Users in the `audio` or `pipewire` group are not affected. *Fix:* one short
sleep every 50 ms.

### Main and backup

**AG7. A GO given on the backup as the link drops is played by the main when the link returns.**
*Seen,* 8 s late. `engine/pair/PeerLink.cpp:674`, `:1810`. The relay waits in the TCP queue and
carries no age. AGJ says such a GO is dropped. *Fix:* put an age in the relay and refuse old ones;
close a path that has gone silent.

**AG8. With two network paths, losing the first holds every command given on the backup.** *Seen.*
`engine/pair/PeerLink.cpp:1752`. Commands go down the first *open* path even when it is dead, while the
second keeps the link reading as up. No alarm. High for anyone who runs the show from the backup.
*Reproduce:* two servers, `--peer="addr1 addr2"`, block the first path without closing it, GO on the
backup. *Fix:* use the path heard from most recently.

**AG4. A backup seated mid-show shows pictures as written, not where fades left them, and says
nothing.** *Seen* for pictures; read for aux levels. `engine/cue/RunnerSeat.cpp:285`, `:806`.
*Reproduce:* fade a backdrop out on the main, press Realign on the backup. *Fix:* carry picture
and aux values in `pair::Position`; until then, a seat note.

### Video

**A29. One slow movie file freezes every movie playing.** *Seen:* a 4 s probe held a HAP picture
for 4.2 s. `engine/video/VideoRenderChild.cpp:575`, `:636`, `:760`. One thread opens, probes and reads them all.
With a healthy local file the hold was 0.19 s. *Fix:* give previews and opening a thread of their own.

**A32. Reading a long movie's index is quadratic.** *Seen:* 1.3 s for 20 minutes, 12 s for an hour
(60 fps, with sound). `engine/video/Movie.cpp:261`. It delays opening the show, and through A29 can freeze
playback. *Fix:* the runs are in order, so carry the run index along with the chunk loop.

**A33. Cancelling a conversion during its sound step does not cancel it.** *Seen.*
`engine/video/Conversion.cpp:249`, `:359`, `engine/Console.cpp:6363`. It runs to the end, reports `done`, and the
show is switched to the converted file. Quitting waits too, for ever if FFmpeg stalls. *Fix:* poll
the flag and kill the child, as `takeSound` already does.

**A34. A renderer that keeps crashing is restarted every half second for ever.** *Seen,* eight
times. `engine/video/VideoHost.cpp:246`. The first heartbeat resets the count, so the growing delay
promised in the comment never comes. *Fix:* reset only after some 30 s up.

**A30. On Windows a reset graphics device is never noticed.** *Read.*
`engine/video/render/Projector_d3d11.cpp:187`, `:223`. The projectors stay dark while the renderer says it is
running. *Reproduce:* with an output up, `dxcap -forcetdr` from an administrator prompt. *Fix:*
check the result of `Present`, and on a lost device leave the process so the host restarts it.

**AG11. A capture card that disappears is never reopened.** *Read.*
`engine/video/render/Receiver_device.cpp:191`, `engine/video/render/Card_decklink.cpp:847`, `:906`. A DeckLink's last picture would
stay up as if live. *Reproduce:* unplug a USB or Thunderbolt box, then plug it back.

### Devices and files

**A40. A MIDI interface unplugged and plugged back is dead but shown as bound.** *Read.*
`engine/midi/PortBinder.cpp:263`, `engine/midi/MidiInputs.cpp:145`. Rescan skips it, because its device is in the
list. A rescan *while it is out*, then another, works round it. *Fix:* listen for the disconnection
and mark the port closed.

**AG12. An MQTT message over 64 KB can leave a device deaf for about 30 s.** *Seen* in some runs,
not all: 0, 73, 225 and 225 of 225 messages heard. `engine/serial/SerialTable.cpp:215`, `:245`. A
retained one repeats this at each connection. *Fix:* the length is known, so skip exactly that much.

**A13. Imported sounds whose names differ only in case become one file on Windows and macOS.**
*Read.* `engine/import/ImportCommon.cpp:284`, `:304`. *Reproduce:* import a Live set using `A/Kick.wav`
and `B/kick.wav`. *Fix:* key `namesUsed` on the folded name, and compare contents, not just size.

### The window

**A48. A standing notice hides later errors, "write failed" among them.** *Seen.*
`client/ui/TransportComponent.cpp:560`, `:626`. *Reproduce:* copy a cue, then press Space twice
quickly: the refusal does not appear. The unsaved mark does stay. *Fix:* let a newer error replace
any notice.

**A50. The movie conversion question can open by itself mid-show and take Space and Esc.** *Read.*
`client/ui/Client.cpp:5239`, `:5610`. It appears when an FFmpeg download or a probe ends. GO from a
surface or the network still works. *Reproduce:* on a machine without FFmpeg, import two non-HAP
movies, choose Download, lock and run the show. *Fix:* hold the question while the show is locked
or running.

**A51. New performance, made from a performance, copies its media on the message thread.** *Read.*
`client/ui/Client.cpp:6579`. The window freezes until the copy ends. Probably instant on a Mac's
own disk. *Fix:* use the worker Save As uses.

**A52. Notes being typed can land on another cue, or be lost.** *Seen.*
`client/ui/InspectorComponent.cpp:1257`, `:1911`. They commit only when the box loses focus; if the
pick moves without that, the text goes to the new cue. An ordinary click on a row is safe; a cue
made from the native Mac menu is not. A save while typing misses them. *Fix:* commit to the old
address before the address changes, before a rebuild and before a save.

**A53. Copying the same cue twice leaves the system clipboard as it was.** *Seen* at the engine.
`client/ui/Client.cpp:2441`. *Reproduce:* copy a cue, copy text elsewhere, copy the same cue, paste:
"the clipboard holds no cues". *Fix:* key the mirror on a copy counter.

**A55. "Copy of the show written" is said before anything is written.** *Seen* at the engine.
`client/ui/Client.cpp:6811`. *Reproduce:* Save As without sounds, to a read-only folder.
*Fix:* set `copyingTheShow` in both cases.

**A56. A clip held by a computer key plays on if the window loses focus.** *Seen.*
`client/ui/Shell.cpp:341`. *Reproduce:* a sampler member with release `hold`; hold its key,
Alt+Tab, let go. *Fix:* release every held key in `focusLost`, by force: the key still reads as down.

**A57. Space, F8 and F9 do nothing while a secondary window has the focus.** *Read.*
`client/ui/ShowSettingsWindow.cpp:11943`, `client/ui/VideoMonitorWindow.cpp:260`, `client/ui/SurfacePanelComponent.cpp:1500`.
ASQ says Space and Esc are "GO and PANIC in every window"; only Esc is.

### The web console

**A72. The time left on a playing sound never shows.** *Seen.* `clients/console/views/gogo.js:191`.
`range` is -1 when there are none, which the page reads as having some. *Fix:* test `>= 0`, as line 482 does.

**A74. F9 does nothing, though it is reserved for Doh!.** *Seen.* `clients/console/gestures/keys.js:253`.
The on-screen button works.

### CI and releases

**A59. The real-time safety gate reads the wrong log.** *Seen.* `.github/workflows/ci.yml:703-729`.
The `rtsan.control` step runs `ctest` in the same tree, which overwrites `LastTest.log`, and the gate
then greps that. The last 20 uploaded logs are about 420 bytes each. Allocation is still checked
elsewhere; locks and system calls are not. *Fix:* copy the log straight after the full run, grep
the copy, and fail if it holds too few tests.

**A61. Releases are published without waiting for CI.** *Logs.* `.github/workflows/release.yml:41`, `:491`. v0.2.10
went out 2 minutes before its Linux job failed and 24 before its Windows job did. Those reds were
mostly timing, but v0.2.7's included a strict-build failure. *Fix:* first take the timing drivers
off the gating path, or the gate will always be overridden. Then require the commit's CI.

**A66. The suite never runs on an optimised build in CI.** *Read.* `CMakePresets.json:232`,
`.github/workflows/ci.yml:290`, `.github/workflows/release.yml:127`. Releases are optimised, and the Linux one is built with an
older toolchain than CI tests. *Fix:* run the C-locale unit shards on the Release tree CI already builds.

**A67. The action given the Apple signing certificate is pinned by a movable tag.** *Read.*
`.github/workflows/release.yml:341`. Hardening, not an open hole. *Fix:* pin it to a full commit SHA.

---

## The CI failures: what is noise

You said many reds are starved runners. The logs agree for most. Seven of the latest finished runs
on `main`:

| Entry | Verdict |
|---|---|
| `blackbox.later`, all platforms | **Noise.** It judges late blocks on a shared runner, against the rule of 2026-09-28, and sends GO before both sounds are armed (A62) |
| `pair-seat`, Windows | **Noise exposing a known limit.** The slow arm is the runner's; the backup staying late until Realign is recorded |
| `pair-sample`, `pair-follow`, Windows | **Noise,** probably. `pair-sample` does not record which machine was late (A65) |
| `sound-trigger`, Windows | **Probably noise.** The new session log answers your question of the 23rd in part: the wait is between `run.spawn` and `audio.armed`, 0.4 to 0.9 s. That step also opens the file, so the disk is not ruled out (A64) |
| `phase9a-fx`, Windows | **Probably real:** A60 |
| `unit.fr_FR.editor-helper` (`tests/VerifiedCueTests.cpp:3770`) | **Real:** A68 |
| `phase9a-fx`, Linux `fr_FR` | Not settled: one `fx.create` sent by UDP never arrived |
| `unit.C.video-host` (`tests/AuthoringTests.cpp:699`) | Not settled; most likely noise. One 4 s wait for a UDP answer |
| "Install build deps", Linux | **Not ours:** Microsoft's package server answered 403 (A69) |

---

## Low

### Engine
- **A3** *Read.* The beat clock's lock-free writers miss a release fence; a wrong tempo is possible on ARM. `BlockStamp.h` has the right form. `engine/audio/AudioHost.cpp:3547`, `engine/plugin/ProxyLane.cpp:521`
- **A7** *Seen.* Arming checks the file on disk on the tick thread. With 1 s per check, the tick stood 3 s. `engine/cue/Runner.cpp:6556`, `:22842`, `engine/cue/RunnerSeat.cpp:1063`
- **A45** *Seen.* Making or refreshing a device from a preset does file work on the tick thread. `engine/tree/PresetCommands.cpp:35`
- **A19** *Seen.* Turning the MQTT broker off, or changing its port or login, holds the tick for about 0.2 s. `engine/mqtt/Broker.cpp:635`
- **A8** *Seen,* 6 of 6. Esc in the same tick as a start cue's GO does not stop its target. `engine/cue/Runner.cpp:22492`. Clear `startsToFire` and `jumpsToMake` on a graceful Esc.
- **AG5** *Seen.* In a Gapless or Crossfade sequence, a movie holding its last frame does not hold the sequence, and its run keeps the scene from ending. `engine/cue/Runner.cpp:25392`
- **A14** *Read.* A `pair.adoptShow` that fails half-way leaves the other show on disk while this one reads as saved. The old show is whole in the set-aside folder, which the error does not name. `engine/document/Bundle.cpp:1451`
- **A15** *Read.* On macOS a save uses plain `fsync`, which does not empty the drive's cache, and the recovery copy is deleted at once. Use `F_FULLFSYNC`. `engine/document/Bundle.cpp:472`
- **A16** *Seen.* Save As replaces another show already in the folder and keeps no copy. The dialog does ask for an empty folder. `engine/document/Bundle.cpp:2003`
- **A42** *Seen.* After one write error the session log records nothing more, silently. `engine/log/EventLog.cpp:249`

### Devices and helpers
- **A39** *Read.* Two MIDI inputs of the same name can be routed as one. The settings window normally refuses this. `engine/midi/MidiInputs.cpp:154`
- **A43** *Read.* On macOS the SpaceMouse and Stream Deck threads can mix up each other's device lists. `engine/surface/SpaceMouse.cpp:144`, `engine/surface/StreamDeck.cpp:203`
- **A46** *Read.* Quitting while Windows' permission prompt for the MIDI service is open waits for it. `engine/Console.cpp:6499`
- **A47** *Seen* with stub devices. A picture queued for a Stream Deck just unplugged makes its thread spin on one core. `engine/surface/StreamDeck.cpp:638`
- **A31** *Seen.* A renderer killed in the middle of a write leaves that readout unreadable. The odds are about 1 in 1300 per crash. `engine/video/VideoRegion.h:751`
- **A36** *Read.* FFmpeg's old copy is deleted before the new one is in place. That it has no checksum is recorded (WN). `engine/video/FfmpegInstall.cpp:294`
- **A26** *Read.* The Pure Data download has a fixed version, so it could have a checksum, and has none. `engine/process/PatchEditor.cpp:122`
- **A37** *Seen* on Linux. Helpers inherit the engine's sockets, so a hung one can hold the port after a crash. `ChildLaunch.h` says otherwise. `engine/plugin/ChildLaunch.cpp:144`

### Window and console
- **A54** *Read.* The File menu tests each recent folder on the message thread; a dead network share stalls it. `client/ui/Client.cpp:1569`
- **A58** *Read.* The Network tab's "where the device is" menu edits by row number, so it can hit another device if the table changed meanwhile. `client/ui/ShowSettingsWindow.cpp:3985`
- **A73** *Seen.* The page's kind table still says `stop` for transport cues, lacks mic, timecode and radio, and words a Stream Deck trigger as MIDI. `clients/console/views/inspector.js:148`, `:643`, `:985`
- **A75** *Seen* at the engine. Ctrl/Cmd+Shift+V is a menu shortcut but can be bound to a cue, which then never fires in the window. `engine/cue/KeyChord.cpp:90`, `clients/console/model/chords.js:30`
- **A76** *Seen* in part. The page shows no time for movies or timecode, cannot seek timecode, and offers no sends to auxes. `clients/console/views/gogo.js:181`, `clients/console/views/inspector.js:1187`
- **A81** *Read.* The key table meant for both clients is read by the page only; A74 and A75 come from that. One test comparing the lists would hold them. `clients/console/gestures/table.js:21`

### Tests, CI and documents
- **A62** *Logs.* `later.py` needs a CI branch, and should wait for both arms before GO. `tests/blackbox/later.py:118`, `:233`
- **A64** *Logs.* `sound-trigger` is in neither timing list. `tests/CMakeLists.txt:2555`, `:2587`
- **A65** *Logs.* `pair-sample` should log both servers. `tests/blackbox/pair_sample.py:65`
- **A69** *Logs.* Drop Microsoft's unused package source before `apt-get update`. `scripts/install-linux-deps.sh:77`
- **A70** *Read.* `THIRD_PARTY_NOTICES.md`, shipped in every download, names old commits for JUCE, Tracktion and spatcore, and a patch that is gone. `THIRD_PARTY_NOTICES.md:20`, `:48`, `:77`, `:359`
- **A79** *Seen.* The README's spatcore pin is wrong, and `check-pins.py` reads neither document. `README.md:832`
- **A71** *Read.* CI fuzzing repeats one seed, has no MQTT or HTTP target, and the suite never runs under ASan or TSan. `tests/fuzz/CMakeLists.txt:143`
- **A77** *Seen.* Command registration is written out in four verbs; `wfg tree` already lacks six commands. `engine/Console.cpp:455`, `:788`, `:1541`, `:5189`
- **A78** *Read.* `runServe` is one function of about 7,400 lines whose teardown depends on declaration order. `engine/Console.cpp:4067`
- **A80** *Read.* Stale lines: "0.2.0 will bring an MCP server", no mDNS (`README.md:46`, `:490`), the patch and vendored-folder counts (`:890`, `:983`), the verb table (`:507`), and "early release (0.1)" in `docs/Go.dot_TryItOut_English.md:24`

---

## Already decided, not faults

- GO on a sound still fading under Esc is accepted and starts nothing (§21.5). It still might be
  worth a word on screen, since the standby moves on.
- A backup's sound whose file opens slowly twice running stays late until Realign.
- A show's Pd patch can write files and open sockets (ACP).

## What held up

- No allocation, lock or log call was found in Go.dot's own audio-thread code that was read.
- Saves replace files safely, and recovery is offered, never adopted silently.
- Footers run once on the Esc path. No fault was found in that logic.
- The parsers for OSC, JSON and MQTT framing check their bounds.
- The generated files, `CLAUDE.md` against PRD §4, and the submodule pins all pass their own checks.
- Law 6: no fault found. Every parameter rests at `park` by decision (§73). The table's panic
  column was not checked row by row.

## The suite, as run here

Debug build, Linux, 4 cores, four entries at once: 240 of 254 passed.

- Eight `fr_FR` entries failed because the locale was not installed when they started. They pass with it.
- Five failed under load and pass alone: `redundancy-failover.C` (8 of 8 alone, both locales),
  `later.C`, `key-output` in both locales and `key-self.C`. Nothing in them points at the product.
  `key-output` and `key-self` read silence where a sound should be; neither is in the timing lists of
  `tests/CMakeLists.txt`, so expect them to flake on CI too.
- In `redundancy_failover.py` one lost GO seems to fail five more checks: by the code, a backup that
  has run nothing follows its main again, as AFR says. Checking first that the backup's cue ran would show the
  true cause.
- `video.gpu.C` fails here every time, on one check: 16.9 frames a second against 20, on a software
  renderer. On CI's Linux job it passes in 0.02 s, so it probably draws nothing there.


## What was not covered

About 330,000 lines were not all read. Least covered: Metal and OpenGL projectors, most of the
panels in `client/ui` (EQ, dynamics, sends, fades, picture, warp), the QLab and Ableton walkers,
the MCU and Stream Deck codecs, the Windows installer, the Pd and Lua files themselves, and the
insides of the vendored libraries. Laws 8 and 11 were sampled, not checked command by command.

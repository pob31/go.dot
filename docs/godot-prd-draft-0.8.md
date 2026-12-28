# Go.dot — Product Requirements Document

**Draft 0.8** — **the §6.1 spikes have been run.** All seven, with one report each
in `docs/spikes/`. **All seven pass.** §9.2's rule — the polyphony model
stands unless #2 or #4 fails — is satisfied: **the model stands**, and §3.25's
"fixed graph, dynamic content" is now measured rather than assumed.

Amendments carry an *Amended in 0.8* marker naming the report they come from, so
any changed claim can be traced to the measurement that changed it. Item #2's
premise turned out to be false in Go.dot's favour; the stereo ceiling recorded
during the spikes was removed by a Tracktion update before this draft was
written, and no amendment for it survives.

Draft 0.7 was: audio engine decided: Tracktion Engine (§3.25). Go.dot owns time;
TE is a sample-accurate polyphonic player with a plugin graph. Spikes in §6.1
rewritten as validation of that model; the `OSCClip` fork and MidiClip smuggling
are removed.
Binary/package name: `wfg`. Repo: `github.com/pob31/go.dot` (private until
alpha). Licence: **GPL-3.0** (`LICENSE` in place).
Engine: Tracktion Engine **develop (3.5.0)** with **JUCE 8.0.13**, both pinned as
submodules. Status: the devplan carries it; at 2026-09-10 Phases 0–4 are
complete and Phase 5 is in progress.

**Reading convention:** *(proposed)* marks a design I put forward that has not
been explicitly confirmed. Everything unmarked traces to a stated decision.

---

## 1. What this is

A cross-platform show control application for theatre, dance and live music:
a cue list that carries audio and video, holds live parameter bindings during
a show, and acts as the conductor for a family of specialised processors
(WFS-DIY, XOA/Tight-WFS, S21-HiJack) that it commands but does not contain.

Three ancestors, one synthesis:

- **QLab** — cue list, fades, chaining, operator ergonomics. Taken as the spine.
- **Ableton Live** — hands on parameters while material runs. Taken as the
  binding layer, not as clip launching.
- **Chataigne** — computation on protocol streams, state machines. Taken as the
  control-rate dataflow graph.

### Why not an existing tool

| Tool | Why not |
|---|---|
| QLab | macOS only; cannot compute on an OSC/MIDI stream; network cues are fire-and-forget, so non-linear rehearsal cannot reconstruct state; scripting surface (AppleScript) diverges from its OSC surface; no fader-start |
| Ableton Live | song-shaped, not show-shaped; automation evaluated at audio rate and overloads with many curves; OSC is bolted on |
| ossia score | timeline-first paradigm; excellent, but not a cue list, and the operator model is wrong for a booth |
| Chataigne | a brain, not a host; no cue formalism, no media |

### Non-goals (v1)

- Not a DAW. No multitrack arrangement, no composition. A sound may be cut into
  sections, reordered, crossfaded, trimmed and bounced inside its cue (§3.24,
  *at the author's direction, 2026-10-10*).
- Not a lighting console.
- Not a spatial renderer. That is WFS-DIY / XOA, addressed over the network.
- No mobile authoring. Tablet is an operating and adjustment surface.

---

## 2. Users and context

**Primary user:** freelance sound engineer/designer running theatre and dance,
often responsible for both sound *and* video, frequently mixing from the house
rather than a closed booth.

**Secondary users:** stage manager (reads cue numbers over comms, never touches
the app), sound designer sitting in the house during tech, researchers running
experiment protocols.

### Booth constraints — design drivers, not preferences

- **Table footprint ≤ 1.5 m.** Two metres of desk in the house costs 8–12 seats
  over 2–3 rows. One screen + one tablet + one control surface is the budget.
- **Minimal emitted light.** Dark UI is mandatory, not a theme option.
- **Operator listens in the house**, not through booth monitors. Legible and
  operable at low brightness, at arm's length, in the dark.
- **No Alt-Tab, no second app.** The direct reason video is built in.

---

## 3. Architecture

### 3.1 State vs content — the load-bearing wall

Cues and media live **in** Go.dot. Audio and video *data* flowing through
external processors stays outside: those processors have state, not content.
S21-HiJack, WFS-DIY and XOA remain standalone applications, possibly on other
machines, addressed over the network.

### 3.2 Headless engine, clients as equals

The engine owns the document, transport and I/O, and exposes everything over
**OSCQuery**. Desktop UI, tablet, surface bridge, MCP and external scripts are
all clients of the same surface.

**Law:** nothing the UI can do that the API cannot. The UI is built as a client.
Every gesture-reachable action also exists as a **named command**, so it can be
bound to a button, called over OSC, or found in a menu. Modifiers and gestures
are an accelerator layer over a complete command set, never the only route.

### 3.3 Parameter tree

One addressable tree. Foreign namespaces are **mounted**, each carrying its own
transport, rate cap and anticipatability annotations:

```
/godot/…            engine, cues, transport, standby
/wfs/…              WFS-DIY instance
/xoa/…
/s21/…              S21-HiJack sidecar
/ext/console/…      arbitrary user-added device via daemon
```

A user's "extra strips for my own use" are ordinary bindings, not an escape
hatch; everything routes through Go.dot and therefore appears in the running
view. Direct surface→device paths are faster and invisible; invisible is what
this application exists to abolish.

Each node declares:

- **kind**: settable state | event (one-shot, has no value at time *T*)
- **rate cap** for outbound dispatch
- **anticipatable**: may be pre-sent before GO (imperceptible *and* revocable in
  the current state); third-party defaults to false
- **panic value**: park | snap | declared safe value *("snap-to" until 2026-10-02,
  spelled `snap` at the author's direction to match the schema and `show.rng`)*.
  *Settled 2026-10-16, at the author's direction:* every parameter of Go.dot's own
  rests at `park` - where an emergency stop leaves it - which the double Esc
  honours by writing nothing after the press; `snap` and a declared value, a
  device's own included, are read, checked and published for other software, and
  Go.dot applies neither. Putting outside equipment somewhere safe would be a
  command of its own, never the double Esc's (§4.4).
  `docs/godot-namespace-draft-0.1.md` §73.

*Added in 0.8, at the author's direction (2026-09-22).* Each mount is a
**device** in the show settings, and declares four more things about itself, all
editable while the show is open: a **name**, which is what a person reads and
what the cue inspector's target menu offers — renaming one moves no cue, because
a cue carries the prefix and not the name; **rx**, whether what it sends is
accepted; **tx**, whether cues aimed at it are put on the wire; and the local
**interface** it is reached through. Turning **tx** off leaves the cue running
and the show playing — the run ends carrying `not-sent` rather than failing,
which is what a rehearsal in a room without the desk needs.

The show itself declares **strict senders**: with it on, a message is taken only
from a declared device whose `rx` is set, and anything else is dropped and
written to the log naming who sent it. Off — the default, and what Go.dot has
always done — anybody who can reach the port is heard. It gates the OSC port
alone: a client on the WebSocket is a client rather than a device, and gating
those would lock an operator out of their own engine.

### 3.4 Two clocks

- **Audio clock** — the engine's audio callback.
- **Data tick, 50 Hz, derived in sample time.** At 96 kHz / 64 frames the
  callback runs at 1500 Hz; a tick every 30 blocks is exactly 50 Hz,
  phase-locked, tick indices convertible to sample positions.

Curves are evaluated on the tick thread, never in the audio callback. Control
rate decides *where to go*; audio rate decides *how smoothly to get there*
(per-block slewing on internal audio parameters, or you trade Live's overload
for zipper noise).

Launches quantise to the tick: every message belonging to one GO starts leaving
in the same frame.

*Amended 2026-10-18, at the author's direction* (`docs/godot-namespace-draft-0.1.md`
§88, AUT): **a device takes at most its per-tick limit of datagrams a frame**
(`mount/perTick`, 20 by default), so a cue larger than that - a spatial
processor's snapshot of seventy inputs is thousands of messages - sends the
first in the GO's frame and carries the rest, in order, over the frames that
follow, and is playing until the last has left. A single Esc lets it finish
(AUU); a double Esc drops what has not left.

*Amended in 0.8 — `docs/spikes/spike04-graph-stability.md`,
`spike05-param-50hz.md`.* Two measured facts bear on this clock.

**Tracktion's own launch instant is not reproducible.** Its sync point is
influenced by transport start rather than purely by processed blocks, so the same
launch lands on a different sample between runs. Go.dot therefore cannot delegate
launch timing to the engine and expect determinism — the tick-quantised GO
described here has to be enforced on Go.dot's side, which this section already
implies and which is now a requirement rather than a preference.

**Plugin parameters can only be written from the message thread.** Tracktion
asserts it unconditionally, so a tick that touches a plugin parameter must hand
over from the tick thread to the message thread. Measured, that handover is
affordable — 512 parameters at 50 Hz cost about an eighth of a 20 ms tick in a
release build, roughly 4 µs per write, with the message thread's responsiveness
indistinguishable from idle. The cost is the ValueTree write itself, not
notification, so there is nothing to be gained by rate-limiting notifications.
What the measurement does *not* remove is the need for the handover.

### 3.5 Cue model and pointers

The **cue graph** is the model. The vertical cue list is its primary
*projection* — sacred, down to decimal numbering, because it is the protocol
between operator and stage manager. Other projections are equal citizens over
the same data: time view, target view, device view, running view, fader-usage
view.

**Identity is two things and they never merge:**

- **Cue number** — human protocol. Mutable, decimal, renumbered during tech.
- **Cue ID** — machine identity. Assigned at creation, immutable, unique among
  the objects that exist. Short opaque base32 (8–10 chars), **visible, copyable
  and searchable**. A deleted ID is not retired, so reissuing one is possible and
  vanishingly unlikely *(amended in 0.8, at the author's direction, 2026-09-10 —
  decision B of 2026-09-05, `docs/godot-namespace-draft-0.1.md` §9)*.

**Group-level editing is a shortcut, not ownership.** In edit mode a group may
display fields common to its members so they can be edited in one place — a
bulk-edit affordance equivalent to multi-selecting every member and editing the
field once. The values belong to the members; the group row is a *view* over
them, following the same derived-upward rule as DCA exposure (§3.6). Standard
mixed-value inspector semantics: show the value when all members agree, show
"mixed" otherwise, and typing sets all. Both routes — group shortcut and explicit
multi-select — exist and achieve the same thing. The group view can also be
**filtered by contained cue type** — all audio, all video, all OSC, all MIDI —
so a mixed group exposes the fields relevant to one kind at a time rather than
the thin intersection of everything. No list-level or group-level
defaults; nothing is inherited downward (§4.12). *(An earlier draft proposed a
live cascade with inherited/escaped provenance; withdrawn.)*

#### Parallel cue lists

Multiple lists run concurrently. **One standby pointer per list**; exactly one
list has operator focus at a time and only that list's standby responds to GO.

This is the clean separation between operator action and machine action:
timecode-, clock-, OSC- and MIDI-triggered cues live in their own lists and can
never move the operator's position. A list with no standby pointer and only
event triggers *is* a background dataflow process — which is how the deferred
state-machine phase arrives without new machinery, and how the experiment
protocol runner works (one list stepping trials, another watching for responses).

*Added in 0.8, at the author's direction (2026-10-16).* **Such a list has a name:
a cart.** A list is a show list or a cart. GO never meets a cart: it has no
standby, and the GO focus never rests on one. It holds cues of any kind, each
fired out of order - by its trigger, a pad on the tablet's Cart tab, or a strip
when a sampler group in the cart is armed - and a group in a cart is what a
macro is (§3.10). The author's words: *"a macro cart that can hold almost any
type of app and that's totally out of the ordered cuelist."* A client shows a
cart as a tab beside the show list. Namespace draft §74.

#### Three kinds of pointer

| Pointer | Scope | Notes |
|---|---|---|
| **Standby** | one per list, **engine state** | what GO acts on; never moves as a side effect of selection or scrolling |
| **Edit / selection** | **per client** | desktop and tablet each have their own; detached from standby |
| **Run** | *n*, one per active group | live objects, selectable in the running pane, individually addressable |

Explicit actions: "standby = selection", and "show me standby" (scrolls without
moving anything). Three markers compete in one list, so each needs a distinct
treatment; colour cannot carry it alone.

**Only GO advances standby.** A timecode- or OSC-triggered cue never moves it,
or the operator presses GO expecting cue 12 and gets 14.

**Standby advances immediately on GO** — never on completion. For an automatic
sequence, standby lands on the cue *positionally after* the whole automated chain
(the next sibling), the instant GO is pressed. "After" means list position, not
time: the standby pointer is ready for the operator's next action while the
automated sequence runs on its own. The run pointers catch up underneath it.

**And firing the last cue clears it** *(amended in 0.8, at the author's
direction, 2026-09-18)*. When GO fires a cue the pointer has nowhere to advance
from, the pointer is left **empty** rather than standing on the cue that has
just gone. An empty pointer is a resting state and is always legal (§4.6); it is
what a list carries before anybody arms it, so a show that has been run through
ends where it began. The reason is what the alternative costs: with the pointer
left on the last cue, a second GO fires that cue *again*, which is the wrong
answer to an operator pressing GO once more at the end of a show. With it empty,
the second GO is applied and does nothing. **Stepping the pointer off the end
does not clear it** — walking is looking, and a pointer that vanished under a
keypress would be the machine taking the operator's place away; only firing ends
a list. A cleared pointer is re-armed by parking it, which every client offers
on a row, because stepping from nowhere stays nowhere. A group that still has
rounds to play keeps the pointer as it always did: the group is not finished, so
neither is the list.

**And the list records which nowhere it is in.** An empty pointer now means two
opposite things — a list nobody has armed, and a list that has been all the way
through — and §3.29's persistent section reads one of them: with the pointer
nowhere, it had been taking the top of the list as the reading, so *nothing has
happened yet and nothing is suspended*. Left alone, a show run to its end would
have re-asserted every persistent bed a Stop had killed, the beds coming back on
after the last cue. So a list carries the fact that it ran out, beside the
pointer and in `state.xml` with it: firing the last cue sets it, parking the
pointer anywhere clears it, and past the end **everything** in the list counts as
having happened.

**The pointer may stand inside every group** *(amended in 0.8, at the author's
direction, 2026-09-16 — decision X, `docs/godot-namespace-draft-0.1.md` §9 and
§12.6)*. The standby may be parked on **any cue of its list**, at the top level
or inside a group of any mode — timeline, automatic sequence or manual. What it
may not stand on is a cue that is not one of the list's stops: a header cue, a
footer cue or a cue of the persistent section (§3.29), which are a group's own
preparation, its release and a list's standing assertion rather than rows an
operator steps through; or a cue of another list, which has its own pointer.
*(2026-09-26, at the author's direction:)* parking on a header's, a footer's or a
sampler group's cue puts the pointer on **the group that holds it** instead of
refusing; only a persistent cue, a disabled cue and another list's cue are
refused (§3.27).
Inside an automatic or a timeline group the pointer sits on one member, GO
fires **that member**, and stepping standby forward or back walks that group's
members and climbs out at its ends — which is how an operator tries the cues of
a scene one at a time, or starts a rehearsal from the middle of one. Starting
the whole group from the member the pointer is on is a **second named gesture**
*(proposed)*, not GO.

**Stepping onto a group from outside is the other question, and its answer is
unchanged.** Stepping standby down a list lands on a timeline or an automatic
group's **own row**, never inside it; only a manual sequence group is descended
into (§3.6). The row is where GO fires the scene, so a walk that
descended everywhere would leave the operator on a group's first member and
fire one cue where they meant the whole thing. Where a pointer may be *put* and
what a *step* lands on are two rules; only the first is about every group.

### 3.6 Groups

**No auto-follow, no auto-continue. One GO equals one row.** Structure lives in
the hierarchy, where it is visible and foldable, not in a column of arrows.

Two attributes, not three types:

- **Timeline group** — all members scheduled at entry; pre-waits are offsets.
- **Sequence group** — members run one after another.
  - **auto** — a member starts when the previous completes.
  - **manual** — a member starts on GO. The standby pointer *descends into* the
    group; the operator is the parent. Toggleable during tech; a mid-run change
    takes effect at the next member boundary. The descent is what a **step**
    from outside the group lands on, and it stays manual-only; where the
    pointer may be **put** is §3.5's rule and it is every group *(amended in
    0.8, at the author's direction, 2026-09-16 — decision X,
    `docs/godot-namespace-draft-0.1.md` §9)*.

*Amended 2026-09-07.* A third mode exists, the **sampler group** (§3.27): the
scheduler launches none of its members and the operator's hand launches them
from faders and pads, in any order, any number of times, several at once. It is
a scheduling mode and not a third kind of container — lifetime, header, footer
and the group trim are exactly as above.

The **cue list is, virtually, a sequence group in manual mode** — one model, no
special case at the top — but need not be *displayed* as one.

**Fire-and-forget** is not a flag; it is what an automatic sequence *is* from the
operator's side. The chain completes on its own while the operator continues with
subsequent manual cues. Typical case: a complex background sound design of many
chained cues runs autonomously while the operator fires occasional foreground
effects on manual cues on top of it. For a *nested* sequential parent, the
child's completion is still "last member completes" (§Completion) — if a parent
must not wait for a long child, put them in a timeline group instead.

Groups may nest, have pre-wait and post-wait, and expose member parameters.

#### Selection modes (both auto and manual)

- `sequential`
- `shuffle` — shuffled rounds. **Constraint: the first item of a round is never
  the last item of the previous round.** Implement by reshuffling until the
  constraint holds, not by swapping (which skews the distribution). With two
  members the constraint fully determines the order; that is correct.

A round is **materialised** as a list, not drawn per trigger. This gives seeded
replay, a displayable round, and an honest definition of a loop iteration.

**RNG is seeded per group and the seed is logged**, or deterministic replay
breaks and a technical rehearsal cannot reproduce yesterday. A fixed-seed option
exists for designers who want "random" to be the same every night.

Also: `play N of M`.

#### Loops

- iterations: **N or infinite**, current count visible on the run pointer's
  strip ("3/8")
- runtime command **stop after current iteration**, bindable
- iterations count **rounds**, not playbacks, so pruning members keeps the
  arithmetic predictable
- an emptied round completes the group rather than spinning
- the pointer leaves a manual group when the last member of its final iteration
  fires; a GO is never spent on leaving. An infinite manual loop is left with
  `afterIteration`, `advance` or `run.stop` *(amended in 0.8, at the author's
  direction, 2026-09-10 — decision M, `docs/godot-namespace-draft-0.1.md` §9)*

#### Round pills (running pane)

Overlay dots showing the materialised round.

| State | Appearance |
|---|---|
| pending | normal |
| played | dimmed |
| pruned, this round only | dimmed (same as played — same meaning: won't happen again this round) |
| pruned, until group ends | dimmed with red **X** |

Click = prune this round. Modifier/double-click = prune until the group run
ends. Both are **run-local** and evaporate when the group stops; persistent
enable/disable lives on the member in the cue list. Clicking again reinstates,
if not already passed.

#### Completion

`sequential` advance depends on "done", which differs by kind:

| Cue kind | Done when |
|---|---|
| media | file end or out-point |
| fade | duration elapsed |
| group | last member completes (footer included, §Header and footer) |
| OSC/MIDI | per the three-valued wait (§3.11): `none` on send, `sent` on queue drain, `verified` on read-back match |
| process | never by itself: its patch stops its own run, or a stop cue, Esc or the footer does (§3.21; namespace draft §51, ACL *(proposed)*) |

**Post-wait** = how long after completion this cue reports done to its parent.
Meaningful in `sequential`, inert in `parallel`.

A sequence of OSC cues can therefore be a chain that waits for each processor to
confirm before advancing. This composition is the most valuable thing in the
group model.

#### Joins between members

*Added in 0.8, at the author's direction (2026-09-18); widened to manual
sequences and renamed on 2026-10-16, at the author's direction
(`docs/godot-namespace-draft-0.1.md` §69).* A sequence group carries one
**join** setting, chosen once for the group and applied at every member
boundary the group owns — automatic or manual, in `sequential` and in
`shuffle` alike, the round wrap included. Shuffle qualifies because a round is
materialised as a list (above), so the incoming member is known before the
boundary. Setting it once is the point: forty files that need nothing special
about their timing should not need forty negative offsets and forty fade cues.
A timeline, a sampler and a time group have no boundaries of this kind and are
not asked.

| Join | Automatic sequence | Manual sequence (GO steps) |
|---|---|---|
| **Let play** — the default *(proposed)* | the scheduler observes the outgoing member's end and launches the next a fixed number of ticks later, published as `sequenceGapTicks` | the previous member plays on under the next, as every manual GO always has |
| **Gapless** | the boundary is **placed**, not observed: the incoming member's launch is placed on the outgoing member's end sample, the mechanism §3.24 uses for a range boundary | at the incoming member's launch, every earlier member of the group still sounding is cut there, de-clicked |
| **Crossfade** (a length, a curve) | the incoming member launches *length* before the outgoing member's end; across it the outgoing fades out and the incoming fades in | at the incoming member's launch, every earlier member still sounding fades out over *length* and stops, and the incoming fades in |

*Let play* was **gap** until 2026-10-16. The author renamed it because in a
manual sequence nothing about it is a gap — the previous member plays on — and
what the choice means in both modes is that Go.dot leaves the previous member
alone. Tracktion has no crossfade (§3.24, spike 03), so a crossfade is Go.dot's
own: two members sounding at once, each on its own voice, with a gain of
Go.dot's on each — a term of the member's level beside its own level, trim,
DCAs and lane, so a fade cue on a member still does what it says. **A picture
dissolves** across the same length (2026-10-16): the incoming movie or still
comes up from nothing over it, and a movie's locked sounds go with it. *As
built (proposed):* the outgoing picture is held whole under one coming up on top
of it — a higher layer, or the same layer later — and goes once it is covered,
which is a dissolve rather than two pictures each half there; under a sound, or
a picture beneath it, it fades out itself. A member of any other kind simply
starts *length* early.

In a **manual** sequence *(proposed, as built)*: only a member that sounds or
shows — a sound, a picture, a live input, a scene of them — takes the place of
the ones before it, and only those give theirs; a memo, an OSC or MIDI cue or a
fade fired in the act leaves what sounds alone, so a light cue between two songs
does not silence the song. And a member fades in only where there is something to
cross from: the first of an act, or one whose GO finds nothing of the act still
sounding, comes up as written.

What a join needs, and what it changes:

- **Two members alive at once.** "Members run one after another" becomes one
  member *audible* at a time, except during a crossfade. Completion is
  unchanged: the group is done when its last member is.
- **A known end, in an automatic sequence.** Media with a duration, fades,
  memos, and OSC/MIDI with `wait = none` have one. An OSC cue waiting on a
  reply, a still that holds, a live input, an infinite range and a nested group
  do not *(nested groups: proposed, for now)*: that boundary is **Let play**, and
  the row says so. A manual sequence needs no known end — GO is the boundary —
  so every kind takes part. The end is worked out from where the member is and
  the speed it plays at, so a speed fade moves it (§3.24), and the boundary is
  placed only once it is a launch horizon away; a stop or an advance on the
  outgoing member re-places it. *As built (2026-10-16):* Go.dot places a
  boundary whose outgoing member is a sound with no ranges, playing forwards, or
  a movie, of a known length; a ranged sound, a fade, a memo or a network cue
  going out is Let play for now — the last three end within a tick of their
  moment anyway — and the row says why. The crossfade a boundary gets is no
  longer than either member.
- **The fades stay on their member; the waits move them** (2026-10-16, replacing
  "pre-wait and post-wait win"). The outgoing member's fade-out always ends at
  its own end, and the incoming member's fade-in always starts at its own
  launch. The outgoing member's post-wait and the incoming member's pre-wait
  push the incoming member later, so the crossfade shrinks; a wait longer than
  the length leaves a fade-out, a silence and a fade-in. In a manual sequence
  the fade-out begins when the incoming member actually starts, after its
  pre-wait.
- **The incoming member is prepared ahead.** It is armed while the outgoing
  member plays, a load lead before its launch, as the prepare horizon (§3.12)
  arms the next row.
- **A footer of the outgoing member runs after the incoming member's header.**
  Where the two touch the same target, **the incoming wins**: the outgoing
  footer's action on that target is not applied. The same rule holds between
  the two members' footers. Detecting the clash when the show is checked, and
  reporting it as a warning on the row, is *(proposed)*. The author's own
  practice: do not give a footer to a member of a crossfaded group. While nested
  groups take Let play (above), the clash cannot arise.
- **Esc during a crossfade** stops both members, and the later member's footer
  is the one applied; the group's own footer runs at group exit as always.
  Double Esc drops both, footers skipped (§4.4). An edge case rather than a
  design centre.
- **Doh! on a GO that crossed** (§3.32, *proposed*): the incoming member is
  taken back as any GO is, and an earlier member still fading out rises back to
  where it was; one already cut or faded to its stop is not brought back — the
  audio escaped (§4.5).

#### Header and footer

Independent of each other; the user decides whether to use either.

- **Header** — runs before the group's members. This is where §3.12
  prepare/commit lives, extended from one row to a whole block: pre-position
  sources, preload media, pre-arm bindings for eight cues, then GO commits only
  the perceptible part. Header actions must be **imperceptible and revocable**,
  or moving standby away leaves residue. A member declaring something
  un-anticipatable simply doesn't get it pre-sent; the row shows *partially
  armed*.
- **Footer** — an ordinary cue list that runs at group exit. **Not** an inverse
  of the header. Typical content: kill LFOs and AutoMotion in WFS-DIY, stop
  effects processing, release audio interface channels. Snapshot-and-restore is
  one thing a footer may *contain*, not what a footer is.

**Footers block.** The group is not done until its footer's cues report done, so
a following scene that reallocates the same interface channels waits for the
release rather than racing it.

Nested scopes tear down innermost-first. A footer should only touch what its own
group owns.

#### Group parameter exposure — derived upward, never inherited downward

**Containers describe behaviour; content describes output. Nothing flows down.**
A group has no audio identity of its own. What it exposes is *derived upward*
from whatever its members happen to have. Groups organise time, order, lifetime,
headers/footers and collective adjustment; they do not own outputs, media or
parameters, and members never inherit anything from them.

DCA semantics, stated as such: **trim, not write.** Members' own values
untouched; nested trims compose multiplicatively; park on release. Exposed set is
derived automatically (any parameter at least one member has, applied only to
members that have it) with a manual override — otherwise a heterogeneous
audio+video+OSC group exposes nothing useful.

Because the trim is arithmetic over member values rather than a property pushed
down a hierarchy, a group fader works identically whether its members sit on one
slot, twelve slots, or a mix of slots and buses. A DCA proper — a cross-cutting
object that members in different groups are assigned to — is §3.28; it adds
terms to the same sum.

Repetition of an assignment across members is **not** inheritance. It is
multi-select edit and copy-assignment (§3.9), which work across a selection that
spans groups.

#### Authoring ergonomics

Grouping a selection is **one keystroke**; ungrouping is another. If it is a
dialog, people will resent it by the second tech.

### 3.7 Triggers

GO is one trigger among several, not the mechanism. A cue or group carries a
trigger list:

- **GO** (operator, focused list only — the only trigger that advances standby)
- **timecode** (LTC/MTC)
- **wall clock**
- **OSC** message
- **MIDI** message
- **fader movement** (§3.9a): a fader leaving -inf starts, a released fader at
  -inf stops
- **pad press and release** (§3.27): the same trigger at one bit, from a pad, a
  key, a MIDI note or a Stream Deck tile

Debounce/false-start guarding is a **user preference** (e.g. GO debounce time),
not a hard-coded constant.

*Amended 2026-10-12 (namespace draft §60):* **timecode** and **wall clock** arrive as the **time
group** (§3.14): its members start when the code or the clock reaches their time. A wall-clock
trigger on a single cue remains; it fires once a calendar day, and a step of the clock - the night
summer time ends, a time-sync step - fires nothing, where before a step back fired every clock
trigger in the show.

*Added in 0.8, at the author's direction (2026-10-16).* **A key is a trigger.** A cue may be fired
by a key of the computer the window or the page runs on, held as a pad is held: a `hold` member stops
when the key is let go. The keys the show itself uses - Space, Esc, F9 and the clients' shared
shortcuts - cannot be taken. A key fires a cue and nothing else: a key that runs a command is a later
round's. Namespace draft §74.

*Added in 0.8, at the author's direction (2026-12-15).* **A sound is a trigger.** A level crossing
upwards presses a sampler group's member or pool, and the same sound falling back below a lower
level lets it go and makes it ready to press again: a start threshold, a reset threshold, and the
member's own second-press rule for a sound that comes again while its clip still plays. The sound is
any input, aux or output a sidechain key may name (namespace draft §141). It presses through the door
a pad presses through - logged, replayed, known to Doh! and to a backup - and the clip is placed a
constant lead after the crossing's own sample, so the delay is the same every time. Its loudness is
not the clip's level. Namespace draft §168.

### 3.8 Stop cues

Target by **stable ID** — never by cue number. May also target a **tag**
*(proposed)*, so one cue stops all ambience without enumerating a list that goes
stale during tech. May target a specific **run pointer** rather than a whole
group.

Modes: hard stop · fade-and-stop (duration + curve) · stop after current
iteration · stop after current member. Range-level verbs (`advance`,
`advance at range end`) are the same targeting object with a different verb —
see §3.24. *Added 2026-10-20, at the author's direction (namespace draft §100,
AYN):* **an advance may fire the cue after it as the loop it leaves completes** -
a vamp's way into the next section, as QLab's Devamp does - as GO would fire
it, standby moving past it, under the same GO; its sounds start on the very
sample the pass ends.

Targeting a group stops it recursively by default. A stop cue whose target is
not running is a **silent no-op, not an error** — that case is constant during
rehearsal jumps.

**Settled per kind** (decision N, `docs/godot-namespace-draft-0.1.md` §9,
2026-09-06; extended 2026-09-07). A second trigger on a cue that is already
running:

| Kind | Second trigger |
|---|---|
| media (audio, video), any trigger | **no-op** |
| group, any trigger | **no-op** — except a sampler group, where it is a *refresh* (§3.27) |
| fade, stop | **restart**, taking over from the level the target is at |
| OSC, MIDI, memo | **second instance** |
| process | **no-op** - it is running (§3.21; namespace draft §51, ACL *(proposed)*) |
| sampler clip in *hold* mode | cannot happen from the origin holding it |
| sampler clip in *play-out* mode | **restart** or **no-op**, per clip; *stop* as a third value *(proposed)* — it is what §3.16 already gives the Stream Deck, kill on press |

A stop or fade aimed at a cue with several live runs acts on the newest.
**Layering** — a second instance of a media cue — is deliberately absent: a
crowd hit that overlaps itself is two clips on two pads. *Amended 2026-12-15, at the
author's direction (namespace draft §168):* or one pad holding a **pool** of them (§3.27),
each press the next clip, the one before playing out under it.

**Enable, Disable and Jump to** *(added 2026-10-05, at the author's direction — namespace draft
§27)*. Three more verbs share the stop cue's targeting object and are not stops:

- **Enable** and **Disable** switch their target — a cue or a whole group — on or off **for
  this run**, until the show is closed. The show file is never written (§4.10): reopening or reverting the show forgets them,
  and a load-to-time works them out again from the cues it walks past. Disabling stops nothing that
  is running; a later GO, trigger or fire skips the target. An Enable can switch on a cue the file
  has off, which is how an alternative ending is written. The words are not *arm* and *disarm*,
  which already mean preparing a voice (§3.12).
- **Jump to** moves standby onto its target, on its own list, and nothing else: it is a park written
  into the show, not the rehearsal jump of §3.13. With **and Go** it also fires the target and
  standby moves past it. That fire belongs to the GO that fired the jump cue, so one Doh! (§3.32)
  takes back both and puts standby back on the jump cue.

### 3.9 Exclusive resources: faders, processor slots, interface channels

Three scarce, physically fixed, exclusive resources share **one allocator**
(see "The shared allocator" below). Audio buses are *not* among them: a bus is a
summing point, shared by construction, with nothing to allocate.

#### 3.9a Fader linking, DCA and fader-start

A hardware fader may be linked to a **cue or group's level, a live input stream's
level, or a video cue's opacity**, as a DCA trim. Because it is a trim and not the
clip's own level, -inf is non-destructive and the level can be brought back up.

Requirements:

- fader **follows automation** on the group DCA (motorised, bidirectional)
- a **start value** the fader flies to in advance (during the header/prepare
  phase)
- **fader-start**: a linked fader leaving -inf starts the cue. Threshold
  slightly above bottom, with hysteresis, or a parked fader chatters.
- **fader-stop**: trim reaching -inf stops the cue — **conditional on the fader
  being released** (touch-sense), so riding through the bottom during a fade
  does not kill the cue. This is where touch sensing stops being a nicety.

Fader-start is only possible because of §3.12: by the time the finger moves,
the file is open, the transport armed, the channels allocated and the processor
verified. Nothing remains but the unmute.

*Amended 2026-09-07*, three additions from the sampler-group design (§3.27):

- **Roles are the layout's.** Each strip is either a **DCA strip** — pinned,
  bound to a DCA (§3.28) — or a **sampler strip** — unpinned, filled by whichever
  sampler group is armed. They may be mixed; among sampler strips, order is
  left to right. This is §3.16's *layout*, in the document, and not the device
  profile, which only says what each strip physically has.
- **A start edge counts only from a parked fader** *(proposed)*: released at
  -inf, past the hysteresis. A dip to the bottom while touched is a ride,
  neither a release nor a press — or a play-out clip set to restart would
  restart every time the operator dips. Faders without touch reporting
  *(proposed)*: a dwell at -inf declared in the device profile counts as a
  release; failing that, such a fader is play-out only.
- **The start value is reasserted at every handover**, not only in prepare: a
  strip flies to -inf before a new clip's binding goes live on it, so a fader
  left at -10 by a clip that ended on its own never sits over a clip that has
  not started.

#### 3.9b Audio destinations: buses and slots

QLab treats all outputs as identical. That is wrong here, but the distinction is
**not** mono vs stereo — it is **shared vs exclusive**.

| | **Bus** (speaker output) | **Slot** (processor input) |
|---|---|---|
| Nature | summing point | per-source state carrier |
| Sharing | many cues, freely | exclusive, allocated |
| Why | mixing is the point | the slot holds position, trajectory, LFO, AutoMotion state — two cues sharing it don't sum, they fight over where the sound is |
| Width | irrelevant | matters, because the slot has one |
| Model | **QLab-style routing matrix, kept as-is** — the most common way to handle multichannel outputs | allocated resource (§3.9c) |

Width matching is enforced **only** for slots, and only because the slot has a
declared width. For channels that are merely mixed into a bus it does not matter
at all.

Rules:

- **Destinations are a list, not a choice.** A cue may hold a slot *and* a bus
  routing simultaneously — a source into WFS plus a stereo feed to foldback is
  ordinary.
- **Width is explicit, never automatic** *(qualified in 0.8 —
  `docs/spikes/spike01-bus-routing.md`, `spike06-rack-latency-pdc.md`)*. This
  remains Go.dot's rule, but it is **no longer true of the engine underneath**:
  Tracktion now canonically upmixes a mono source into a wider destination, where
  it previously left the extra channels silent. A mono *destination* still stays
  mono. So Go.dot must declare destination widths explicitly rather than relying
  on the engine to leave them alone.
- A stereo cue may occupy one stereo slot
  *or* two mono slots *(proposed)* — two independently positionable objects is a
  legitimate and often better choice in WFS. Offer both; refuse silent downmix or
  upmix. *(Amended 2026-09-26, at the author's direction:* an insert may make a
  mono cue stereo - a widening somebody switched in, and said on screen, not a
  silent one. The routing reads the cue's width after its inserts; where a
  destination has room for fewer sides than the cue now has, they are summed
  into it, which returns the cue to its file's width and never below it. §3.18.)
  *(Amended 2026-10-08, at the author's request:* on a **bus** - a direct out or
  a mix channel - a stereo cue onto one channel is folded, both sides at half,
  without being asked, as a mono cue onto two was always spread; a bus is a
  summing point and the table above says its width does not matter. The cue's
  fold switch, whose only other answer was a failed run, is retired. A file wider
  than two onto a narrower bus is still refused. Slots are unchanged. Namespace
  draft §42.) *(Amended 2026-10-25, at the author's request:* a **send** has a
  place in its mix as well as a level - a pan where a mono cue meets a stereo
  mix, a width, a balance and a swap where two channels meet two, a balance where
  two meet one - by a law that is the spread above at rest and lowers only the
  far side when moved, so placing never costs level; on the D700's Pan button,
  the Stream Deck+'s Send key, in the send mixer, and carried by the Live and
  QLab imports. Namespace draft §113.) *(Amended 2026-11-29, at the author's
  request:* a file wider than two has two ways out, and a cue takes one of
  them. **To the matrix**: a block of plain numbered outputs after the direct
  outs and the mixes, sized by the user, each with a hardware channel and a
  trim of its own, no DCA and no meaning - the file's channels land on
  consecutive outputs from a start channel, through the cue's EQ and
  dynamics, and any file may be sent there. Or **mixed down** to one channel
  or two by a grid of levels a preset fills and the user may change - an
  Ambisonic field, LCR, 4.0, 5.1, 7.1 and their heights, an Atmos bed - after
  which it is a mono or a stereo cue onto direct outs and mixes like any
  other. So a wide file onto a narrower bus is no longer only refused: it is
  refused until somebody has said how it folds, which is the layout no rule
  could know. Direct outs and mixes are unchanged, and the hardware patch
  stays one to one. Not a spatial renderer (§1): the fold is to mono and
  stereo only. Namespace draft §156.)
- **The show declares the processor's inputs as slots** — a name, an address
  prefix, a width and the bus that feeds each *(amended in 0.8, at the author's
  direction, 2026-09-10 — decision P of 2026-09-07,
  `docs/godot-namespace-draft-0.1.md` §9)*. Where a namespace is mounted for the
  processor, the declaration is checked against it: a slot whose address that
  namespace lacks is a `wfg validate` warning. Discovering the inputs over
  OSCQuery is a later authoring gesture that *writes* these rows, never a
  mechanism that replaces them.
- **Slots carry user-authored names** ("Voix solo", "Ambiance G/D"). Those names
  appear in the dropdown and on the OLED — channel numbers do not.
- **No auto-assignment, ever.** The user lays out their channels as the sound
  design intends. The dropdown lists only what is free at that point in the list,
  obvious candidate first.
- **Copy-assignment** ("same output as cue 12") and **multi-select edit** are
  first-class gestures, because that is what a designer actually does when
  writing — not picking from a menu forty times.

*Amended 2026-09-21, at the author's direction — the output list, and what
"never" means.* "No auto-assignment, ever" is about **which output a cue goes
to**, and it stands: nothing picks a destination for a cue. It was never about
**which interface channel an output occupies**, and that is a different
question with a different answer.

The show's outputs are now a list the designer writes — so many mono **direct
outs**, where one cue's own channels land, so many stereo **mix channels**, that
many cues send into at a level, in one list that can be interleaved because a
rig is (§6.2's own example is thirty-two mono direct outs among sixteen stereo
buses). `Bus/@firstChannel` is the running sum of the widths before it,
maintained by four commands rather than typed, so two outputs can never overlap
onto one interface channel.

And **the interface patch follows that list until the show has been heard.** In
a fresh show the patch is empty — identity — so adding a stereo mix at the top
moves everything below it, which is what arranging a rig means. It stops
following the moment somebody patches by hand or the first cue plays, after
which each output keeps the channels it is plugged into and a new one takes the
next free ones. That is not assignment: it is the difference between a list
being written and a rig that has been wired, and it is WFS-DIY's own behaviour
(`compactInputPatchToDisplayOrder`, and the one-way latch beside it). The fact
is kept in `state.xml`, because what has happened to a rig is not a decision
about what the show plays.

*Amended 2026-09-22, at the author's direction — the dropdown marks, and never
refuses.* The bullet above says the dropdown "lists only what is free at that
point in the list". It now lists **every** direct out and says of each one
whether it is free, taken, or undecided, and it never withholds one.

Three reasons, all the author's:

- **Hiding a taken output is a refusal wearing a disguise.** *"Don't block
  assignation. In any case sum if there is an overlap — better have two summed
  signals in the same channel than none or a broken cue or cuelist."* A cue that
  cannot be pointed anywhere is a cue that makes no sound, and on the night that
  is worse than two cues arriving at one output.
- **What is taken is the fact a designer needs.** An output that is busy is
  exactly the one they are deciding about; removing it from the menu removes the
  decision rather than informing it.
- **And a third answer exists, which "free or not" cannot express.** Between one
  GO and the next there is a person, so a finite cue playing out at the top of a
  manual list may or may not still be sounding when the next one starts. That is
  neither free nor taken, and the honest drawing of it is **no mark at all**
  (author: *"when uncertain — cue playing out until its end — then just don't
  mark it, the user will decide"*).

The analysis behind the marks is §3.9c's, over the same live ranges: an output
is **taken** where a cue that never ends on its own holds it, or where two cues'
seconds overlap inside a timeline or automatic chain; **undecided** where their
rows overlap but a person's GO sits between them; **free** where nothing does.
An overlap is a warning and never a refusal, `media/@sharedOut` says one pair was
meant, and the mark stays even then — which outs carry sound is a fact, and only
the complaint about it can be answered.

Lifecycle:

- **Claim happens in prepare** (§3.12). The header claims the slot and verifies
  the processor accepted it; GO commits only the perceptible part. This is also
  what makes fader-start work on a spatialised cue.
- **Release is at run end** *(amended in 0.8, at the author's direction,
  2026-09-10 — PR 4.3, `docs/godot-namespace-draft-0.1.md` §13.2; this bullet
  said footer-timed)*. A group is not done until its members are (§3.6), so by
  the time its footer runs their runs have ended anyway: footer-timing and
  run-end timing differ only by the footer's own duration. One rule is kept
  rather than two, because two release rules would one day disagree, and where
  they disagreed a cue would hold a processor input nothing could take back. A
  claim that finds the slot still held waits for the release rather than racing
  it (§3.9e), which is what makes fast scene changes safe.

#### 3.9c The shared allocator

Faders, processor slots and interface channels are the same problem and get
**one implementation**, not three parallel mechanisms with slightly different
bugs.

Each binding has a **live range** over show time. Overlapping ranges cannot share
a resource. "Guide me to a free one" is a linear scan; the reorder warning is
liveness re-analysis on edit.

- Some ranges are indefinite (loops, manual groups, operator-paced material), so
  the analysis is **conservative**: it can prove possible overlap, never prove
  impossible. **Warn, don't refuse**; allow marking deliberate sharing.
- Analysis runs **across parallel lists**, since two lists can be live at once,
  and a cross-list overlap is the same warning as any other — warned, never
  refused. The mark that says a sharing is deliberate, `shared` on either cue's
  `Feed` or `Insert`, silences the pair across lists as within one *(amended in
  0.8, at the author's direction, 2026-09-10 — the proposed cross-list refusal
  withdrawn; Phase 4 close-out, `docs/godot-phase4-closeout-0.1.md` §1)*.
- Show a **usage-over-show-time plot** per resource kind. Designers already draw
  this by hand for radio mic channels and will read it instantly.

One allocator, one plot, one warning system, three resource kinds.

*Implementation note, 2026-09-22.* Two of the three kinds are built and share one analysis: processor
slots (Phase 4) and **interface channels**, as a media cue's direct out (Phase 5). Faders are not.
The **usage-over-show-time plot** is not built either; the data behind it is published per resource
as `usage`, and the plot is the natural next subject for the panel at the foot.

One refinement the build forced, and it is a correction rather than an addition: *"it can prove
possible overlap, never prove impossible"* is right, and it is not the only thing a designer needs.
A menu picking an output has to say free, taken or **undecided**, and the third is the common case in
a manual list — so the analysis distinguishes an overlap it can PROVE (a cue that never ends on its
own; exact seconds inside a chain) from one it merely cannot rule out. Both are warned about; only
the first is marked. `docs/godot-namespace-draft-0.1.md` §13.5 has the two bounds that make that
work.

#### 3.9d Banking — decide with the hardware in hand

Logical allocation ≠ physical availability. Forty cue faders on a sixteen-fader
surface means a fader exists on one layer only, and fader-start fails silently
if the operator is on another layer. Options: a reserved always-visible bank for
fader-start cues; auto-switch the layer to follow standby; or refuse to allocate
a fader-start binding outside the visible bank. *(Proposed lean: auto-follow with
a hard indicator, allocation preferring the standby layer.)* Step-by-step
implementation against the D700 will decide; this is novel territory — it is
adding controller commands over the equivalent of QLab audio cues — and is
probably the most UX-critical part of the system. Expect it to be adjusted in
practice.

**Decided for a plain Mackie Control surface** *(amended in 0.8, at the author's
direction, 2026-11-03, with a Behringer X-Touch in hand — an extender takes too much
room, and sampler strips, cue DCAs and output DCAs do not fit on eight faders)*: a
surface with more strips than faders shows them **as many at a time as it has
faders, in the strips' order**, and BANK left and right move between those banks.
**The bank on view never changes by itself**: when a clip waits for its fader on a
bank nobody is looking at, the arrow towards it blinks and the assignment display
blinks its number until the operator goes there — nothing moves under the hands. A
clip takes **the first free sampler strip in the surface's order**, wherever it is.
The bank never moves while a hand is on a fader. The bank on view is what the
machine is doing, not the show (§4.10). The D700 is not banked: its arrows move the
standby. Namespace draft §127.

Fader bindings are **show state** and live in the document, so the document has
a hardware dependency. Loading a 16-fader show on 8 faders, or none, must
**degrade rather than fail** — the show should run from a laptop in an
emergency, badly but completely.

#### 3.9e Slots, defined

*Added 2026-09-07. The word was used in §3.9b for a processor input and in §3.25
for a launcher slot and defined in neither; the sampler and rack designs of
§3.27 and §3.18 add two more instances, so the concept is stated once here.*

A **slot** is one position in a **pool of fixed size, declared at load**;
**typed**, by width or by a class such as the rack's mono→stereo; **exclusive**;
**held for a live range**; **released by a policy**; and with a **failure policy
of its own kind**. Four instances:

| Slot kind | Pool declared by | Type | Released | When a claim finds none |
|---|---|---|---|---|
| **voice** — a track (§3.25) | `Show/Audio/@tracks` | width | clip end; footer for anything with a tail | fails at entry, visibly (Phase 3); a sampler group's claim **waits** (§3.27) |
| **strip** — a fader or pad (§3.16) | the layout | role: DCA or sampler | the clip's run ends, however it ends | **waits**, or **evicts** when the arming sampler group says so (§3.27) |
| **rack channel**, exclusive kind (§3.18) | `Show/Audio/Rack` | in→out width class | footer-timed — a tail may still be running: a mic cue's rings out until the channel is quiet, ten seconds at most | a mic cue **waits** for the release; ~~**degrades**: the cue plays dry and says so~~ — a media cue's `Insert` is bookkeeping and claims nothing (§3.18) |
| **processor input** (§3.9b) | the show, as `Slot` rows under the processor's mount (decision P); checked against the mounted namespace | width | **at run end** | waits for the release rather than racing it (§3.9b) |

*The processor-input row amended in 0.8, at the author's direction (2026-09-10)
— decision P and PR 4.3, `docs/godot-namespace-draft-0.1.md` §9 and §13.2.*

*The rack-channel row amended in 0.8, at the author's direction (2026-09-26) — decisions BX
and CG, `docs/godot-namespace-draft-0.1.md` §18.1.* A mic cue (§3.18) waits for a held channel
rather than playing dry: a mic cue has no other track to play on, and its tail rings out before
the channel is given on.

**Buses are not slots** — a summing point is shared by construction. A rack
channel of the *shared* kind, a reverb or a delay that many cues send into, is
a bus with a chain and is not allocated.

Two rules, which are the whole of what the instances share:

- **A waiting claim.** A claim on a busy slot is neither a failure nor a race:
  it lands when the holder's run ends. The claimant shows *pending* — in words,
  never colour alone (§4.8) — and GO has already returned (§4.1). A holder that
  never ends on its own, an infinite loop, is the operator's to end.
- **Eviction is a close, not a kill.** Where a policy lets a claim evict, the
  evicted holder launches nothing new, plays out what is playing, and releases
  each slot as its own run ends; its footer runs when its last run does.

The allocator of §3.9c is the allocator of this table, and the
usage-over-show-time plot is drawn per slot kind.

### 3.10 Bindings and automation

A binding is `endpoint ↔ node + scaling`. Three lifetimes: **persistent**
(background bridging), **cue-scoped** (armed on entry, released on exit),
**one-shot** (a macro is a pulse through the same graph).

**Automation modes**: read / touch / latch / write. **Capture into a cue is an
explicit "update cue" action**, never a silent write-back.

**MIDI cues carry every event type**, not only CC curves: Note On/Off, Program
Change, CC, pitch bend, aftertouch, SysEx. Many devices expect a Note On or a
Program Change as their trigger; a MIDI cue that could only emit continuous data
would not talk to them. Sequenced MIDI-note output ("MIDI clips to output") is in
scope from the start.

*Added in 0.8, at the author's direction (2026-09-22).* **A cue and a trigger
name the port the show declares, never a device on this machine** — and that
indirection is what makes moving hardware cheap. The show says "Lights"; the
machine says which cable that is. Move the interface to another socket and one
binding changes in the show settings, while every cue and every trigger that
named the port goes on working untouched. A trigger matching a device name
directly would mean editing every trigger in the show for a moved cable, which
is the cost the port exists to avoid.

*Added in 0.8, at the author's direction (2026-09-22).* **A MIDI cue's two payload
bytes are `data1` and `data2`**, named after their place in the message rather
than after any one meaning, because they have several: the first is the note, the
controller or the program, and the second is the velocity, the value, the
pressure or the whole of a pitch bend. A client shows the word that fits the
type, so those names are read in the file and nowhere else. The first was
called `number` until this date and could not stay: **every cue already has a
number**, which is its place in the list, and two rows of one name on one
element are one attribute doing two jobs — the same twelve read as the cue's
number and as the program it sends, published twice, typed two ways, and
writing either writing both.

*Added in 0.8, at the author's direction (2026-09-22).* **A port remembers both
halves of what it is bound to — the device's name and its identifier — and
matches on the best it can get.** The two fail in opposite directions, which is
why neither is enough alone. An identifier is operating-system formatted and is
not stable: on Windows it encodes the device's instance path, so moving a cable
to another USB socket usually changes it. A name is a property of the box and
survives the move, but two identical interfaces share one. So the identifier is
tried first, which tells two of the same apart, and the name is the fallback,
which finds a box that has moved. **Where neither matches, or where the name is
ambiguous between two devices, the port stays unbound and says so in words**: a
MIDI cue arriving at the wrong desk is worse than one that does not arrive.
The name is what the show stores, being what somebody decided and what reads
sensibly at another venue; the identifier is what the machine remembers, and
never travels as a decision (§4.10). The same rule is WFS-DIY's, for the reason
its own source gives.

**Fades and lanes are one representation.** A QLab-style fade is a degenerate
curve (two breakpoints and a shape). Two authoring surfaces:

- **Fade cue** — target, destination or 2D path, duration, curve. Retargetable,
  relative, visible as a row.
- **Lane** — dense breakpoints, recordable from gesture, bound to a clip's local
  transport (scrubs when the clip scrubs).

Curves that must follow a media transport live with that clip; transport-free
fades are wall-clock interpolators in the control graph, hundreds concurrent,
no audio engine involvement.

*Added in 0.8, at the author's direction (2026-10-03).* **A fade moves what its
target owns.** Besides the cue's level and its speed, a fade moves the target's
send levels, its EQ numbers and its plugin values. The moved values belong to the
run: they are not written into the cue, and they hold until the run ends. A fade
aimed at a DCA moves its trim, and the motorised DCA fader follows. A hand on that
fader takes over from the fade. The fade is edited in the foot panel. Whatever
already has a slider (the level, the speed, each send) is a slider there. **EQ...**
opens the EQ panel and each insert opens its plugin's own window, all on the fade.
Changing a value marks it as moved, and clearing its tick box removes it. Switches
are not faded, because a fade moves between two numbers. Namespace draft §26.

*Added in 0.8, at the author's direction (2026-10-19).* **A fade's panels show
what it changes on its target.** A fade gets the panels of whatever it is aimed
at, each showing the target with the fade's changes laid over it. A fade on a
sound or an aux gets the Mixer, the EQ and the FX chain. A fade on a video cue
gets the video cue's own Picture panel, with the frame drawn where the fade takes
the picture. That panel offers only what a fade can move: opacity, place, size,
turn, a movie's speed and a blur cue's blur. Each has a tick saying whether the
fade moves it. **Doh! puts a picture fade back** as it puts back a sound's. The
panel buttons sit in the foot panel's own head as well as at the top of the
inspector. Namespace draft §94.

*Added in 0.8, at the author's direction (2026-09-27).* **The first lane built
is a media cue's level lane** — a volume curve drawn over its waveform
(`media/levelLane`, `docs/godot-namespace-draft-0.1.md` §20). It lives on the
cue, and it runs on the **file's** clock, so a looping range hears the same
stretch of it on every pass and a jump or a scrub takes it along. Its decibels
are an **offset** on the cue's level — one more term beside the fades, the
hand's trim and the DCAs, never a second writer of the level. Media cues only:
a sampler clip and a kept take are media cues and have one; a live take is
tonight's and has none.

*Added in 0.8, at the author's direction (2026-09-28).* **A lane is recorded
from a fader, in latch** - the first automation mode built. Rec in the
waveform arms a cue's lane and the first fader touched on any surface is
taken for it; it flies to the curve's start value; Rec again (or the D700's
transport Rec) plays the cue with the fader following the lane, and from the
first touch the hand's level is heard and written, held after let-go, until
the pass stops - one pass, one step of undo (namespace draft §20.9).

*Added in 0.8, at the author's direction (2026-10-05).* **A send has a lane
too** - the second lane built, before an importer of Ableton Live sets that
needs it (namespace draft §28). It is `send/levelLane`: the level lane's text,
judge and file clock, an offset on that send's level, so a sound can travel
between the mixes while it plays and come back the same way on every pass of a
loop. Media cues only, one lane drawn at a time in the waveform editor.
Recording one from a fader is not built. *(Built the next day: the flip below
records the sends with the level.)*

*Added in 0.8, at the author's direction (2026-10-06).* **The faders flip to
one cue, and its level and its sends are recorded in one pass.** The waveform's
automation button flips every fader surface to the cue's mixer - its level,
then one fader per mix - each sitting where that number is heard; a strip's own
REC arms its lane, before or during the pass; one pass writes every lane ridden,
latched from its first touch, in one step of undo, and the faders stay flipped
until the window flips them back. It replaces taking one fader by touch
(namespace draft §34).

*Added in 0.8, at the author's direction (2026-12-18).* **A fader whose REC is
lit is recorded whenever its cue plays.** There is no pass to start: with the
faders flipped to a cue, playing it - from the waveform, by a GO, from a
surface - is the pass, an armed fader is written from its first touch, and the
cue stopping writes the curves, in one step of undo. No lane starts armed. The
faders given back while the cue plays keep what was ridden and leave the cue
playing. A REC that is not armed flashes slowly, mostly dark, and a surface's
screen says `unarmed`, `ARMED` or `WRITING`; the waveform's head row counts the
steps, and a card beside its automation switch gives them whole, for recording
a curve and for changing one by hand. It replaces the separate pass of
2026-10-06, after three sessions in which a recording could not be shown
(namespace draft §169).

*Added in 0.8, at the author's direction (2026-12-19).* **On a flipped strip
SELECT picks the curve the waveform draws**, and only that strip's SELECT is
lit: every flipped strip holds the one cue, so SELECT's aim (§3.16) was the
same press on all of them. Pressed again on a send's strip it goes to the
send's pan curve and back *(the second press is the implementer's, proposed)*.
The window's own picker says its choice the same way, `lane.show`, so the
light and the picture agree. **Send stays lit while the faders are the cue's
sends**, whatever the knobs show, and its press is the way back to their pans.
On a D700, whose lit keys cannot be told apart, the EQ key is the one left dark
on those pages *(the implementer's choice of which key, proposed)* (namespace
draft §169.7, BSS, BST, BSU).

*Added in 0.8, at the author's direction (2026-10-08).* **An OSC cue carries
curves.** Every number in its messages may follow a curve drawn, or recorded,
over the cue's own time - counted from the moment it begins sending - and the
curve holds the value itself, in the number's own units, never an offset. While
it plays, a value is sent again whenever it changes, at most once a tick, and the
last one holds when the curve ends; a cue may loop its curves until it is
stopped. A curve is recorded in latch from what moves the number: the device
itself, which reports it (asked with OSCQuery's LISTEN, or heard on Go.dot's
port), or a SpaceMouse for a value the device cannot report, which Go.dot then
sends as it moves (§3.16). One pass is one step of undo. The curves are drawn
one at a time in the foot panel, on the cue's own time; a top view of a
position is proposed (§6.9). Namespace draft §45.

*Added in 0.8, at the author's direction (2026-10-16).* **The one-shot lifetime
is a cart, and a binding moves a value.** A macro is not a list of commands: it
is a group in a cart (§3.5), whose cues - a start, a stop, a jump that branches
the show, an OSC message, a script - fire together or in sequence when the
group is fired out of order. The author: *"The binding could very well be a
branching into a non-linear system, it could be a plain macro, something the
sampler covers for media already only that an OSC or MIDI cue would need to be
triggered."* The two other lifetimes belong to **bindings**: a MIDI control or
an OSC address wired to a node and scaled into its range, live all evening when
the show's settings hold it, or for each run of a cue that holds it. A binding
writes where a hand would - the show when it is unlocked, the live layer under
the lock - picks up a motorless control's value before moving it, and may send
the value back to the control. A key or a note that runs a command, touch and
write, update-cue and the curve work below are later rounds. Namespace draft §74.

**Curve editor:** breakpoint lists with numeric entry, not only draggable
pixels.

**2D paths** are two paired lanes plus a dedicated view. A trajectory clip
speaking ADM-OSC, launchable and loopable, is the single most differentiating
feature in the product.

### 3.11 Closed-loop cues

*Amended in 0.8, at the author's direction (2026-09-10) — decision K,
`docs/godot-namespace-draft-0.1.md` §9.* Targets that can be asked describe
themselves, and a cue aimed at one is an **assertion with read-back**. Most
third-party targets cannot be asked, and a mount says which it is. Per-cue
wait: `none` / `sent` / `verified` (**default for own processors**); a
`verified` cue aimed at a mount that cannot be asked is refused when it is
written. *Amended 2026-12-27 (the author: "preserving the possibility to open and
fix is best"; namespace draft §202, BYS):* it was refused when the show was read
too; a show that holds one, its device changed since, opens with the cue marked,
and the cue fails at once if it is fired. *And 2026-12-28 (the author: "make paste
mark the cue instead of refusing"; §207, BZR):* so does a scene pasted with one in
it. Enables relative moves computed from
actual state, and failure visible in the list rather than discovered by ear.

*Added in 0.8, at the author's direction (2026-09-22).* A device may answer at
**several roots**, its `prefix` naming each with a space between. A DiGiCo S21
reached directly speaks `/channel/…` for every strip control, `/console/…` for
ping, pong and the channel counts, and `/digico/snapshots/fire` for snapshot
recall, with nothing above them — so it has no root to be mounted at, because
its addresses already start at one. Declaring it three times would be three
rows, three names and three message counts for one console; giving it one root
of Go.dot's invention would mean the address in the cue is not the address in
the manual somebody copied it from. A device that **describes itself** answers
at one, since its namespace is one tree and mounts in one place. *Amended
2026-10-10, with the device presets (§3.22; namespace draft §57, AFK):* a
described device's roots are its file's — a description whose root is `/`
mounts each of its first-level children as a root, so an X32's `/ch`, `/bus`
and `/dca`, or the S21's three roots, are one described device, and the address
in the cue is still the manual's.

*Added in 0.8, at the author's direction (2026-09-22).* A device that carries no
namespace description is **opaque**, and that is the ordinary case rather than a
degenerate one: what a show knows about a lighting desk is where it is and what
to send it. Nothing is published under an opaque device's prefix, a cue aimed
there is sent exactly as it was written with no coercion, and it can never be
asked — so `verified` against one is refused as it is written, and marked in a
show that holds one, by the same rule as a device that declares no read-back.

*Added in 0.8, at the author's direction (2026-10-08).* **An OSC cue sends
several messages, each with several values** - `/adm/obj/1/xyz` takes three - and
**all of a cue's messages go to one device**, the one its target menu names. A
device whose `rx` is on is **heard**: what it sends to Go.dot under its own
prefix is kept as what the device said, never taken as a write and sent back to
it, which it was until this date; another sender relaying to the device's
addresses is still forwarded. A device that runs an OSCQuery server is asked to
report the values a cue is recording (LISTEN), and only while it records.
Namespace draft §45.

### 3.12 Prepare / commit

Anticipation is a property of the **parameter**, not the cue. A value is
pre-sent only where it can be read back first, because a value nobody can
restore is a value nobody can revoke *(added in 0.8, at the author's direction,
2026-09-10 — Phase 4 close-out, `docs/godot-phase4-closeout-0.1.md` §1)*. Standby
auto-prepares; group headers extend the horizon from one row to a block. GO
carries only the perceptible commit. Jumping away rolls preparation back —
silently, guaranteed by the revocability rule. Row shows `idle / preparing /
armed-verified`.

*Amended 2026-10-09, at the author's direction* (namespace draft §48, AAM): **the row shows it in the
window as on the page** - a mark in a cell of its own beside the kind, for every cue got ready ahead,
a sound's as much as a picture's: getting ready, ready, partly ready, or missing, *missing* also in a
word, and what each means on hover. Why getting a cue ready failed is published beside its word
(`prepareError`: `media-missing`, `no-track`). A sound reads ready once the audio side has confirmed
its voice, not when the arm is asked (proposed, AAR).

Own processors may receive tick N+1 values during tick N as OSC bundles with
timetags, erasing network jitter. Third parties get plain send-on-change.

*Added in 0.8, at the author's direction (2026-10-08).* **A device may take its
messages in bundles** - its own setting, off by default: everything Go.dot sends
it in one tick leaves as one bundle, time-tagged "immediately", so values that
move together arrive together. The tick-ahead half above is still not built
(namespace draft §13.15, §45).

A generous prepare horizon is also what gives **Doh!** (§4.4, §3.32)
something to recover.

### 3.13 Non-linear rehearsal: the state solver

*Step 1 and the waypoint paragraphs amended in 0.8, at the author's direction
(2026-09-10) — PR 4.7 and decision R, `docs/godot-namespace-draft-0.1.md` §13.8
and §9.*

State at time *T* is **computed**, not replayed:

1. Walk forward through the list in one pass, accumulating the last writer of
   each parameter; evaluate at its end state, or partway if *T* lands inside a
   fade. Forward, because a backward walk cannot know it has finished until it
   has read the whole list; the state it computes is the same.
2. Reconstruct **what is running**, not only parameter values: run pointers,
   which member of which nested group would be active, and at what offset. A
   jump into the middle of a five-minute auto sequence lands with the right
   member playing at the right offset. Stop cues cancel prior starts, so the
   walk tracks cue lifetimes alongside last-writers.
3. **Diff against the world's actual state** (read-back) and send only what
   differs. A rehearsal jump is a minimal correction, not a shotgun blast.
4. Event-kind nodes are excluded (do not re-fire the pyro).

**Waypoints and solver work together, not instead of each other.** **Group
boundaries are structural waypoints**, and a completed group bounds only what it
started: its blocking footer has ended every run it began, so none of those can
be sounding at *T*. It bounds nothing about values, because what its cues wrote
is still there, so the last-writer pass always runs from the top of the list.
That is cheap: one map and one sweep.

There are no manual waypoints to author (decision R, 2026-09-07). The engine
keeps the list's own history of steps without being asked (the last sixty-four,
each a load-to-time target), and forcing a divergent world back into agreement
means picking a row from it. Structural waypoints live inside the solver.

Because footers are arbitrary and need not be inverses, jumping backwards past a
group **recomputes forward** from the top of the list; it does not unwind.

**Two pointers visible during a jump:** standby position and state position.
After a jump they agree; after a manual tweak they do not, and that divergence
is what the running view shows.

Dual-touch load-to-time (§3.17) is these two pointers, one per hand. *Not built, at the author's
direction (2026-10-17, namespace draft §75, ASN): the standby lands after the target, so a jump has one
place to set, and one finger sets it while a button makes it true.*

*Inside a timed chain the value half reads the members by their seconds, not by their rows; a MIDI cue's
state kinds are values and a note is an event; a curve or a fade the instant lands inside is partway and
goes on from there; a fade's trim is applied to the cue the jump seats (namespace draft §115, at the
author's direction, 2026-10-25).*

*And the jump is two gestures, as in QLab (namespace draft §117, at the author's direction, 2026-10-25):
Load to time makes the STANDBY cue ready at the second - the sounds armed where they would be, the scene
held, the values every cue before the second had set sent - and holds it, silent, scrubbable; GO plays
it from there and moves the pointer on. The solver is unchanged; the state position is where the hold is.*

### 3.14 Timecode

**Chase and generate**, both required. LTC and MTC.

**Open structural question:** the 50 Hz tick is derived from sample time, which
is clean when master. When chasing, tick indices must remain monotonic and the
derivation re-anchored without discontinuity. Specify before the transport is
written. *Answered 2026-10-12 (namespace draft §60, AII, the implementer's, the author's to
overrule): the tick never follows the code. Go.dot keeps its own clock, measures every incoming code
against it, and steers each chasing cue to match; nothing is re-anchored.*

**Generating** *(added in 0.8, at the author's direction, 2026-10-11; the mechanics are in the
namespace draft §59)*. The author: *"We can start with the outgoing timecode modes. These can be
cues for MTC, SMPTE LTC with their corresponding outputs in the show parameters (MIDI, Audio). These
new types of cues can be a choice among the +Audio and +MIDI commands."* A **timecode cue** generates
one or the other: MTC on a MIDI port, or LTC, a signal Go.dot draws itself, on an audio output. It is
made from the + midi list (MTC) or the + audio list (LTC). Chasing, and the question above, are a
later round.

- **The show says where, and at what rate.** The frame rate - one for the whole show, since the desk
  or the media server reading it is set to one - the MIDI port MTC leaves on and the output LTC plays
  on are show settings, on a tab of their own. A cue says only where its timecode starts and how long
  it runs (*the author's choice, 2026-10-11*).
- **It runs until it is stopped** - by Esc, a stop cue, or its group ending - and an optional length
  stops it by itself. Timecode locked to a song is a group that starts both: they start on the same
  sample (*the author's choice, 2026-10-11*).
- **A second timecode cue on the same output takes over.** The running one ends, and the receiver
  sees the code jump, as it would at a locate (*the author's choice, 2026-10-11*).
- **MTC is a device's, LTC is sound's** (§3.15): a backup that follows holds its MTC, and plays its
  own LTC, changed over downstream with the rest of its sound.

The implementer's calls, the author's to overrule, are listed in §6.9.

**Chasing** *(added in 0.8, at the author's direction, 2026-10-12; the mechanics are in the
namespace draft §60)*. The author: *"we have to make the timecode triggered cues ... more in line
with the other out of time triggered cues such as the sampler type to have specific time triggered
cues with LTC, MTC and wallclock triggering"*; *"The chasing would be either: jump (tiny crossfade),
catch up with varispeed and catch up with timestretching"*; *"Time triggered cues, can chase or free
run too. They can be included in the permanent section. They can be either audio, video or
timeline/automatic sequential groups."*

- **A time group** *(the author's choice, 2026-10-12)*: a group type beside the sampler. The group
  names its source - LTC coming in on an input, MTC on a MIDI port, or the wall clock - and each
  member the time it starts at. Members are sounds, pictures, timeline groups and automatic
  sequences. GO arms it and it stays armed until stopped, as a sampler bank does; in the Persistent
  section it stays armed all show. A member starts on the very sample the code reaches its time; the
  standby never moves.
- **Each member chases or free-runs, by its own method** *(the author's choice, 2026-10-12)*: free
  run, jump (with a short crossfade), catch up by varispeed, or catch up by timestretch.
- **When the code stops, chasers keep playing** as if free-running, and catch up when it returns
  *(the author's choice, 2026-10-12)*.
- **When the code jumps, chasers are re-seated and free runners are not** *(the author's choice,
  2026-10-12)*: chasers are put where the new time says, as load to time puts a scene; a free runner
  starts only when the code runs into its time.
- Incoming code is a device's (§3.15): a backup that follows keeps reading it but fires nothing of its
  own, and is locked to it the moment it takes over.

### 3.15 Redundancy

*Added in 0.8, at the author's direction (2026-10-11); the mechanics are in the namespace draft
§58.* A **main** machine and a **backup** machine, each holding its own copy of the show folder,
copied ahead by hand: sound and movie files never travel between them. Each plays sound and
picture to its own interfaces, and the changeover of sound and picture is the user's, on a console
or a matrix. Go.dot's part is the triggering and the devices: the author's words, *"we need the
triggering to stay in sync as best as possible between both computers. We need to mute network and
MIDI commands while the connection is alive so the target devices don't get twice the commands."*

- **The triggering stays in step.** The backup follows the main's stream - every command the main
  applied that came from outside the engine, with its arguments as applied - a fixed number of
  ticks after the main, so every gap between two commands is the main's own. What the engine
  decides by itself (a follow-on, a group's members, a sound reported started), each machine
  decides for itself from the same show and the same moment. The names the engine draws while a
  show runs are derived from what caused them, so both machines name a run alike.
- **The same sample.** While the two are linked, the main places every launch one tick further
  ahead than it otherwise would (the link's delay: one tick on an ordinary network, and said on
  screen if a network needs more), and the backup starts the sound on its own sample matching the
  main's, from a measured map between the two sound clocks. Within a long sound two interfaces on
  separate clocks drift apart; Go.dot measures and shows the drift, and one word clock for both
  interfaces is the cure. Correcting it by speed is *(proposed)*.
- **Network and MIDI commands go out once.** A backup that follows holds every byte meant for a
  device - OSC, its TCP connections (left closed), serial lines, MIDI (a control surface's port
  excepted: a surface is a client, not a device), the answers to a processor, the questions and
  keep-alives, a patch's own `[netsend]` - and a held send counts as sent, so the two machines'
  cues end alike. Video is never held: it is changed over downstream, as the sound is. The backup
  sends only once the link is lost.
- **The machine, not the show.** The role and the other machine's address are settings of the
  machine, never of the show (§4.10), so copying a show never copies a role. Both machines publish
  the pairing state as nodes, as everything else is published.
- **A command reaching the backup is passed on to the main** - its keyboard, a surface plugged into
  it, the web page, the remote app over the WebSocket - applied there, and comes back in the stream.
  What devices send (OSC over UDP, MIDI, serial), and time-of-day and timecode triggers, are the
  main's alone while the backup follows, so a trigger reaching both fires once.
- **The link lost:** the main keeps sending; the backup takes over after a timeout (a machine
  setting, one second unless changed) and sends from then on. A command it had passed on that the
  main never confirmed: Esc and double Esc are applied, everything else dropped (the rule of §6.2).
- **The link back.** A machine that has just started and runs nothing follows at once. Two machines
  that have each been running the show on their own, and find each other again, **both keep
  sending**, both say so in words, until an operator on either picks the one that keeps the show;
  the other follows (*the author's choice, 2026-10-11*). Taking over and handing over by hand, at a
  quiet moment, are commands.
- **Catching up.** On joining, and on demand, the follower seats itself at the main's position with
  load to time (§3.13): each list's standby, the running cues at their playheads, the live values. A
  summary from the main ten times a second says whether the two are in step, and what differs.
- **The same show.** At link-up the two compare a fingerprint of the show (leaving out each
  machine's own interface and port names, and the state file) and of every sound and movie; a
  difference is listed, and the main's show text, never its media, may be copied to the backup.

The rules that kept this cheap while it waited still hold, and are what it is built on: all engine
state mutation flows through one ordered, tick-indexed path, and the link is its second consumer as
replay is its third; sync intent and position, never derived runtime state; feedback is asymmetric:
a surface is driven by the machine it is plugged into, so a USB surface dies with its machine and the
tablet (or a surface on each machine) is the way through.

### 3.16 Control surfaces

Reference hardware: **Asparion D700 Rack** — 16 touch-sensitive 100 mm motor
faders (12-bit, 4000 steps), 17 RGB encoders with LED rings, 76 buttons,
optional D700S OLED (2 × 12 chars + 1 × 8, track number, metering).

**Vendor guidance (Patrick, Asparion):** for own development, use **MIDI**. The
device is Mackie-based with vendor extensions. The DAW scripts published on
their site may be used as code for own projects. They are considering the
suggested **demo mode** and **multiple-target** features.

→ **Mackie-first is now both the Linux-driven constraint and the vendor's own
recommendation.** OSC/MQTT run through the Asparion Connector, which does not
exist on Linux, Android or iOS.

*Amended 2026-09-10 — measured on the unit: `docs/godot-asparion-d700-protocol-0.1.md`,
with the byte-level recipe book in `docs/D700_CONTROL_GUIDE.md`.* **Everything
the D700 does is reachable over MIDI**, so its profile is **MIDI-only** and the
vendor HID interface stays out of it. Colour is note-on on channels 2, 3 and 4
at the element's own button note, 0–127 per component, by physical position,
with no provisioning and no pacing; the HID route wins one bit and needs the
surface provisioned. Only **17 elements carry RGB** — the 16 encoder surrounds
and the master dial. Faders and every other button are single-colour, so **a
strip's colour is its encoder's**. The display is **three rows per strip, 12 +
12 + 8 characters, plus a track-number field**, through Asparion's native
SysEx; MCU's `0x12` reaches two rows of 7 and is the compatibility path. The
firmware runs an **idle animation that takes the LEDs back** when nothing
drives them, so a profile re-asserts colour rather than painting it once.

**Abstraction:** *N* strips, each with optional fader+touch, encoder, buttons,
display; plus a transport (MCU / HUI / raw MIDI / OSC / HID). Bindings target
abstract strips; **device profiles** map them to hardware.

- **Device profile** = topology + protocol. Portable, machine-level, shareable,
  community-contributable. Lives in the repo.
- **Layout** = what strips point at in *this* show. Lives in the document.

**A Mackie or a D700 is one master section and any number of extensions**
*(added in 0.8, at the author's direction, 2026-12-19)*: eight faders on its own
port each, the extensions sharing the master's profile and settings — no mixing
the plain Mackie protocol and the D700's within one surface. A D700-Rack is a
master and one extension. Show settings lists the master on one line and each
extension on a line under it; the add menu offers a profile's master section until
the show has one, then its extension, and deleting the master takes its extensions
with it. Adding an extension brings the strips its faders need; taking one away
keeps them. Namespace draft §172.

Implementation order: **to be decided with the D700 in hand.** An earlier draft
said HUI first, on the argument that HUI is grotesque enough to expose any place
where the abstraction is secretly MCU-shaped. That predates the vendor's
Mackie-with-extensions answer and the fact that HUI lacks master volume on this
device. Mackie is the documented, vendor-recommended path; whether HUI is still
worth doing *first* as an abstraction stress test, or later as a compatibility
profile, is an open question for the first week with the hardware.

**Required from day one:** change-origin tagging (echo suppression) and touch
state gating outbound updates — now general engine concerns, not surface
concerns, since tablet and desktop also write the same nodes. Standing test
case: two surfaces on different protocols bound to the same node.

*Amended 2026-09-10.* **Touch is necessary, not sufficient.** On the D700,
faders beside buttons register real touches when the operator reaches past
them — 58 of 81 touch events in one capture landed within 150 ms of a nearby
button press — so gating on touch alone freezes those faders whenever somebody
reaches for the master section. *(proposed)* A touch counts as a human
adjusting only once the position has moved past the hysteresis §3.9a already
needs, and the engine resends its value on release either way. §3.9a's
fader-stop is unaffected: it keys on the release at −∞, and a touch alone moves
nothing.

**Strip allocation:** pinning is first-class. Pinned strips never reassign;
unpinned follow the show; the display always says which.

#### Endpoint classes

Four, not one — this drops in a whole family of devices without special-casing
*(the fourth added 2026-09-07)*:

| Class | Example | Semantics |
|---|---|---|
| **absolute** | motor fader | position is value; soft takeover / touch |
| **relative** | endless encoder | increments |
| **rate** | SpaceMouse, spring-centred joystick, pedal | deflection is rate of change; deadzone; defined behaviour on release mid-deflection |
| **gate** | pad, key, MIDI note, Stream Deck tile | press and release; optionally a value at press, which is what velocity is, and whether anything maps it is a per-clip mapping defaulting to none. ~~No pressure,~~ no XY: the MPE-like Sampler in WFS-DIY is deliberately not reproduced here (§3.27). *Pressure amended 2026-09-23, below the table* |

*Amended in 0.8, at the author's direction (2026-09-23) — decision AA,
`docs/godot-namespace-draft-0.1.md` §9.* **A gate may carry pressure, as a
per-clip mapping that rides the level while the pad is held, off by default.**
Velocity sets the level a clip starts at — a floor at velocity one, 0 dB at 127,
a straight line in dB between — and pressure moves the same trim a fader would
move, on the same scale, for as long as the pad is down. A pressure of nought is
ignored, so a pad that falls to nought after the hit does not pull the sound
down. In the author's words, *a pad is a fader without a motor*. What stays out
is the rest of what the struck words were written against, WFS-DIY's MPE-shaped
Sampler: XY, and per-note pitch. One of that Sampler's mappings, the level one,
comes in; the instrument does not.

*Amended in 0.8, at the author's direction (2026-09-25).* **A strip's level is
its fader's, and its rotary does not repeat it.** *"The rotaries don't have to
move with the faders. It's either or. We'll find other uses for the rotaries."*
Until this date an encoder detent was half a decibel on the strip's target and
the LED ring drew the fader's level. Now a turn writes nothing and the ring is
dark. The encoders (the *relative* class above) wait for a use of their own;
the per-cue EQ and plugin pages of `docs/godot-surface-pages-draft-0.1.md` are
the candidate.

*Amended in 0.8, at the author's direction (2026-09-25, later the same day).*
**The rotaries' use is a cue's EQ and its sends.** SELECT on a sample strip
aims them at its cue; so does a click on a running cue's name in the window,
and nothing else does - the cue list's pick does not move them. **EQ** puts
the aimed cue's EQ on the rotaries in the author's order, sixteen controls: the
high-pass's frequency, band one's shape, frequency, gain and width, band two's
frequency, gain and width, band three's, band four's shape, frequency, gain and
width, and the low-pass's frequency. Sixteen rotaries show them at once; eight
show the first eight, and a second press the rest. **Send** puts its send
levels on them, one a mix channel, paging the same way. A further press after
the last page, or `*` at any time, returns the surface to its own page. A turn
writes the cue's row (one undo step per control per hand); a press switches -
the filters on their frequency, a band on its gain, a send on its own rotary -
and a shape's press moves it between its peak and its shelf. Each rotary wears
its band's colour, dimmed while the band is out, its ring stands at the value,
and the screen names the control and says its value, with "off" beside a band
that is out. A page button with more than one page blinks once, twice... every
second and a half to say which. While a surface adjusts a cue, the window shows
that cue's EQ panel or send mixer at its foot. Edits reach a sample that is
not playing. Each EQ band and each send gained its own saved switch for this,
so off keeps the number. How a locked show takes these edits is §3.27's.

A 6DOF controller driving a WFS source position is better than two faders —
three axes plus orientation is what the parameter actually is.

*Added in 0.8, at the author's direction (2026-10-08).* **The SpaceMouse is the
first rate endpoint built**, recording an OSC cue's curves (§3.10). Each curve
picks the movement that drives it - one of the puck's three pushes, two tilts or
its twist - how fast it goes at a full push, and which way round, saved with the
show. A push past the dead zone moves the number and is written; letting go in
the middle of a push holds it where it is. Go.dot holds the puck only while such
a curve is armed, and never closes 3Dconnexion's driver without asking.
Namespace draft §45.

#### Display as a renderable

The engine produces a **bounded field vocabulary** — cue number, short name,
owning cue, value, mode, state, group, colour, meter, timbre (§3.30). Each
profile renders what
it can:

- **text cells** — MCU scribble SysEx, two rows of 7 per strip; the D700's
  native display, 12 + 12 + 8 and a track number
- **bitmap tiles** — Stream Deck (std, XL, +, +XL) over HID
- **vector clients** — tablet, desktop

The **layout chooses which fields go on which line, per strip**; the user
decides what makes sense rather than having a fixed scheme imposed. Bounded
vocabulary keeps this from becoming an infinite UX surface and lets it degrade
sanely onto 7-character scribble strips.

**Authored short names (7 chars), never auto-truncation.** Colour is never the
sole carrier — colourblind technicians, blue worklight.

Stream Deck has no touch sense and no motors: it is a **triggering and
state-display surface**, not a binding surface. Same abstraction, different role;
the layout model knows the difference. Natural fit: one running item per tile,
kill on press.

*As built (2026-10-19, namespace draft §95):* every model, over HID, Go.dot drawing
every key and Elgato's app closed. The author split the role by model: **a deck of
keys is for carts and show control** - one cart's cues from the top left, a sampler
group's members a key each, pressed as the tablet's Cart tab presses them, and, when
switched on (off by default), GO, Esc, Doh! and the standby's arrows at the end of
the last row - and **the Stream Deck+ is for the dials**, the D700's Send, EQ, FX and
Loop pages on the aimed cue, its strip showing what each dial turns. So the
Stream Deck+ is the parameter surface this paragraph says a Stream Deck is not. A
running item per tile, killed on press, is not built: a cart's pad shows whether its
cue is going, and pressed again it does what pressing that cue again does - a sampler
member what its `secondPress` says, any other cue fired once more.

### 3.17 Tablet and multitouch

**Desktop UI layout is deliberately undesigned at this stage.** Tabs, collapsible
sections and pane arrangement will be decided once the workflow is clear, with
one explicit aim: **not a QLab copycat.** The cue list row conventions are kept
(§3.5); the surrounding layout is not.

The tablet is a **second surface, not a second screen**, and does not replace
faders except temporarily (walking the house, testing).

Roles:

- **running pane** — kill, advance, prune round pills, drag playheads. Putting
  all runtime action here lets the cue list scroll freely while the show
  continues, and avoids the wrong-object problem (a cue list row is a *cue*; the
  thing you kill is one of its instances).
- **video mapping at the projection surface** — walk to the wall instead of
  buying binoculars. Requires nothing new: surface geometry, corner pins and
  opacity are ordinary tree nodes, so this is a view.
- **parameter adjustment while walking the house**
- **remote triggering** for a designer sitting away from the console
- **redundancy path** — renders the full surface layout so losing the D700 is a
  downgrade in feel, not capability

Multitouch principles:

- Touch is good for **discrete, deliberate** actions; hardware is for
  **eyes-free** riding. The split is looking-vs-not-looking, not coarse-vs-fine.
- **Precision is a function of gesture geometry, not of a mode.** Radial gain
  (Soundcraft pattern): distance from a rotary's centre multiplies angular
  precision. Linear equivalent: displacement along a fader's axis is the value,
  displacement across it is the divisor.
  - **relative from touch-down, never absolute** — the control does not jump to
    where you touched; soft takeover by construction
  - **continuous ratio**, no discontinuity as radius changes mid-gesture
- **Dual-touch load-to-time**: one finger holds the anchor, the other sets the
  target — the two solver pointers, one per hand, with the solve running live so
  the operator sees the result before committing. *Not built, at the author's
  direction (2026-10-17, namespace draft §75, ASN), after a look: one finger
  already moves the aim with the cross-axis gain while the solve runs live, and
  the load is a button of its own, which is the look before the leap the second
  hand was for.*
- Accidental contact is real (a forearm on a screen in the dark). In show mode,
  destructive targets want a deliberate gesture — swipe-to-kill beats a 9 mm
  (X).
- **Every gesture has a non-gestural equivalent** (§3.2).
- Wifi loss must leave the pane **visibly stale**, never silently frozen, and
  any in-flight adjustment lands on a defined value.

**Several fingers on the desktop window** *(added 2026-10-31, at the author's
direction; namespace draft §125, BEZ-BFI)*. Where two hands make sense - a cart
shown as pads, the desk (Show › Surfaces), the send and fade mixers, the Stream
Deck picture - every finger holds its own control, and a control held by one
finger refuses another. The mouse and the fingers take turns on a control. Two
hands moving at once are one undo step. A finger on a fader follows the cross-axis
rule above. Windows gives each finger to the window under it; on macOS Go.dot reads
a USB touch panel itself, through spatcore, with a change of Go.dot's own to JUCE;
on Linux JUCE 9's XInput touch gives each finger to the window, and GNOME Shell's own touch gestures are held while Go.dot is open, through an extension spatcore shares with WFS-DIY *(amended in 0.8, 2026-11-02: the move to JUCE 9, §3.25)*. Programs sharing one panel on a Mac agree on which
of them moves the cursor *(proposed, a spatcore change)*. The rest of the window
stays a one-pointer interface.

#### How the tablet client is delivered *(amended in 0.8)*

**A web client is the primary surface, and a native companion is an optional
addition on top of it — not an alternative to it.**

*Amended in 0.8, at the author's direction (2026-09-10) — decision V,
`docs/godot-namespace-draft-0.1.md` §9.* The web client (ES modules over
OSCQuery + WebSocket, served by the engine and editable while a show runs) is
what makes the tablet a *genuine* fallback: no install, no store relationship,
and it reaches the iPad in the house, an Android tablet, and a browser on the
booth machine from one codebase. It also inherits §3.22: because the engine
speaks OSCQuery and OSCQuery **describes itself**, the client discovers the
namespace rather than shipping a copy of it. WFS-DIY's Android remote needs a
hand-maintained parameter table on both sides; Go.dot's client does not, and
cannot drift from the engine.

What a native companion buys is **resume latency**, and it is a real operational
benefit rather than a technical nicety:

- A suspended native app is still resident. Swiping to it restores the surface
  **immediately**, with its state intact; only the socket has to re-establish.
- A backgrounded browser tab may be **discarded** under memory pressure and then
  has to reload the page, re-render and re-subscribe. The operator reaching for
  the tablet mid-cue is the exact moment that cost is least affordable.

So the pane is never *silently* wrong either way — but "swipe and it is there"
and "swipe and it is loading" are different instruments in a show.

Background persistence is a separate property from resume latency, and it splits
by platform rather than by technology:

| surface | resident in the background? |
|---|---|
| **Android** | **Yes** — a foreground service holds the connection open, so the client is never stale at all. WFS-DIY does exactly this. |
| **iOS** | **No**, native or web. Background execution is limited to declared modes (audio, VoIP, location, BLE); a general network listener is not among them. A native app still wins on resume, but nothing keeps it live. |
| **Desktop browser** | **Yes** — desktop browsers do not suspend tabs the way mobile does, so the booth panel is unaffected. |

Two consequences for the design, and neither is a change of direction:

- The **web client remains primary** and must be complete on its own. It is the
  redundancy path (§3.5), and a redundancy path that requires an installed app is
  not one.
- **"Visibly stale" is not a weakness to be engineered away.** On iOS it is the
  only truthful behaviour available, so the design goal is a *fast and honest
  resume* — re-subscribe promptly, show connection state plainly, and land
  in-flight adjustments on a defined value — rather than a pretence of
  continuity. On Android a companion can remove the staleness entirely; that is a
  bonus on one platform, not the baseline the others are held to.

*Amended in 0.8, at the author's direction (2026-10-15) — namespace draft §68,
ANL-ANW.* **The Android companion is built**, in a repository of its own
(`github.com/pob31/go.dot-remote`). It talks to the engine over the same
WebSocket as the page, never the UDP port, so a backup passes its commands on to
the main (§3.15); Go.dot sends it one bundle a tick of everything that changed,
so it holds the whole state in the background and is live the moment it is
looked at. It is pointed at a machine by a typed address and port — no discovery,
against the recommendation. It may adjust levels, sends, EQ, DCAs, waits, speed,
the on/off switches, flags, notes and a mapping's mesh, and never the shape of
the cue list. The desk can ask it to show itself (WFS-DIY's *find my device*).
The web client stays primary and complete on its own.

*Amended in 0.8, at the author's direction (2026-10-16), after a day with it on his
tablet: "Everything I tested so far works flawlessly."* What the companion is, as
built (go.dot-remote 0.1.4):
- **Always on screen**: GO, Doh! and PANIC (two presses within 0.75 s are the
  double Esc), the current cue and the next with as many lines of its notes as
  GO's height holds, the standby arrows, the lock and this tablet's refusals in
  words. The connections are marks at the end of the tab bar, each with its own
  colour and shape (§4.8); one tap opens them. Android's own bars are hidden.
- **Tabs**: Cues (the inspector the author allowed), Running (kill, stop, advance,
  prune, scrub, trims), Surface (the show's surfaces, a D700 that is not plugged in
  working from the tablet, or a fader per DCA; EQ and Send pages), Mapping (warps
  and zones, Identify, and a **grid on the projector** bent by the warp - added the
  same day on the desktop's warp editor too, namespace draft §68, ANX), Script
  (Choufleur's page, §3.23), Connections (main and backup, find, Choufleur and its
  wrist buzzer, Quit).
- **Under the lock** a cue's own level stays locked; the tablet rides levels with a
  run's or a DCA's trim, and EQ and sends ride live.
- **Find**: the screen and the camera light flash, the alarm sounds - raised from
  silence for the time it rings - and the tablet vibrates until touched.
- **Quit** unlinks everything and stops the background service; the next launch
  links the same computers again.
- English and French, following the tablet's language.

*Amended in 0.8, at the author's direction (2026-10-17): "Take example on the tablet app."* The web
client takes the remote's gestures onto its own panes (namespace draft §75): PANIC and Doh! always on
screen, a run swiped away to kill it and tapped for its stops, pills to skip, a playhead dragged
relative from the finger with cross-axis gain, a long press for a cue's Fire now, Park and Flag, a
*Pick several* switch instead of modifier keys, numbers dragged from where they are and held as a
fader is - and, for a mouse, the same gestures. Two-finger load-to-time was looked at the same day and
not taken (ASN, above); the aim's slider reaches the whole of the cue it is aimed at instead of a minute.

Modifier vocabulary is **deferred until the needs are clear**, then designed
once across desktop, tablet and hardware together — two of the three have no
keyboard, so per-feature decisions produce shift-clicks with no touch
equivalent.

### 3.18 Plugin hosting and the live rack

**VST3 / AU / LV2** — all three. JUCE covers VST3 and AU natively and LV2 since
JUCE 7, which is what makes the Linux target real. Rewriting everyone's relied-on
plugins is not an option.

A **built-in plugin set** covers basic needs and runs in-process, since it obeys
the audio-thread constraint (§4.2).

A **low-latency live plugin rack** for processing live input, so a second app
(LiveProfessor and similar) is not needed. This is the reason such apps are
separate processes: when a plugin dies, the show survives. Therefore:

- **Third-party plugins are hosted out-of-process by default**, with an opt-in
  to inline.
- **Synchronous** cross-process: shared-memory buffers, audio thread signals the
  plugin process and waits with a **hard deadline**. In time → zero added
  latency. Missed → last buffer or silence, **strip marked failed** —
  and marking it failed must *stop calling the proxy*, not merely annotate the
  UI; see the amendment below. Degradation instead of dropout.
- **Plugin scanning is always out-of-process** — that is where most plugin
  crashes actually happen, and a rescan taking down the app during a get-in is
  the classic failure.
- **PDC works for playback and cannot work for live input.** You can align,
  never recover. The rack has a stated latency budget and a plugin that blows it
  must say so loudly rather than smear timing silently.

Also: **crude timeline groups** for simple editing (topping and tailing media).

*Amended in 0.8 — `docs/spikes/spike07-proxy-plugin.md`.* The architecture above
is **feasible, and the healthy-case cost is negligible.** A custom Tracktion
plugin type wrapping a shared-memory round trip to a second process measured
**0.9 µs at p50** — three hundredths of one percent of a 128-frame block at
48 kHz — with zero missed deadlines, and playback survived the child process
being killed mid-run, degrading to passthrough exactly as described.

The wait is a **bounded spin on a lock-free atomic**, which is the only shape
that satisfies §4.2: a condition variable, semaphore or sleep all enter the
kernel. No allocation, no lock, no exception, no syscall — the sole concession is
reading a clock once every sixty-four spins. So §3.18 and §4.2 do not collide,
which was the open risk.

**The deadline is the price of failure, not of success**, and this is what the
"stated latency budget" below has to account for. The healthy round trip costs
0.9 µs *whatever the deadline is*; a **dead** child costs the **full deadline on
every block, indefinitely**, because nothing in the mechanism notices it has
died:

| deadline | cost per block while healthy | cost per block once dead |
|---|---|---|
| 100 µs | 0.9 µs | 3.8 % of the block |
| 250 µs | 0.9 µs | 9.4 % |
| 500 µs | 0.9 µs | 18.8 % |

Five failed strips at 500 µs consume the entire block. Hence the requirement
added above: **"strip marked failed" must disable the call**, or one crashed
plugin quietly eats the audio budget of the whole show. And the budget is
properly stated as *deadline × maximum simultaneously-failed strips*, not as a
single number.

*Amended in 0.8, at the author's direction (2026-11-18); the mechanics are the namespace draft's §133.*
**A media cue's plugin chain is its own.** Its inserts are the plugins somebody put on that cue and no other,
in the order that cue has them, eight at most; a plugin comes off one cue without touching another. The
plugins are loaded in the background as the show opens, those the cues nearest the standby play through asked
for first, and a plugin put on a cue needs no rebuilt graph. A plugin's copies are **pooled**: a few of each,
lent to a voice for the cue that plays through it with that cue's whole state, never one a voice - a spike
with a convolution reverb measured 235 MB a copy and 3.9 GB for one reverb on sixteen voices
(`docs/spikes/spike08-plugin-copies.md`). **In show mode a GO waits for the standby's plugins**: refused and
said while one of them is still coming up, and a cue fired from elsewhere waits for its own; unlocked, a GO
goes and the launch is late by the load. A mic cue's and an aux's chain stay their rack channel's.

#### Rack channels are slots *(added 2026-09-07)*

The rack is a **pool of channels declared at load** — so many of each width
class, **mono→mono, mono→stereo, stereo→stereo** (stereo→mono is deliberately
absent; wider comes later) — each with its plugin chain, exactly as `@tracks`
declares polyphony. A cue **claims** a channel through §3.9e's allocator and
writes **coefficients and plugin parameters**; it never inserts a plugin or
changes a send's bus. The pool is forced by the engine, not chosen: a plugin
chain and an aux bus number are structural, and Tracktion restarts playback
when either changes, while a send level is a parameter (`tracktion_Edit.cpp`,
the tree watcher). Sends are therefore the same coefficient trick as the cue
output stage, and Go.dot's rack channels are plain tracks with a plugin list,
**never Tracktion Racks**, whose own enable is structural.

Each channel is declared **shared** or **exclusive** (§3.9e): a reverb is a bus
with a chain, a per-source insert is a slot.

*Added in 0.8, at the author's direction (2026-10-19); the mechanics are the namespace draft's §93.*
**A shared channel is an aux.** Its input is the sum of the sends aimed at it - by media cues, mic
cues and other auxes - rather than a microphone, and it holds a sound of its own: a level, a direct
out, sends and routes, an EQ and its chain's plugin values, the rows a mic cue carries. **The show
holds them, and fades move them for the night** (`fade/aux`); no cue has to run for an aux to sound.
Any aux may send into any aux: a path down the rack's list is heard in the same audio block, a path
back up it - a loop - one block later. A send into an aux that cannot take it is silent and says so;
the cue plays everywhere else. Esc lets the tails ring out through an aux; a double Esc shuts every
aux and lets tonight's values go, and the next GO opens them at the show's values. The import of a
Live set makes each FX return an aux, its third-party plugins carried with their state.

**Bypass does not rebuild the graph, and the price of a stack is latency, not
CPU.** Verified against the pinned engine, 2026-09-07:

- enabling or disabling an ordinary plugin restarts nothing — the watcher does
  so only when the engine behaviour asks for bypassed plugins to be removed from
  the graph, and the default says no;
- a disabled plugin costs nothing per block on the node's fast path, which every
  built-in and every zero-latency external plugin takes; a disabled external
  plugin that declares latency keeps a delay line running instead, so a
  channel's timing does not jump when it is toggled;
- re-enabling resets the plugin, so a reverb returns without a stale tail.

So a channel may hold a **stack of candidate plugins, all bypassed, and a cue
enables the ones it wants** *(proposed)* — unlimited possibilities without a
rebuild. What it costs: memory and instantiation at load for every instance; a
process per third-party plugin under the out-of-process default; and, because
the bypassed delay line keeps timing constant, **a channel's latency is the sum
of every plugin in its stack whether on or off**. For playback effects that is a
number Go.dot reads and compensates in prepare; for the live rack it is the
budget itself. *(Corrected 2026-09-26 for the voice inserts as built: the number
is read and shown - "sounds 21 ms late through its inserts" - and never
compensated; PDC is off and a cue is not started early for it. See below.)* The summed latency is shown at the moment somebody adds a plugin
to a channel, never discovered on the night.

Choosing the deadline follows from the same table — the smallest value that
misses nothing while healthy, since that value is also what a failure costs. On
the development machine 100 µs already missed occasionally and 250 µs did not.

Two things the probe deliberately did not cover: the child applies a gain rather
than hosting a real plugin, so the figures are the *transport*, not the
processing; and on Apple Silicon a sandbox would additionally need the **child
process** inside the audio workgroup, which is the problem Apple designed
workgroups for and is separate work.

*Amended in 0.8, at the author's direction (2026-09-23) — decisions AD, AE and
AF, `docs/godot-namespace-draft-0.1.md` §9 and §17.* Three of this section's
questions are answered, and the answers pull most of Phase 9 forward as Phase
9a:

- **The bypassed stack is a yes, on the voice tracks.** The show declares a
  **plugin set** as `Show/Audio/@tracks` declares polyphony; every voice
  carries the whole set, each plugin instantiated when the show opens and
  bypassed; a media cue says which of the set it switches in and carries its
  own parameter values, applied at arm and written live while it sounds. The
  cost is N × P instances (M34, §6.11) and a set fixed at open. Rack channels
  as the paragraph above draws them — a cue claiming a channel with a chain —
  stay for the live-input rack of Phase 9b; nothing about them is withdrawn.
- **The built-in set begins with an EQ of Go.dot's own** on every voice —
  high-pass, low-pass, four parametric bands — written from the tick thread
  through atomics as the cue's level is, with no message-thread handover and
  no lock; its settings are nineteen rows on the media cue.
- **The proxy comes first.** Third-party plugins are hosted out of process
  from the first VST insert, not after an in-process interim: one child per
  plugin of the set hosting one instance per voice, the deadline the smaller of
  250 µs and a quarter of the block, a strip failed after eight consecutive
  misses and then never called, one automatic relaunch. And because a plugin
  behind the proxy has no Tracktion parameter at all, its parameters travel
  tick thread → shared memory → child: §3.4's message-thread handover applies
  only to a plugin hosted inline, which Phase 9a does not build.

*Amended in 0.8, at the author's direction (2026-09-25) — decisions AH and AI,
`docs/godot-namespace-draft-0.1.md` §17.13, overriding this section's earlier
"no editor":*

- **A plugin's own window, in a process of its own.** The desktop shows a media
  cue's signal chain at its foot - the EQ, then the set, then out - and *Edit…*
  on a plugin opens that plugin's native window in an **editing helper**: a
  separate process with its own copy of the plugin, never in the audio path, so
  a crash in a plugin's window takes down a window and never a voice. The window
  **follows the pick**, greys when the picked cue does not have the insert, and
  what it moves is written to the cue as ordinary `node.set`s - saved, undoable,
  heard within two ticks. Space and Esc pressed in it come back to Go.dot.
- **The whole state of a plugin is kept per cue**, not only its parameters: what
  its window changes that is not a parameter is saved as a content-addressed
  file under the bundle's `plugins/`, named on the cue's insert by `fx.capture`
  with every parameter's value, automatically a moment after the hand stops -
  **the turn and its state one Undo**. It is loaded onto the voice at the arm and
  the cue does not launch until it is in: a cue in standby is always ready, and a
  cue fired cold is late by the load rather than wrong. The cost is stated in
  §17.13 and measured by M35 (§6.11).

*Amended in 0.8, at the author's direction (2026-09-26) — decisions AQ-AY,
`docs/godot-namespace-draft-0.1.md` §17.15.* Plugin hosting finished for the
voice inserts, in three decisions and what they pulled after them:

- **All three formats are built.** VST3 and LV2 on every platform, AU on macOS
  (AUv2; AUv3 is refused, with a sentence, and `.aupreset` files are not read -
  a cue's whole saved state does their work). Each plugin's child registers only
  its own format.
- **The app scans.** Show settings, Plugins, has a Scan button - every format or
  one, and a folder of one's own - running the same out-of-process scan as the
  command line: a plugin that does not answer in thirty seconds is skipped and
  listed, each with Retry; the progress is said in words; nothing scans by
  itself, and a locked show refuses. The machine's list lives in a file of
  Go.dot's own that only the scan writes, and every session reads it, whatever
  its audio. A plugin added to the set mid-session says so, and **Load now**
  rebuilds the graph with the set as it stands (§3.25).
- **A plugin can make a mono cue stereo.** A mono cue through a stereo reverb is
  fed into both of its inputs and comes out with both of its sides; where it is
  sent somewhere with room for two sides it plays them apart, where there is
  room for one they are summed at a half each; a cue is never made narrower than
  its file, and with the insert switched out it sounds exactly as before.
- **A plugin's buses are asked, not assumed.** The voice's width, then stereo,
  then mono in and stereo out, then mono - never every bus switched on without a
  word; a sidechain is fed silence, unless a key is picked for it (below,
  2026-11-22). A cue wider than a plugin takes passes it
  dry, whole, and the insert says why - never half wet.

*Amended in 0.8, at the author's direction (2026-09-26) — decisions BW, BX, BY, CE and CG, and
the implementer's calls CH to CP, `docs/godot-namespace-draft-0.1.md` §18.* The live rack, drawn
before it is built (devplan Phase 9b):

- **A live input is a cue — a mic cue**, QLab's word for any input, a microphone or a line. It
  names an input and a rack channel; GO opens the input through the channel with the cue's level
  and fade-in, EQ, inserts, outputs and sends; it runs until a stop, Esc, a fade that stops or its
  group's footer ends it, and one that must run all show sits in the persistent section (§3.29).
  LiveProfessor's shape — standing channels passing sound whenever the show is open — was offered
  and declined: the persistent section already gives a mic cue that behaviour.
- **Rack channels are named, each with its own chain**, as this section drew them on 2026-09-07: a
  name, a width class, and plugins of its own, loaded when the show opens and switched off; a mic
  cue switches in what it wants and carries its values and whole state, as a media cue does on a
  voice. Each channel is a track of its own beside the voices, so a live input never waits behind
  playback. **A cue wanting a channel another holds waits and says so**: to move a sounding
  microphone to new processing without a gap, give it a second channel on the same input and
  crossfade — an input is not a slot, and two channels may read it.
- **The show names its inputs** as it names its outputs, each with a meter whether or not a cue
  listens; the input patch maps them to hardware as it did.
- **The input reaches the channel through a stage of Go.dot's own**, in the same block it arrives:
  nothing adds a block. Tracktion's own input devices are not used — they take locks and allocate
  on the audio thread (§4.2).
- **The rack's plugins are hosted as the set's are**, out of process, one child per distinct plugin
  and preset across the rack; a plugin that dies leaves every channel that has it silent until it is
  back, and says which (the amendment below; *dry* as first drawn).
- **The latency budget is five milliseconds of plugins**, a setting of the show. The whole delay from
  the microphone to the output — the interface's own, both ways, and what the switched-in plugins
  declare — is always said in words, and going over is said on the cue, the channel and the plugin
  that did it; never refused, never compensated. *Corrected for the proxy:* the paragraph above
  says a channel's latency is its whole stack's, on or off, because Tracktion's own bypass keeps a
  delay line running. The proxy keeps none for a plugin that is out, so a channel's delay is what
  is switched in, and it moves when a latent plugin is switched.
- **A stopped mic cue rings out**: its input shut, its plugins' tail heard until the channel is
  quiet, ten seconds at most, then the channel is free. A double Esc cuts it at once and leaves it
  silent, never dry (§4.4).
- **Live sampling** — a recorder on a rack channel, between plugins before it and after it — is
  §3.31.

*Amended in 0.8, at the author's direction (2026-09-26) — decisions CU and CV, and the implementer's
call CW, `docs/godot-namespace-draft-0.1.md` §18.13.* **A plugin that cannot play a cue leaves it
silent, never dry.** This section's first answer was "last buffer or silence"; spike 07 and Phase 9a
built a passthrough instead, and the author withdrew it: a plugin's dry side can be much louder than
its output and in the wrong place — a wet-only reverb's dry side is the original signal, a second out
of step — where a hole is only a hole.

- **A failed plugin** — its child dead, or eight blocks late in a row — leaves every voice and
  channel that has it switched in silent, and says so: *"… Vox 1 is silent until it is back"*. The
  cue runs on silently. The relaunch two seconds later gives each voice back the whole state it held,
  and once the new child holds it the voice fades back in **where the cue has got to**, not from its
  start. The state that was loading when the child died is not sent again — it may be what killed
  it — and one asked for while the plugin was down is sent instead of the one held. A relaunch that
  fails again stays silent until `plugin.restart`, and says so.
- **A single late block** is silent from where it failed, over a one-millisecond fade from the last
  sample the plugin gave back, and the next block answered fades in over the same: a dip, never a
  click, never dry.
- **A plugin this machine does not have, or one still loading**, is silent the same way for a cue
  that switches it in, and the cue's foot says *"this cue is silent while it has it switched in"* —
  found at the soundcheck, and the insert switched out to hear the cue plain *(implementer's call
  CW: the same rule; overrule at review)*.
- **A cue wider than a plugin takes still passes it dry, whole**: that is a configuration, said on
  the insert when it is made, and not a failure.

*Amended in 0.8, at the author's direction (2026-11-20) - decisions BHB to BHG,
`docs/godot-namespace-draft-0.1.md` §139; `docs/spikes/spike09-plugin-allowance.md`.* The **hard
deadline** of this section was set from a gain's round trip, the smaller of 250 µs and a quarter of
the block whatever the buffer, and no real plugin had been run under it at the buffer a Mac opens
with. A convolution reverb needs nearly three times that of a 512-sample block; a tester's inserts
"sounded distorted", and on the same class of Mac the reverb was late for every block and failed.
The author's ruling: **a plugin's time comes from the buffer, and no latency is added.**

- **The allowance.** A plugin may take three tenths of the block period to answer, and every wait
  in one device callback ends six tenths of the period after the callback began: plugins that
  cannot keep up are muted, each for its own block, and the interface is still answered in time.
  The old rule is the least any lane is given. *In time → zero added latency* stands.
- **Late is said.** A plugin that is not keeping up says so while it is not - on the Plugins page,
  on every cue through it, on the cue's FX strip - and in the log, once when a spell of late
  blocks begins and once when it ends. A late block is still silent over the quick fade, never
  dry.
- **Failed takes longer than a hiccup.** Eight late blocks in a row *and* a tenth of a second; a
  block cut short because other plugins had used the callback's time is said and not counted
  toward it.
- **A reset is not a block's work.** It is made apart from the answering, the insert silent until
  it is - or, for an insert switched in under a sounding cue, passing as it did while it was out -
  and a launch waits for it as for a cue's state.
- **The plugin's process does not spin.** It was *one core per plugin*, and on a Mac the spin
  itself made it late one block in fifteen. It naps a tenth of a millisecond between requests,
  except on Windows, where the spin is not punished and a nap that short cannot be had; and a
  plugin whose cue is over and whose tail has rung out is not asked again until sound arrives.

The table of this section's first amendment (what a missed deadline costs the audio thread) reads
differently now: a late block costs the lane's cap and not 250 µs, the callback's share bounds the
sum, and a failed strip is still never called.

*Amended in 0.8, at the author's direction (2026-11-20) - decisions BHH to BHK,
`docs/godot-namespace-draft-0.1.md` §140.* A plugin's own declared delay - a limiter's look-ahead,
a linear-phase EQ - is *shown, never compensated*, and that stands, with the one exception the
author asked for: **"a timeline group property with a toggle in the inspector."** A timeline group
whose `lineUp` is on places each of its sound cues the longest delay among its members' plugins,
less its own, after the sample it is due on, and each of its pictures the longest: its members are
heard and seen starting together, later than the show's clock by the slowest plugin and by nothing
else. Off by default, and a show made before it plays as it did. Only the group's own members
(§4.12) - a group inside has its own toggle; a mic cue is not held, and a member that is neither
sound nor picture fires on its tick as before. The delay is read off the plugins loaded on this
machine when the group's first member is placed; the document holds the toggle and never the
figure (§4.10). No latency is added anywhere, and nothing outside such a group moves.

*Amended in 0.8, at the author's direction (2026-11-22) - decisions BHL to BHO, the implementer's
calls BHP to BHW, `docs/godot-namespace-draft-0.1.md` §141.* **An effect may listen to a key** - a
signal other than the one it changes, a ducker's or a sidechain compressor's.

- **The key is picked from what the show has**: an aux, a named input, or *this cue after its
  level* (its sound multiplied by its fader, trims and DCAs). An aux with no outputs is a key nobody
  hears, fed by sends and shaped by its EQ; a console's mix arrives on an input. No bus is made for
  a key, and no cue is marked as one.
- **Two things listen**: a plugin's sidechain input - asked for only when a key is picked, so an
  insert without one loads as it always did - and **a dynamics stage of Go.dot's own** on every
  sound cue, mic cue and aux, after the EQ: compressor, gate and a filter on the key, built on
  spatcore's dynamics module, to which the key is added.
- A key from an input or from the cue itself is heard in the same block; one from an aux reaches a
  cue a block late. A key that is not there is silence and a problem mark in words, never a failed
  run.

### 3.19 Video

Built in, by decision (§2, no Alt-Tab). Millumin over OSC remains the escape
hatch for shows that outgrow this. Video must never sit in the GO path.

**Codec:** **HAP** family as the primary playback format, with a few fallbacks for
convenience (to be chosen). Not a general media player.

*Amended 2026-10-07, at the author's direction* (namespace draft §37.5, WF-WI): **the fallbacks are
for preview.** A movie in another codec plays as a preview while the show is built; adding it to
the show copies it into the show's media and converts it to HAP in the background, offering the
whole file or only the part the cues use with ten seconds either side. The decoder is **FFmpeg, run
as a child process**. When the conversion is done the cue names the HAP file, one undoable edit, and
the original stays in the show's media. **A movie's sound** is offered at import as an audio cue of
its own, **locked** to the movie's cue so their start, speed, passes and edit points match; it can be
detached, and either cue removed without the other (WJ). **A DCA reaches a picture's opacity** (WE):
-inf is nothing, 0 dB and above is the cue's own opacity, and between, the picture follows the
fader's travel.

*Amended 2026-12-07, at the author's direction* (namespace draft §165): **a fast conversion, and the
show left alone while one runs.** Beside Hap and Hap Q, a third choice makes Hap in about half
the time and a little coarser - *"They get what they wait for."* A conversion gives way to everything
else Go.dot runs, so the cue list, the window and the preview stay quick while it works.
*And (namespace draft §166):* **a first install offers the FFmpeg download at its first launch**, once,
so it is not first asked for at the venue.

*Amended 2026-10-08, at the author's direction* (namespace draft §44): **pictures in and out.** An
output may **send** its canvas instead of showing it - over **NDI** (the network, every system),
**Spout** (Windows) or **Syphon** (macOS) - warped and calibrated as an output is. A show declares
**video inputs**, pictures other programs send, and a video cue's source may be a **capture** of one.
An **insert** sends a cue's picture to another program and shows what comes back in its place, and is
switched on a cue, as a plugin of the set is for sound (§3.18); a lost return draws black, with a
warning. Pictures only: sound over NDI is later. The NDI runtime is installed by the user, never
shipped. After Effects only sends its preview, so it is an input, never an insert.

*Amended 2026-10-09, at the author's direction* (namespace draft §47): **working on a picture.** A movie
has a **strip** at its foot, as a sound has its waveform, where its in and out points and loops are
dragged and it plays and seeks; its small pictures are drawn along it and its cuts marked, found by
Go.dot (proposed, AAI). A video cue's **place, colour and mask** are edited in a **picture panel** at the
foot rather than the inspector (proposed, AAG). While either is open the **video monitor shows the picked
cue alone**, as it will look on its canvas, playing or not - for a movie at the frame under an in or out
point being dragged (AAH). **A playing cue's picture follows its edits at once**, as a playing sound's EQ
does; refused under the lock (AAE). **A movie and its locked sound are edited from either line** (AAD).
**Inserts stay the show's**, made by kind with both their names written once so another program is
patched once (AAJ; the names proposed, AAK). And a pick in the window **aims the control surface's EQ,
Send and FX pages** (AAA, §3.16).

*Amended 2026-10-09, at the author's direction* (namespace draft §48): **pictures are read ahead where
sounds are armed** - the first step towards video in a sampler group (§3.27), whose own questions are
not decided. What the next GO starts - the standby, a scene's first cue, a timeline's cues that start
at once - is read by the renderer before GO: a still decoded and put on the graphics card, a movie
opened and its frames read from the second GO will start it at (AAL). **No run is made for a picture,
and GO never waits for one:** a picture not read yet when GO comes still shows late (AAN). Up to 32
files ahead, room for a bank (AAO). Each cue's row says how ready it is (§3.12). Proposed (§6.9): other
lists' standby pictures read too, after the focused list's (AAP); what *ready* means for a still, a HAP
movie and a preview (AAQ); one upload to the card a frame, within 512 MB (AAT); a missing file found
by the engine, renderer or not (AAU).

*Amended 2026-10-06, at the author's direction — Phase 8 started* (`docs/godot-namespace-draft-0.1.md`
§35, decisions UU–VM). **Stills first, movies second:** 8a builds flat colours, masks, pictures,
blending and the mesh; HAP, capture and DeckLink are 8b. The words are the author's: *"Canvas
(surfaces in QLab lingo) render to Outputs with their mapping. Fill (background) or Mask
(overlay)."* A **canvas** is the flat picture cues are laid onto; an **output** is a display on this
machine that shows one canvas through its own **mapping** (mesh warp, calibration grade, calibration
masks); a video cue's source is a **fill**, a **mask** or a **picture** (later a movie or a capture).
*Surface* stays the control surfaces' word (§3.16). The pictures are drawn by a **child process**
Go.dot starts and watches, so a graphics driver's fault never reaches the sound or the GO path; a
relaunched renderer draws again what was up. Everything below that says *surface* for video means
canvas.

*Added in 0.8, at the author's direction (2026-10-10).* A HAP movie cue may be
cut into sections and edited as a sound is (§3.24, *Editing a sound*): the
cuts on its frame grid, a linear dissolve at each join, its locked sound in
step, the pair frozen together to new files the cues play.

*Amended 2026-10-13, at the author's direction* (namespace draft §61, AKA-AKD): **keys, text and
blur.** A picture's own alpha - already used - gets a switch to turn it off. A picture, a movie or a
capture can be **keyed**: by its brightness, keeping its colours; by its brightness as a shape painted
in the cue's colour; or by a chosen colour, a blue or green screen, its spill taken off the edges. A
**text cue** lays words on a canvas as on a slide, in a font, a size and a fill colour, with an outline
of its own colour that can be blurred; the words may hold **named fields**, `{score}`, filled from
outside by OSC (`/godot/text/score`) at once and under the lock, never saved in the show (§4.10). A
**blur cue** blurs everything beneath it on its canvas, inside or outside an outline of its own, and a
fade moves how far. Proposed (§6.9): the switch on by default; a capture's alpha read only when its
input says it sends one; the key read before the grade; a text's frame the canvas; fields left alone by
Esc and Doh!; a blur with no outline covering the whole canvas (AKE-AKS).

*Amended 2026-10-13, at the author's direction* (namespace draft §62, AKT-AKW): **a show carries its
fonts.** A show folder holds the fonts its words use, put there on request, one family at a time - an
installed font carried, or a font file added - and never copied unasked, since a font is licensed. A
font the show carries draws its words on every machine, Mac or PC, main or backup, even where one of
the same name is installed. Proposed (§6.9): the folder `fonts/` beside `media/`; Go.dot reading a font
file's names itself; the size of a text as the letters' em (AKX-ALE).

*Amended 2026-10-16, at the author's direction* (namespace draft §71, AOX-AOY): **DeckLink cards.** An
output may be a **Blackmagic DeckLink card**, showing its canvas through its mapping as a display does,
at a broadcast **format** chosen from those the card offers - 1080p50 to start - and paced by the card's
own clock. Its **sound** is buses of the show embedded in the cable beside the picture, the same samples
the interface plays; on a card with a keyer it can send **fill and key**, the canvas's transparency as a
second signal for a vision mixer. A card is also a **video input**, feeding `capture` cues. All four
come in one push. The library is the user's Desktop Video, never shipped. Proposed (§6.9): everything
DeckLink in the renderer; the picture drawn for the sound's sample at the moment the card sends it, two
frames waiting; 10-bit YUV unless keyed; a premultiplied fill; a capture's lost signal drawing black;
a test card standing in for a real one (AOZ-APP).

*Amended 2026-10-16, at the author's direction* (namespace draft §72, APR-APU): **video capture.** A
video input may be **any device on this machine that brings a picture in** - a video card's input or
a **camera**: a webcam, a USB capture dongle, an ATEM Mini or a Web Presenter in webcam mode, read
through each system's own framework (Media Foundation, AVFoundation, Video4Linux). Inputs read *Video
capture*; outputs to a card read *Sent to a video card*, and a card may be Blackmagic's DeckLink or
**AJA**'s, whose open-source library Go.dot compiles in, its driver the user's. Cameras first, AJA
after; pictures only. Proposed (§6.9): a camera listed without lighting it, `auto` its largest picture
at 25 frames a second or more, a stopped camera opened again, permission said in words, AJA in the same
card interface (APV-AQC).

#### 3.19a Surfaces and mapping

*Amended 2026-10-06, at the author's direction:* **one canvas may feed several outputs**, each with
its own mapping, which picks the part of the canvas it shows — two projectors taking half each, or
the stage picture repeated on a monitor. This replaces the first bullet below. One output still
shows one canvas.

*Amended 2026-10-07, at the author's direction* (namespace draft §40, WY): **an output may show
several canvases**, each in a **zone** of its own - a further canvas laid over the output's own,
through a warp of its own (the four corners and the extra splits, the whole output until they are
moved), apart from the others or overlapping them, stacked in order with a blend and an opacity.
This replaces "One output still shows one canvas" above. The warps are edited in a drawn editor
that the projector follows while a point is dragged, with the numbers typable too, as the bullet on
the mesh editor below asks.

- **One display per internal surface** (v1). No surface spanning multiple
  outputs.
- **Bezier mesh warp**, not just four-corner keystone: the mesh subdivides
  further so a surface can be fitted to walls, cycloramas and objects that are
  not flat.
- **Capture inputs** — camera and video grabbing. A capture device feeds one
  consumer, so it is an **exclusive resource** and goes straight into the §3.9c
  allocator alongside slots and faders; the live-range analysis applies
  unchanged. *A picture another program sends - NDI, Spout, Syphon - is not
  exclusive: many cues may show one video input* (namespace draft §44, YC,
  *proposed*).
- The **mesh editor inherits the curve editor's rule**: numeric entry on control
  points, not only dragging. A subdivided mesh is hundreds of floats in the
  document — which is exactly where the locale rule (§3.20) bites. One `fr_FR`
  comma in a coordinate list makes the show file unparseable.
- Mesh adjustment is a prime **tablet** case (§3.17): walk to the projection
  surface instead of squinting from the booth. *(Built 2026-10-16: the Android
  remote's Mapping tab, with a grid on the projector, bent by the warp, toggled
  from the tablet or the desktop's warp editor - namespace draft §68, ANX.)*

#### 3.19b Compositing chain

Missing from QLab and wanted: **overlay operations** and **colour grading, per
cue and per display**.

Explicit order, because it is not arbitrary:

```
source / capture
  → per-cue grade           (creative)
  → insert, when the cue has one   (out to another program and back)
  → composite into the surface's flat canvas   (blend mode + opacity)
  → bezier mesh warp
  → per-display grade       (calibration)
  → output
```

Compositing happens in **undistorted space**; the whole canvas is warped once.
Faster and correct.

*Amended 2026-10-08* (namespace draft §44, YF, *proposed*): an insert takes the cue's picture after
its grade and before its geometry, opacity and blend, so Go.dot places what comes back and a move or
a fade never waits on the round trip.

*Amended 2026-10-13* (namespace draft §61, AKG, *proposed*): before the per-cue grade come **the
alpha switch and the key**, measured on the source's own colour so a grade never moves the cut; a
key's shape painted in the cue's colour skips the grade. A **blur cue** is a step of the composite:
the canvas as composited beneath it is blurred and laid back through its outline, before the layers
above it are composited.

*Amended 2026-10-07* (namespace draft §40): with zones (§3.19a), each canvas is still composited in
its own undistorted space and warped once into its zone; the zones are then laid over one another
**on the output, in display space**, by their blend and opacity, and the per-display grade is applied
once, after all of them - so a calibration never sees a zone alone.

*Amended 2026-10-06, at the author's direction* (namespace draft §36, VN-VQ): a cue's grade is
**contrast, saturation, gamma, hue and four curves** (luminosity, red, green, blue); **ASC CDL stays for
an output's calibration**. A picture is **fitted** (fit, fill or stretch), **scaled**, **offset** and
**turned** about its centre, and **flipped** - offset and scale in % of the canvas - and a fade moves its
opacity, scale, offset and turn. A movie takes the same.

The two grades sit at different points for different reasons: per-cue is
creative; per-display is calibration — matching a second projector, compensating
a coloured or grey wall. **ASC CDL** (slope / offset / power + saturation) is the
vocabulary for both, since video departments already exchange it, with **3D LUT**
support alongside.

Two decisions that must be explicit rather than emergent *(both proposed; expect
adjustment in practice)*:

- **Layer order is an integer per cue**, never cue list order. List order changes
  constantly during tech and would silently restack the image.
- **Blend space** — linear light vs display space gives visibly different results
  for add and screen. Millumin and Resolume composite in display space, so
  matching them is probably right for user expectations, but it is a *stated
  choice*, not an accident of the shader. **Stated 2026-10-06, by the author:
  display space** (namespace draft §35, VD). For the layer integer, higher is on
  top, and of two on the same layer the one brought up later *(implementer's
  call, VI)*.

#### 3.19c Sound or picture delay — on the cue, set by the user

*Rewritten 2026-10-16, at the author's direction*
(`docs/godot-namespace-draft-0.1.md` §70). It replaces a signed offset kept in
machine config.

External processing times are not available to Go.dot; the program cannot guess
a rig. **The user sets the delays.** A projector holds its picture back by a few
frames; a long audio chain — a WFS-DIY processor's buffering, a network hop —
holds the sound back instead. Either can be the longer.

**The delay is built into the cue, not into its pre-wait.** A cue says **which of
its streams starts later, and by how much**: *Delay: None / Sound / Picture* and
*Delay by:* a number of milliseconds. The delayed stream starts that much after
the other one, on the sample. The cue's pre-wait comes first, for both, and the
delay adds to it on the delayed stream alone. **Naming the stream is the point**:
a signed "latency compensation" number leaves the operator working out which way
it goes, in a hurry, in the dark.

- **One stream, never both.** Delaying both by different amounts is the same as
  delaying one by the difference.
- **Video cues and sound cues carry it.** A movie delays its picture or its
  locked sound; a sound cue fired beside a picture holds its own sound back
  (*None* or *Sound*). A locked sound follows its movie and has no delay of its
  own.
- **On the cue, saved with the show.** A different projector at the next venue
  is a multi-select edit across the cues it affects (§4.12) — the document holds
  what someone decided (§4.10).
- **On the sample, never rounded to the tick.** A pre-wait counts in 20 ms ticks;
  a delay of a frame and a half does not.
- **The cue ends with its later stream.** A held-back sound plays its tail after
  the movie's last frame; post-wait, follow-ons and the cue's length count from
  the end of the later of the two.
- **The stops keep their guarantees** (§4): Esc, double Esc and Doh! end both
  streams together, and a stream still inside its delay never starts.
- **WFS-DIY users will want minimal processor latency** to avoid variable delay,
  which keeps the audio side predictable and the correction small.

**Guidance, later:** a test clip — black/white inverting every 0.5 s with a beep
on each transition — and a UI to nudge until they coincide. Cheap to ship once
the rest exists; not v1.

#### 3.19d Sync and drift

Drift is the deeper problem, and an offset cannot fix it: an offset corrects a
constant, drift is a rate error, so any offset dialled in is correct exactly once.
QLab tracks drifting noticeably apart is the symptom to design against.

**Cause:** each playing object running its own clock. A cue scheduled against the
system clock while audio advances on the hardware clock diverges; two cues each
doing that diverge from each other.

**Fix — already the architecture (§3.4):** one sample-derived timebase, every
position derived from it.

- Two cues started on the same tick **cannot** drift relative to each other,
  because neither counts time independently — both read the same sample counter.
- **Audio is the master clock.** The hardware audio clock is the most stable thing
  in the machine, and a dropped audio buffer is audible while a dropped video
  frame is not.
- **Video frames are presented against the audio position** plus the cue's
  picture delay (§3.19c) — never on vsync alone. Long-file divergence then appears as an
  occasional repeated or dropped frame rather than a slow slide. Never the
  reverse direction.
- The 50 Hz data tick is derived from the same sample time, so a trajectory lane,
  a video frame and an audio sample agree **by construction**, with nobody
  maintaining it.

**What software cannot fix: two clock domains.** Two audio interfaces have two
crystals. At ±50 ppm that is ~360 ms over a two-hour show; even ±10 ppm pro gear
gives ~72 ms. Therefore:

- **Supported configuration: single device, or clock-locked** (word clock, Dante,
  AVB).
- **Multi-device requires adaptive resampling** with a slow control loop against
  the master — implementable, but **v1.x**, and stated honestly rather than
  silently mediocre. (macOS aggregate devices paper over this with resampling of
  variable quality; Windows and Linux mostly do not try.)
- Since drift cannot always be prevented, it is **measured and displayed**: a
  clock-skew readout per device, so a technician *sees* divergence accumulating
  instead of hearing it in act two.

*Amended 2026-10-16* (namespace draft §71, APB and APK, *proposed*): **a DeckLink card is a second
clock**, and is handled as this section asks. Its pictures are drawn each for the sound's sample at the
moment the card will send it, so the card's clock never pulls them from the sound, and the difference
between the two clocks is **shown as a skew** in parts per million on the card's output. **Its embedded
sound is the one place the adaptive resampling above is built now**: placed by its sample at the card's
moment for it and resampled to the card's 48 kHz, the ratio from the two clocks. A second audio
interface still is not.

~~**Open:** DeckLink I/O vs GPU output for latency and sync.~~ **Answered 2026-10-06** — §6.3.

### 3.20 Document format

**Canonical, editable, diffable XML.** JUCE ValueTree serialisation, so document
+ undo + diff share one substrate, and the per-domain undo histories from
WFS-DIY port directly.

Canonicalisation rules:

- stable IDs on every object
- one element per line, sparse attributes
- deterministic attribute ordering
- **locale-independent number formatting** — force C locale on write, the
  shortest text that reads back as the identical value, always a dot. `fr_FR`
  writing `0,5` into a show file is a premiere-night bug. Fixed precision is not
  enough: JUCE's writer, which stops at fifteen significant digits, lost 46 % of
  19 993 random doubles on a round trip, and `std::to_chars` lost none
  *(amended in 0.8, at the author's direction, 2026-09-10 — measured in Phase 1,
  `docs/godot-namespace-draft-0.1.md` §9)*.
- derived/ephemeral state (playhead, window geometry, selection, meters, run
  state) in a **separate file in the bundle**
- multi-file bundle: cue lists, surface layout, device profiles diff and merge
  independently

**A Show and its Performances** *(added in 0.8, at the author's direction,
2026-10-01 and 2026-10-02 - `docs/godot-namespace-draft-0.1.md` §25)*. A **Show**
is the piece, and on disk a container: the media its performances share, the
performances, and optionally a **template** cue list. A **Performance** is each
event of it, in another venue or the same one, on tour or in a long run: a cue list
with the media recorded at it, a complete bundle folded inside the show's folder,
made as a copy of the template or of any earlier performance, and free to differ in
cues, levels, the room and its own sounds. A performance finds a sound in its own
`media/` first, then in the show's; nothing names a file outside `media/`. Closing a
performance that differs from the template - or asking - lists what differs, cue by
cue and field by field, matched by cue ID, and brings what is ticked back into the
template. A copy that would not find its sounds straight away - saved away from the show's
folder, or leaving a performance's own sounds behind - is warned about, and Save as asks
whether the sounds go with it *(added in 0.8, at the author's direction, 2026-10-06 -
namespace draft §32)*.

**RELAX NG schema** shipped → validation as a pre-commit hook. **XPath** gives
the projections nearly for free.

**No document-as-program.** Loading a show must never execute it. Scripting
appears as explicit **script nodes** in the dataflow graph: code in a marked
field, sandboxed, limited API, hard time budget per tick.

*Added in 0.8, at the author's direction (2026-10-09).* **A script node is a process cue's patch**
(§3.21; namespace draft §51): Pure Data, run by libpd inside Go.dot, the patch kept as Pd's own text in
one marked row of the cue (`process/patch`). Loading a show never starts one; only a run does.
*Added 2026-10-15, at the author's direction:* **or a script cue's source** (§3.21; namespace draft §66),
JavaScript or Lua in one marked row (`script/source`), sandboxed the same way: no file, no socket, no
module loader, only Go.dot's own doors; the same budget, and a script stuck past it is ended.
*(Proposed, ACP.)* The sandbox, in these terms: no compiled externals - only `.pd` patches from Go.dot's
own folder and the show's; Pd's vanilla objects whole, `[file]` and `[netsend]` included; and the time
budget of §3.21. Taking `[file]`'s writes or `[netsend]` away is the author's to ask for.

Most QLab-AppleScript use is *document-time*, not show-time: batch renumber,
retarget, generate sequences, conform to a venue's patch, import from a
spreadsheet. With canonical XML, stable IDs and a published schema those are
external tools in any language and need **no API surface at all**.

*Added in 0.8, at the author's direction (2026-10-05).* **An Ableton Live set
is imported by Go.dot itself** - File > Import Ableton Live set... and `wfg
import-als` (namespace draft §29). A designer bringing a show over from Live
should not need a toolchain to do it. The paragraph above still holds: the
importer writes the same canonical XML through the same checked writes, and is
no second door into a document. A set is read and never run; each sound is
flattened onto a cue that owns its outputs (§4.12); and what does not come over
is said, in a report beside the show.

*Added in 0.8, at the author's direction (2026-10-08).* **A QLab workspace is
imported the same way** - File > Import QLab workspace... and `wfg
import-qlab`, QLab 4 and 5 (namespace draft §46) - from its file, never by
talking to a running QLab. The file holds what somebody decided; what QLab
derives from a group's mode is QLab's to derive (§4.10). A script cue is read
and never run, and a kind with no equivalent here stays in its place as a memo,
so one GO in QLab is still one GO.

*Amended 2026-10-13, at the author's direction* (namespace draft §62, AKT, AKU): **QLab's text and
video cues come over** - a text cue as a text cue, its words, font, size, colour and place; a video cue
as a picture or a movie, its file, timing, place and opacity; the fades that move them as fades of the
picture; each stage as a canvas. A text cue mixing styles takes its first look, and the report says so.
A camera cue stays a memo.

*Amended 2026-10-20, at the author's direction* (namespace draft §100, AXX-AXZ, AYK): **the importer
catches up with what Go.dot has since become.** A MIDI cue comes over as a MIDI cue on a port per QLab
patch - every voice type, its fade as the cue's own fade of its value, MIDI Show Control and raw bytes
spelled out; a hotkey, a MIDI trigger and a wall clock as Go.dot's triggers; a network cue sent to an Eos
or to another QLab as an OSC cue on a device at that address; a camera cue as a capture cue on a camera
chosen on the night; a cart as a cart. Devices that answer at the same addresses - several QLab machines
each taking `/go` - are each named under a prefix of Go.dot's own, taken off before the message leaves.
**A file not where the workspace says is looked for in folders somebody points at**, in the import window
before the import and with `--search` on the command line; and an open show's missing files are found
the same way, File > Find missing files in a folder..., copied into its media folder under the names its
cues already give them.

### 3.21 Control-rate dataflow graph

Sources (tree nodes, incoming OSC/MIDI/serial/sACN/PSN) → processors (scaling,
logic, conversion, script node) → sinks. The three binding lifetimes give
background bridges, cue bindings and macros from one construct. A background
list (§3.5) is the cue-shaped face of the same thing.

Strictly control rate. Never in the audio callback.

*Added in 0.8, at the author's direction (2026-10-09).* **Built as the process cue** (namespace draft
§51): a cue whose Pure Data patch runs while the cue runs - in a list from its GO to its stop, in the
persistent section (§3.29) all evening. The author asked for *"a data processor that takes in various
types of data ... and can process them and send again"*, *"like having pure-data or Chataigne nested in
Go.dot"*, for *"logic, averaging or finding min and max over a window"*, and for firing, enabling,
disabling and jumping cues. Pd runs inside Go.dot through libpd, one patch to a thread, the tick waiting
for them at most a budget (ACE); the patch is edited on Go.dot's own canvas at the foot of the window,
with Pd's own window for what the canvas cannot do yet (ACD). *(Proposed, ACG.)* A patch names what it
hears and what it sends to by address - a device's, Go.dot's own rows and commands, a serial port's -
so there is no binding to declare beside it. Serial comes with it: an Arduino's lines first, then OSC
over SLIP as a device (ACR). A patch that never finishes cannot be stopped from outside Pd: it is
marked stuck after a second, the show never waits on it more than the budget, and nothing new is
opened in Pd until Go.dot starts again (ACJ, ACK - measured, §6.11).

*Added 2026-10-15, at the author's direction:* **the script cue** (namespace draft §66) is the same
processor written as text, in JavaScript or Lua: it hears and sends by address as a patch does, runs on
the same host, budget and log, and is edited in a code editor at the foot of the window. A stuck script,
unlike a stuck patch, is interrupted and its run failed (AMQ).

*Added 2026-10-15, at the author's direction:* **MQTT** (namespace draft §67) is one more source and
sink, and needs no new door: a broker is a device of the show whose transport is `mqtt`, and a topic
under it is an address under the device's prefix, so `[r /house/room1/temp]` and
`godot.hear('/house/room1/temp', ...)` hear a sensor as they hear any device, and a send to
`/house/lights/1` publishes. Go.dot is a client of any broker, and a broker of its own for a device
that has nowhere else to publish (ANA, AND). A payload is read as a serial line is (ANC). The code is
Go.dot's own, MQTT 3.1.1 (ANB); TLS is not spoken.

### 3.22 OSC device templates

A device that speaks OSCQuery **describes itself**; templates are only needed for
devices that cannot. So the template format **is** an OSCQuery namespace
description: generate one by querying a compliant device, hand-write one for a
stubborn console, and the engine cannot tell the difference. ADM-OSC ships
built in. Community templates live in the same repo as device profiles.

*Added in 0.8, at the author's direction (2026-09-22).* A template is
**optional**. A device declared with none is opaque (§3.11): the show settings
make one from an address and a port, which is what a desk gets, and a template
is what upgrades it to a device whose nodes are checked, typed and askable. The
specialised kinds the author has in mind — a described tree with values,
two-way OSCQuery, a device that writes cues into the show itself — are that
upgrade path and are not yet built *(proposed)*. *Built 2026-10-10 for the last:*
a device that declares itself and writes cues into the show, its description
fetched from it and offered as menus (§3.26; namespace draft §56).

*Being built 2026-10-10, at the author's direction (namespace draft §57):* the
templates are **presets** shipped with Go.dot, one file per device family **and
per protocol** — Yamaha, DiGiCo, Allen & Heath, Behringer and Midas, SSL Live,
ETC Eos, grandMA, Holophonix, L-ISA, d&b Soundscape, Spat Revolution, ADM-OSC,
MIDI Show Control — each in that protocol's own spelling, and every protocol a
device speaks is offered, because *"a user may find one better suited than
another and it's not for us to choose"* (AFE). A device made from a preset
copies the file into the show; the wire the device rides — OSC over UDP or TCP,
Yamaha's RCP text, a telnet line, MIDI on a port or over TCP — renders the OSC
cue's messages, so the cue stays an OSC cue and keeps its curves, its waits and
its Doh! behaviour. Yamaha's RCP document, under NDA, is not requested (AFA).
The author's decisions are AFA-AFF; AFG-AFP are the implementer's, the author's
to overrule.

*Added 2026-10-15, at the author's direction (namespace draft §67):* an **MQTT
broker is a device** too, transport `mqtt`, opaque - its topics are addresses
under its prefix and need no template; a described MQTT device, a preset whose
nodes are topics, is left for later (§67.7).

*Added 2026-10-17, at the author's direction (namespace draft §76):* presets
are **a user's to add and to correct**. A folder of the user's own,
`Documents/Go.dot/Device presets`, is read beside the shipped one, and a file
there named like a shipped preset is used in its place. A device whose
description Go.dot holds - declared, found, or made from a preset - is saved
there on request, as its description plus a header saying where it came from.
And Go.dot **finds OSCQuery devices on the network** by mDNS (`_oscjson._tcp`,
the OSCQuery proposal's own way) and announces its own server the same way; a
device that does not announce itself is given by its address. The format stays
the OSCQuery description, which is what a device answers (ARS). The author's
decisions are ARS-ARV; ARW-ASC are the implementer's, the author's to overrule.

### 3.23 Choufleur integration (script following and cue prompting)

**Choufleur** — `github.com/pob31/choufleur_prompt`, MIT OR Apache-2.0 — is a
script GPS for theatre technicians, from the same author. A Rust server takes
per-actor feeds from the console (Dante or direct outs, up to 16 channels), runs
offline Whisper recognition against the known script, and serves a web client to
any device on the venue network. Each operator joins the show, picks the cue list
that concerns them (LX, sound, video, flys, SM), and sees the shared script
position, their own cues and their own notes. Phase 0 has tracked two full
performances at the Comédie-Française. A wrist buzzer (XIAO nRF52840 + DRV2605L,
one-byte opcodes over Web Bluetooth) gives peripheral warnings: standby, final,
tracking-lost-with-cue-near.

**Choufleur never triggers anything** — its own stated principle, and reciprocally
Go.dot's rule that no external source moves standby (§3.5). The two agree without
negotiation.

*Amended in 0.8, at the author's direction (2026-10-16): "This is the Choufleur
integration done ... We won't include it in the desktop app. It sits very well on
the app or any browser."* **The integration lives in the Android remote**
(`go.dot-remote`, namespace draft §68). Its **Script** tab shows Choufleur's own
operator page, the page an operator would open in any browser, under the remote's
GO / Doh! / PANIC header. The address is typed or scanned from Choufleur's code on
the Connections tab, and the page stays loaded while the operator works in the
other tabs. The remote keeps the screen awake itself. **The wrist buzzer is paired
by the remote**, natively over Bluetooth, on its Connections tab. The page still
computes the warnings and hands its one-byte opcodes to the remote's link through
a bridge in the page (`window.GoDotRemoteBuzzer`; Choufleur's `live.html`, commit
00d861d). Elsewhere Web Bluetooth works as before. **The desktop gets no Choufleur
pane and no Bluetooth sidecar.** The sections below on the pane and on Go.dot
relaying the buzz are kept as the record of the design they replace. The data
flow, the cue list populated from Go.dot and jump-to-cue, stays written as the
design and is not scheduled.

#### Ownership

**Choufleur owns the script and where the show is in it. Go.dot owns the cue and
what firing it does.** A Choufleur cue line is a *pointer* — an ID plus a label —
never a copy of the cue. Copies reinvent the paper conduite, with the same
transcription errors at higher speed.

#### Data flow

| Direction | Nature | Content |
|---|---|---|
| **Go.dot → Choufleur** | read-only, structural | the cue list (number, name, **stable ID**, tags) so the sound operator's column is *populated from* Go.dot rather than transcribed separately; plus standby and running state, so the script shows where the show actually is |
| **Choufleur → Go.dot** | rehearsal convenience only | jump-to-cue from a note or cue line → moves the **edit pointer** only. Setting standby stays a separate deliberate action. |

One authoring pass instead of two: renaming, renumbering and retargeting during
tech propagate automatically, and the discrepancy that would otherwise appear at
the dress rehearsal cannot occur. Go.dot exposes ID→name resolution over
OSCQuery; a note whose ID no longer exists displays as **dangling**, never
silently inert.

**Cue identity is the bridge.** Choufleur has its own notation and line-identity
spec (`docs/choufleur-notation_1.md`); the mapping between its cue references and
Go.dot stable IDs is the one thing that must be agreed. This makes Choufleur the
first external consumer of the visible-and-copyable ID requirement (§3.5) — cue
*numbers* are renumbered every tech and are unusable as a reference.

#### The pane

The split view is a **layout preset** (§3.17), not a mode: script + notes beside
an *independent, non-following* Go.dot cue list. Scrolling stays decoupled —
tracking can lose confidence, and an unreliable source must never scroll the
operator's list away from where they are. If the recogniser's guess is wanted in
the cue list, show it as a **scalar** ("script is 2 cues ahead of standby"), not
as a fourth marker in a dark room.

Pane contract: **takes a URL, emits cue-ID selections.** Fillable either by an
embedded webview or by an external window docked alongside. **Decision open.**
The lean is embedded — it gives layout stability (the split view is a preset,
locked in show mode, no window-size fiddling) and makes jump-to-cue a pure
selection with no GO action — but two issues decide it: layout stability, and the
BLE wearable, which an embedded page almost certainly cannot reach. **Therefore
Go.dot relays the buzz** (see "Alerts as a device"), and the embed question is
settled once the pane exists.

**Webview caveat:** embedding costs Web Bluetooth. WKWebView and WebKitGTK have
none, and WebView2 requires the host to implement the chooser. Choufleur's buzzer
therefore does not survive being embedded.

#### Alerts as a device, not a feature

Resolution: the wearable becomes an **output device in the parameter tree**, not
a Choufleur-only channel. Then any cue, any list and any client can raise it —
Go.dot standby warnings, a fader-start cue armed on a bank the operator is not
looking at (§3.9d), a verification failure, an AD's summons — using the opcode
vocabulary Choufleur has already defined (`buzzer/README.md`), on the same wrist,
with no second wearable.

Implementation: **out-of-process sidecar**, for the same reasons as plugins
(§3.18). BLE stacks share nothing across platforms and JUCE abstracts none of
them; `btleplug` (Rust, MIT/Apache) covers all three, and the Rust-sidecar pattern
already exists in S21-HiJack. Plain GATT needs no bonding, so
scan → connect → write → disconnect and reconnect-by-address is the normal
lifecycle, not a workaround.

Constraints: BLE latency is a connection-interval affair — tens to low hundreds
of ms, non-deterministic — so it is fit for warnings and unfit for anything
time-critical. It shares 2.4 GHz with the tablet's wifi. **Link failure must be
visible, not silent**: heartbeat, status indicator in the running pane, alarm on
loss. Choufleur already does this at both ends; Go.dot must match.

#### Licence direction

Choufleur is MIT OR Apache-2.0; Go.dot is GPL-3.0. **Go.dot may consume Choufleur
code; Choufleur may not consume Go.dot code.** Any component wanted by both — the
BLE sidecar, an OSCQuery client crate, the buzzer opcode table — must live in the
permissively licensed repo and be pulled into Go.dot, never the reverse.

### 3.24 Ranges and in-cue loops (media and curves)

**Not the same mechanism as group loops (§3.6).** Group loops repeat *cues* —
discrete children, relaunched, each with its own start and completion. Range
loops repeat *time inside one running object* — the playhead returns, the cue
never stops, nothing is relaunched. Different owner (the media or curve object,
not the cue scheduler), different implementation. Only the vocabulary is shared:
iteration counts, `stop after current iteration`, a visible `3/8`.

Applies to **media cues (audio, video)** and to **OSC/MIDI cues entered as
curves** (fades and lanes, §3.10).

*(2026-10-08: an OSC cue's curves loop as a whole, by a switch on the cue, with
no range list; ranges on curves are proposed, §6.9. Namespace draft §45.)*

#### Ranges

A cue's content carries a **range list**: ordered regions of the file or curve,
each with an in-point, an out-point, a **loop count from 1 to infinite**, and a
name. Playback walks the list.

- **Entry points and out-points are user-editable and exposed as nodes** —
  accessible over OSC like any other parameter.
- A range's in- and out-points edited during playback are heard **at once**: the
  range sounding moves under the playhead with no relaunch, and jumps to its
  in-point, faded, only when the new out-point is already behind it (the author,
  2026-10-06; `docs/godot-namespace-draft-0.1.md` §33). So is its **bounce**
  (ping-pong) turned on or off: with no step, and turned off while the sound is
  on its way back, only once it has come back to its in-point (the author,
  2026-10-25; §119). A changed loop count, and a
  range removed, take effect **at the next iteration**, never retroactively
  (decision L, `docs/godot-namespace-draft-0.1.md` §9, 2026-09-06).
- Ranges need not be contiguous nor in file order (decision L) — a media cue is
  then a playlist over one file, which covers alternate takes and versioned
  sections without duplicating media.
- **A range ends where the file does.** A range taken to the end of its file
  *runs to the end* of whatever the cue plays — a frozen edit's bounce, a sound
  shorter than the movie it is locked to, a file replaced — and one whose out-point
  is past the end plays to the end; only a range that begins past the end plays
  nothing, and says so. *Added in 0.8, at the author's direction (2026-10-20,
  `docs/godot-namespace-draft-0.1.md` §99).*
- **Ranges and loop counts are copyable between cues.** This is the third
  instance of the same gesture (after output assignment and fader binding), so it
  is **structured copy-paste of named field groups** rather than a feature per
  field *(proposed generalisation)*.
  *Built 2026-10-07, at the author's direction* (`docs/godot-namespace-draft-0.1.md`
  §38): the foot panel's Copy and Paste move one **part** of a cue - its time and
  loops, sends, EQ or effects - onto every picked cue that takes it, the part
  **replaced whole**, one step of undo. The same parts kept in the show under a name
  are **cue templates**, a new cue born from one and never linked to it (§4.12).
- **Markers, and the waveform's menus.** *Added in 0.8, at the author's direction
  (2026-10-18)* (`docs/godot-namespace-draft-0.1.md` §81): a media cue may carry
  **markers** - named points in its material, kept in the show, carried by an edit with
  what they mark. A right click on the waveform's playhead sets where the cue starts or
  ends there, or adds a marker, a slice or an edit cut; on a selection it sets both
  ends, cuts the selection into a number of equal slices, or cuts or removes it from the
  edit; a double click selects what lies between two marks. With ranges, a start or an
  end set so **cuts the ranges to it**. A cue with ranges has no start offset: its first
  range takes it in.
- **Slices by length.** *Added in 0.8, at the author's direction (2026-12-19)*
  (`docs/godot-namespace-draft-0.1.md` §173): a slice's length given to the next one
  **makes the next one** when there is none, joined to it - cut short where the file
  ends, and said so. A right click on a slice offers it cut into equal slices, the next
  slice made its length, and its looping; one on the file after the last slice offers
  a slice as long as the one before, or the rest cut into equal slices. Each of these,
  and a paste of time and loops, shows **the lengths for a moment on the waveform** as
  double-ended arrows: yellow where a slice has the length it was given, orange - and
  "short" in words - where the file cut it short. Pasted onto a shorter file, slices
  past its end are left out and the one across it runs to the end; onto a longer one
  they keep their times and the file left over is shown. A cue that follows the show's
  tempo or waits for its beat draws the **beat grid** over its waveform.
- **Curves copied and pasted.** *Added in 0.8, at the author's direction (2026-12-19)*
  (`docs/godot-namespace-draft-0.1.md` §174): one curve onto another of its kind - a level
  onto a level, the cue's or a send's, a pan onto a pan, an EQ or dynamics number onto the
  same number - on this cue or another; and every curve of a sound onto other sounds as a
  part, `curves`, **replacing theirs whole**, a send's curves going to the send to the
  same mix and passed over, and said, where there is none.

#### Advancing

A targeting cue (§3.8 — same object as the stop cue, different verb) can tell a
running media or curve cue to **finish the current pass of the current range and
continue into the next range** — which may itself loop, or be the end of the
file. Verbs: `advance` (at the current range's next join), `advance at range
end`, alongside the stop verbs.

This is the pattern QLab handles worst, done properly: an ambience whose first
range loops indefinitely, a transition range after it, then the outro. She
exits, the operator fires an advance, the loop finishes its pass and moves on.
Because nothing restarts, the **slot, fader binding, grade and any bindings all
persist** across the transition — which a group loop could never give, since each
of its iterations is a fresh launch.

Same for curves: a fade with a looping range is an LFO with a defined shape,
cycling until an advance releases it into the next range and on to its endpoint
— "wave until she exits, then settle."

#### Rate

**Varispeed or time-stretch, as a toggle per cue.** They are different tools:
varispeed pitches and is the creative one; time-stretch preserves pitch and costs
CPU and quality. Neither is a global preference.

*Amended in 0.8, at the author's direction (2026-09-10) — Phase 3 close-out,
`docs/godot-phase3-closeout-0.1.md` §1.* Rate is a property of the cue, applied
when it is armed. Live rate change needs a per-clip speed atomic threaded into
the wave node, which this engine does not have; when it does, rate becomes a
node like any other. Rate changes apply to the **whole cue**, driven off the
sample clock, so audio and video move together (§3.19d).

*Amended 2026-09-28, at the author's direction — namespace draft §22.* The
per-clip speed the paragraph above waited for now exists, as a patch Go.dot's
build applies to Tracktion (decision DQ), and rate becomes a node like any
other: a **speed from nought to twenty**, one by default and at rest, on every
media cue, heard while the cue sounds when it is typed, turned on the master
dial or moved by a fade. The toggle is **varispeed | timestretch**, set per cue
and read when the cue is armed. At nought, varispeed is silence - a stopped
tape - and timestretch **freezes** the instant it reached, pitch held, until the
speed moves again (DR). A fade cue moves the speed as it moves the level, either
or both (DS). A lane on the speed, riding it under the lock, and a group's speed
as a trim are *(proposed)*, §6.9.

#### Joins

- **Sample-accurate loop points**, with an **optional short crossfade at the
  join** *(proposed)* — a hard cut at a loop boundary is audible on anything with
  tail.
- Frame-accurate equivalents for video.

*Amended in 0.8 — `docs/spikes/spike03-join-quality.md`.* Sample-accurate loop
points are **confirmed**. The crossfade is **not obtainable from Tracktion**, and
not merely unexposed: what exists at a follow-action boundary is a one-sided
decay of the *outgoing* clip that **overwrites** the incoming audio (a fixed
≤40-sample ramp, assigned rather than mixed), and clip fade nodes are skipped
entirely for launcher clips. It is a click suppressor and does that job well.

So a crossfaded join has to be built by Go.dot: two slots playing simultaneously
with a §3.10 curve on each. That is **measured to work** — two overlapping copies
of the same file are sample-aligned, so the sum is exactly twice the source with
no comb filtering, which is the failure mode that would have made the idea
unusable. The *(proposed)* crossfade is therefore a **cost** decision rather than
a capability question: one extra slot and one curve per crossfaded boundary, out
of §3.9c's allocator budget. Still awaiting a yes or no.

*Answered 2026-09-18, at the author's direction.* **Yes.** A range boundary
carries the same choice as a member boundary in §3.6: **gapless** — the
sample-accurate join confirmed above, and the default — or **crossfade**, with
a user-defined overlap and a curve, built as the two-slot construction spike 03
measured. Set once per cue, for every boundary of its ranges *(proposed; per
range is the alternative)*. One mechanism for both owners; only the object that
places the boundary differs. §3.9c's budget now carries the cost: a crossfaded
range keeps a second slot alive across each boundary.

*Amended 2026-10-16, at the author's direction (built in the same plan as the
member joins, `docs/godot-namespace-draft-0.1.md` §69).* The range crossfade is
not built as two slots after all *(proposed)*: every slot of a track shares one
output stage, so two slots could not be faded apart without a gain per slot.
It is the faded jump the slot's own reader already makes for a chase or a moved
loop — the reader reads the old place and the new together, equal-power, over
the crossfade — placed *length* before the boundary on the slot that is
sounding. It crosses every boundary of the cue's ranges, a range's own wrap
included, and costs no slot. Its shape is the reader's equal power; a range
crossfade has a length and no curve *(proposed)*.

*As built (2026-10-16, §69 GJ.10):* the cue's `rangeJoin` (gapless or
crossfade) and `rangeJoinLength` (no longer than half the range). **A looping
range's wraps cross**: a pass is shorter by the crossfade, the reader jumps back
to the in-point a crossfade before each wrap but the last, and the last pass
plays to its out-point. Only at a speed of one, forwards, not bouncing, entered
at its in-point and with its points unmoved; anything else wraps gapless, and so
does a range a seek or a seat enters part-way. **Between two ranges** the
boundary is still the gapless pair across slots: crossing it means the slot
sounding differs from the range, through every live loop move, and is not built.

#### Editing a sound

*Added in 0.8, at the author's direction (2026-10-10).* A sound cue may be cut
into **sections** at the playhead, the sections reordered or removed, each join
given an equal-power **crossfade** centred on the cut, and each section a
**trim** in dB. **Freeze** bounces the edit to a new file in `media/` that the
cue then plays, and **Unfreeze** brings the sections back for more changes. The
cue's file time is always the time of what it plays, so the §3.10 lanes, the
Ranges above and the start offset keep their meaning, and the edit commands
carry them when a section moves or goes: a dip drawn over the verse stays over
the verse. While the edit is open the cue plays a background render of it; a
sounding cue keeps its file until its next run. A HAP movie is edited the same
way *(at the author's direction, 2026-10-10)*: its cuts on the frame grid, a
linear **dissolve** at each join, its locked sound cut in step and the pair
frozen together; a movie that is not HAP is converted first. The sections are
handled on the waveform as Samplitude's objects are *(at the author's direction,
2026-10-10)*: a volume handle in the middle, at each end a handle for the edge
and one for the fade's length, Shift to unlock a join's two fades, the wheel to
bend a fade's curve; the top half selects time and the lower half picks a section
and slides it along the timeline; x splits, Backspace deletes leaving silence,
Shift+Backspace closes up. The video monitor shows a movie being edited as it
plays, dissolves included. The namespace draft's §55 holds the decisions and the
commands.

#### Running view and solver

- A range-looping cue is **one run pointer** with an internal position: its strip
  shows range name and iteration count. No nesting in the running pane.
- The state solver (§3.13) reconstructs "which range, what phase" — the same
  position work it does for a plain media cue, plus a range index.
- **Infinite-loop ranges inside a load-to-time are an edge case to solve in
  practice.** If *T* falls while a cue would be in a range with an infinite loop
  count, the pass and phase are not reliably computable — the exit is
  operator-timed. Direction: test what works, guard where needed, and if
  necessary offer a **loop-specific UI at load-to-time** that lets the user
  confirm which range and iteration each looping cue should be in before
  committing — effectively the state-position pointer made editable per running
  object. The honest fallback is also acceptable: **tell the user** that the
  target time is past a manually exited loop and load-to-time cannot know where
  that cue would be — a confused solver that says so is better than one that
  guesses. Not to be designed on paper; check how QLab behaves here first.

### 3.25 Audio engine: Tracktion Engine — decided

**Decision: Tracktion Engine (GPL-3 option) is the audio engine.** The decision
holds on one condition, which is the architecture: **Go.dot never asks TE to be
the show.** TE's timeline, tempo map and single transport are the wrong shape for
a cue list; every friction listed in earlier drafts came from imagining cues as
TE structures. Inverted — **Go.dot owns time; TE is a sample-accurate polyphonic
player with a plugin graph that Go.dot commands** — most of those frictions
dissolve.

#### One Edit, one transport, running continuously

The transport starts at the top of the show and is never stopped. Set a fixed
tempo and ignore it. Parallel cue lists do not need parallel transports — they
are different sources of launch commands against one running clock. This is
where drift immunity (§3.19d), sample-accurate scheduling, and a single timebase
for video and the 50 Hz tick all come from, for free.

*2026-10-25:* the fixed tempo is the Edit's and stays a unit — one beat a second
— whatever the show's music does. A show that needs a tempo of its own (the
author: *"We need to have adjustable tempo in Go.dot"*, so a cue can start on the
next bar as Live's do) has one in Go.dot: a **beat grid** laid over the same
running clock, its tempo and bar the show's, moved by a tempo cue, and asked for
cue by cue — *"Not all cues should be on the grid"*. Anchored by the first such
GO while nothing is on it (the author's pick of three). How it waits and places a
launch is *(proposed)*, namespace draft §122 (BEB–BEF). The Edit's tempo is
never touched.

#### Cues are launcher clips in pre-allocated slots on a fixed track set

**Fixed graph, dynamic content.** Launching a clip into an existing slot does not
change the playback graph; inserting clips or tracks *during* playback does, and
TE rebuilds its graph on structural edits — a rebuild on every GO would be an
audible tax on everything already playing. So the track set is fixed at show
load and only slot contents change.

- The cost is a **polyphony ceiling**: *N* tracks = *N* simultaneous cues. Every
  theatre playback engine has one.
- The launcher slots **are** the exclusive resources the §3.9c allocator hands
  out: prepare loads the clip into a free slot, GO launches it. Same object, no
  translation.
- *2026-09-07:* a track is a **voice** in §3.9e's sense. For a sampler group
  (§3.27) the claim is shaped differently *(proposed)*: the group declares its
  voices, claims that many tracks at entry, and preloads its members across
  those tracks' launcher slots. If the launcher keeps one playing slot per track
  — how Waveform's launcher behaves; **to measure** before the allocator is
  written — a member launching stops whatever its track was playing, which is a
  sampler's choke group for free.

  *Measured, PR 4.1, 2026-09-08 (M16, `docs/godot-namespace-draft-0.1.md`
  §13.14): it does **not**.* A track keeps both slots playing and they sum, so
  a member cannot choke another by sharing its track. Two shapes are left, and
  §13.15 names them: the group **declares its voices** and claims that many
  tracks, any two members sounding at once needing two; or **a claim per slot**,
  a bank of eight being eight voices. **The author's to pick before Phase 6**;
  Phase 4's allocator assumes neither.

  *Amended in 0.8, at the author's direction (2026-09-23) — decision Z,
  `docs/godot-namespace-draft-0.1.md` §9.* Answered: **one voice per armed
  member** — the second shape, a bank of eight being eight voices. A sampler
  group's arm claims a track for every member, and polyphony is bounded by
  `Show/Audio/@tracks` alone. A member that finds no free track **waits** — it
  shows *pending* in words and lands when one frees, the waiting claim §3.9e's
  voice row already promised a sampler group. The group does not declare its
  voices.

*Amended in 0.8 — `docs/spikes/spike04-graph-stability.md`, `spike01-bus-routing.md`.*
Both halves are now measured rather than assumed.

- **"Launching into an existing slot does not change the playback graph" is
  confirmed**, and it is provable rather than merely observed:
  `EditNodeBuilder::insertOptionalLastStageNode` is called on every graph build,
  so a counter on it measures rebuilds directly. Sustained launching into a fixed
  track set produced **zero rebuilds** at every track count, sample rate and
  buffer size tested, and already-playing material came back bit-for-bit
  identical. `Edit::TreeWatcher` is the exhaustive list of what *does* force a
  rebuild, and `TransportControl::ReallocationInhibitor` suppresses one while a
  batch of edits lands.
- **The ceiling has no width component.** Tracktion capped a track at two
  channels until v3.2.0; on the pinned engine that cap is gone and a track
  carries discrete multichannel content (verified to 8 channels, each carrying
  its own distinct signal). So a cue wider than stereo is still **one** cue in
  **one** slot, and "same object, no translation" holds for mono, stereo and wide
  cues alike.
- **The fixed-track-set discipline extends to routing.** Changing a track's
  output device is a structural edit and does rebuild the graph, so destinations
  are assigned at show load along with the track set, not per cue.
- **And to the plugin set** *(amended 2026-09-26)*. A plugin added to the set,
  taken out or moved after the graph was built changes nothing until **Load
  now** (`plugin.load`) rebuilds it - on the same interface, rate and block, only
  while nothing plays, the clock gapped for the moment it takes as for an audio
  settings change. Until then the entry says so, and a cue's inserts go by the
  slots the graph was built with.

#### Ranges are looping clips, and Go.dot places the boundaries

*Amended in 0.8 — `docs/spikes/spike03-join-quality.md`.* Measured, with three
results and one of them awkward:

- **The join is sample-accurate.** Two clips that are consecutive halves of one
  file reconstruct that file exactly across a follow-action boundary.
- **There is no `advance` verb in Tracktion.** Its follow-action vocabulary is
  rich but entirely self-triggered; nothing fires one programmatically. So
  `advance` is Go.dot calling launch on the next range's clip, which means a
  range list is *N* clips in *N* slots rather than one clip with *N* regions.
  §3.24's "nothing restarts, so the slot, fader binding, grade and bindings all
  persist" still holds — but that persistence is **Go.dot's**, not the engine's.
- **The boundary corrupts a short window of audio.** The switch happens on a
  block boundary while the *position* stays sample-accurate, so the damaged span
  is up to one block plus a fixed ~40-sample click-suppression fade — 0.67 ms at
  a 32-frame buffer, **3.5 ms at 256**. It scales with buffer size, so the range
  boundary's audible quality is coupled to the latency budget rather than free.

*Amended in 0.8, at the author's direction (2026-09-10) — the heading and this
paragraph; M12, `docs/spikes/spike03b-loop-joins.md`.* Each range (§3.24) is a
clip in a launcher slot of its own, armed looping, and Go.dot places the
boundary between them. Follow actions are not used. The clip's own wrap
measured cleaner than a placed boundary in all ten configurations M12 tried,
and a range that loops for ever has no end for a follow action to fire at.

#### Plugins and the rack are where TE earns its keep

Racks are a modular plugin graph; PDC, multichannel busses, VST3/AU via JUCE and
LV2 via JUCE 7 are present. Sandboxing (§3.18) is not built in, but TE allows
custom plugin types, so the **out-of-process host is a proxy plugin wrapping the
IPC** — real work that TE permits rather than prevents. **Watch PDC on live
input**: TE may insert delay to align a live track with the rest of the graph,
which is exactly what the rack path must not have (§6.1 #6).

*Amended in 0.8 — `docs/spikes/spike06-rack-latency-pdc.md`,
`spike07-proxy-plugin.md`.* **The PDC warning is confirmed, and it is the most
consequential finding of the seven spikes.**

Delay compensation is **global**. A plugin declaring 250 ms of latency on **one**
track delays **every other track's file playback by exactly 250 ms** — measured
at 50, 100 and 250 ms, identical whether the plugin sits bare on the track or
inside a Rack. The tracks stay perfectly aligned with each other, which is PDC
working precisely as designed; the problem is that "aligned" is achieved by
making everything late. **This collides with §4.1** — a reverb on a live
microphone would put its latency between the GO button and every cue in the
system.

**But it can be switched off, through the public API, with one call.**

```cpp
edit.setLatencyCompensationEnabled (false);   // tracktion_Edit.h:542-543
```

Measured across 50/100/250 ms of plugin latency, at 48 and 96 kHz, at four buffer
sizes, bare and inside a Rack — **every configuration gave a file-path shift of
exactly zero**. The latency track stays late by exactly its own plugin's latency,
which is that plugin doing its job; nothing else is dragged along with it. And
the Edit still *reports* the latency through
`EditPlaybackContext::getLatencySamples()`, so Go.dot can know the number and
apply an offset itself wherever it decides one belongs — §3.19c already
contemplates exactly that mechanism for video.

The call is wired end to end: `Edit::setLatencyCompensationEnabled`
(`tracktion_Edit.cpp:2416`) stores the flag and calls `restartPlayback()`, and
`EditPlaybackContext`'s `setNode` (`tracktion_EditPlaybackContext.cpp:205`)
re-reads it on **every** graph build and forwards it down to `SummingNode`,
`ConnectedNode` and `RackReturnNode`. It is not a private hook, not a fork, and
not something to ask Tracktion for: it is a documented method with the comment
*"Can be used to disable latency compensation when playing (it is enabled by
default)"*.

So this is a **configuration decision, not an architectural one**, and §4.1 is
satisfied without giving anything up. What it costs is that Go.dot then owns
alignment — which is what §3.25 says it should, since it owns time.

One genuine non-escape, recorded because its name suggests otherwise:
`Edit::setLowLatencyMonitoring` left the shift **unchanged**. Its mechanism is to
shrink the device buffer and **bypass** the listed plugins, i.e. remove the
latency by removing the plugin — incompatible with a rack whose purpose is to be
in circuit. It is the wrong lever.

**Scope: nothing before Phase 9 is affected either way.** PDC only engages when
something in the Edit *declares* latency. Recorded-media playback declares none,
Go.dot's built-in plugin set is its own to keep at zero, and the out-of-process
proxy (§3.18) declares zero by design. *2026-09-23:* Phase 9a brings the EQ and
the proxy forward (§3.18, decisions AD–AF); both declare zero, so the sentence
still holds. A plugin's own latency arrives uncompensated inside the proxy's
answer and is published as `plugin/latencySamples`.

The proxy plugin itself is **feasible and cheap**: a custom TE plugin type
wrapping a shared-memory round trip to a second process measured **0.9 µs** at
p50, held a hard deadline inside the audio callback, and survived the child being
killed mid-playback — degrading to passthrough exactly as §3.18 then described
(silence since 2026-09-26, §3.18's last amendment). It
declares **zero** latency deliberately, since by the paragraph above any latency
it declared would delay the whole show.

#### Rate, video, timecode

- **Varispeed** = speed ratio with stretch off (resampling). **Time-stretch** via
  Elastique or RubberBand, licence permitting.
  *Amended 2026-09-28 — namespace draft §22:* time-stretch is **Signalsmith
  Stretch** (MIT, vendored inside Tracktion), the only one of Tracktion's
  stretchers that reaches the twenty the speed allows and freezes at nought;
  Elastique and RubberBand stay declined. Both modes ride one patch to
  Tracktion that Go.dot's build applies (decision DQ): a launched clip asks
  Go.dot how far its source has played, so the speed is Go.dot's schedule,
  placed ahead like a launch - no custom clip type, and no curve inside the
  engine.
- **Video stays Go.dot's**, reading TE's playhead each frame (§3.19d).
- **Timecode chase** = TE's transport following MTC (Waveform does it; verify the
  engine exposes it). LTC is decoded by Go.dot and fed to the same mechanism.
  *Amended 2026-10-12 (namespace draft §60, AII):* Tracktion's transport follows nothing. Go.dot
  decodes LTC and reads MTC itself, measures each against its own clock, and steers each chasing
  cue - a jump through patch 0002's loop segments, a catch-up through the cue's speed.

#### Curves never enter TE

Go.dot's control graph evaluates fades and lanes at the tick; when a lane is
bound to a clip, it reads that clip's position from TE to stay locked. **No
custom TE clip type, no closed-factory fork, no `OSCClip`.** This removes what
was the single largest risk in the TE plan, and it was self-inflicted.

#### The Edit is generated, never stored

TE's Edit XML is a *rendering* of the show document (§3.20), produced at load.
The document is authoritative; the Edit is disposable. Undo belongs to the
document (an undo history per domain on the show document's own ValueTree,
§3.20) and never to the Edit's own UndoManager *(amended in 0.8, at the
author's direction, 2026-09-10 — `docs/godot-namespace-draft-0.1.md` §14.9)*.

#### Residual risks, stated

TE will keep offering tempo-based abstractions to route around; JUCE version
coupling is heavy; and if the launcher cannot start a clip at an arbitrary
in-file offset, load-to-time has a real gap (§6.1 #2). The alternative —
hand-rolling streaming, stretch, plugin hosting, PDC and multichannel routing on
bare JUCE — is the two-to-three years, and the existing RT experience is in
rendering, not DAW-style playback graphs.

*Amended in 0.8 — `docs/spikes/spike02-launch-offset.md`.* **The in-file offset
risk is withdrawn: the capability is present.** The launcher path passes the
clip's offset through (`EditNodeBuilder`, launcher branch), and a measured ladder
of offsets landed on the **nearest sample** to the requested position at both
48 and 96 kHz. Load-to-time can place a cue anywhere in a file and trust the
result.

What replaces it is a **cost**, not a gap, and it shapes where the work happens:
`IDs::offset` is in `Edit::TreeWatcher`'s restart list, so **setting an offset
during playback rebuilds the graph**, once per output device.
`LaunchHandle::nudge` does not, but nothing Go.dot exposes reaches it (M17,
PR 4.1, 2026-09-08). So load-to-time sets offsets **in prepare** (§3.12) and
stops and relaunches a cue already playing at the wrong offset (the arm-side
offset lands on the sample), which gives the prepare step a second, mechanical
reason to exist beyond anticipation *(amended in 0.8, at the author's direction,
2026-09-10 — a relaunch rather than a nudge; `docs/godot-namespace-draft-0.1.md`
§13.9 and §13.14)*.

The JUCE version coupling proved real in the other direction too: Tracktion
v3.2.0 does not build against JUCE 9, and Tracktion's own development branch was
still on JUCE 8 at the time of writing. Linux native multitouch is a JUCE 9
feature (`JUCE_USE_XINPUT`, XInput2 touch events), so **that surface is gated on
Tracktion adopting JUCE 9** and cannot be unlocked from Go.dot's side. *Unlocked
2026-11-02 (amended in 0.8): Tracktion's development branch moved to JUCE 9 on
2026-10-20 (`877e39c`), Go.dot followed it to Tracktion `a5e44996f5f` and the JUCE
it pins, `7ff644f` (9.0.4+26), with the loop and offset measurements re-run (the
wrap still exact, an offset still on the sample), and several fingers on Linux were
tried on a real panel.*

### 3.26 Authoring from a processor — Go.dot's own programming protocol

*Added in 0.8, at the author's direction (2026-09-06).*

Every section above describes Go.dot **commanding** a processor: a cue asserts a
value, §3.11 reads it back, §3.22 says how the processor described itself. The
other direction is missing, and it is the one a designer is in all afternoon —
sitting at WFS-DIY, having just found the position, the reverb send and the LFO
rate that work, wanting *that* to become a cue, or to update the cue currently in
rehearsal.

QLab has an answer to this and it is one of the reasons people script against it:
its OSC API can **create and edit** cues, not only fire them, so a remote client
can author a show. Go.dot should have the same capability, **in its own
protocol**, spoken first by WFS-DIY and then by the rest of the family.

**Most of the machinery already exists, and nothing new belongs at the transport
layer.** §4.11 makes every gesture a named command and §3.2 makes every client
equal, so `cue.create`, `node.set` and the rest are already reachable over OSC and
OSCQuery from any process that can address the engine. A processor writing a cue
is a client exactly as the tablet is a client.

Three things are missing, and they are what the protocol has to specify:

1. **A capture verb.** "Make a cue of what I am doing now" is one request, not a
   sequence of writes the processor composes. Go.dot answers it by asking the
   processor for the state it declares — §3.11's read-back, running in the
   direction it already runs — and writing a cue that asserts what came back. That
   keeps the knowledge of *what is worth capturing* where it belongs: in the
   processor, which knows which of its parameters are a scene and which are a
   preference.
2. **Where it lands, said explicitly.** A new cue where a cue made by hand would
   land - after the cue picked in the window, or at the end of the list on screen
   when nothing is picked (the author, 2026-10-19; namespace draft §92) - a new
   cue at the end of a named list, or an update to an existing cue by ID. The last is
   §3.10's "capture into a cue is an explicit *update cue* action, never a silent
   write-back", seen from the other end, and the rule survives the change of
   direction: **a processor may never silently rewrite a cue somebody is
   rehearsing.**
3. **What the processor may know about the show.** §3.23 already exposes a
   cue-list namespace to Choufleur — number, name, ID, tags. A processor authoring
   cues needs that same view and no more: enough to say "update cue 12.5", never
   enough to become a second cue list.

**Triggers are the same relationship seen from the other side, and OSC is the
carrier for both.** A processor that can author a cue can also fire one, and it
does so as §3.7 says — a trigger that never moves standby. MIDI stays in the
trigger vocabulary for the consoles that only speak it; it is **not** the route
between Go.dot and the author's own processors, which have a network and a
namespace and should use them.

**The licence direction is §3.23's, and here it costs nothing**: both ends are
GPL-3 and both are the author's, so the protocol can be documented and free
without either end constraining the other.

**Not scheduled**, and deliberately so. It belongs after the state solver (§3.13)
has settled what a cue's content *is* for a mounted namespace, because a capture
is exactly a solved state written down. Phase 11's integrations is the earliest
honest home for it.

*Added in 0.8, at the author's direction (2026-10-10), and built the same day.*
The author asked for it ahead of the solver, for WFS-DIY and S21_HiJack, to
replace the QLab path both already use. The capture is of what the **processor**
sends - its own scene, as it writes one into QLab - so it needs no solved state.
The contract both processors implement is `docs/godot-authoring-protocol-0.1.md`;
the decisions are the namespace draft's §56 (AEI-AEP the author's):

- **A processor declares itself as a device** (`mount.declare`): made from the
  datagram's address, its host and ports moved after, its name and switches the
  operator's. Go.dot fetches its OSCQuery description and keeps it in the show.
- **A processor writes a cue** (`cue.capture`): one OSC cue holding all its
  messages, where a cue made by hand would land, at the end of a list, or in place of a cue. **The
  identifier wins**: a cue that already holds it is updated where it stands, never
  silently elsewhere, which is this section's "update cue" from the other end.
- **Go.dot answers each with one message** to the device, and only these verbs
  answer. A refusal - the show locked, an address under no device - is said. A
  capture names the processor that sends it, so the answer reaches that processor
  even when another shares its computer (2026-10-17, namespace draft §56.6-56.7).
- **A processor fires by number too** (`cue.fireNumber`, `standby.setNumber`), as
  QLab's `/go "12"`.
- **A described device's tree is a menu, one per part of the path**, under an OSC
  cue's target - the author's QLab shape - and an enumerated value is a menu of
  its values.
- **Recall stays fire-and-forget**: a wait for the processor's own report that a
  recall landed is *(proposed)* (§6.9).

### 3.27 Sampler groups — strips, takeover and refresh

*Added in 0.8, at the author's direction (2026-09-07).*

§3.9a describes fader-start one cue at a time. The scene-sized form of it —
"for this scene, these eight faders are these eight sounds" — is the thing the
competitor table holds against QLab, and the author has shipped it once already:
WFS-DIY's Sampler is sets of cells, one set active per input, switched by a QLab
cue, with a set level over per-cell attenuation. Go.dot's form is a **group**.

**A sampler group is a scheduling mode, not a third container** (§3.6). The
scheduler launches none of its members; **the hand does**, from strips, in any
order, any number of times, several at once. GO on the group **arms** it: every
member is loaded onto a strip and the group runs until it is stopped. Everything
else a group is survives untouched — lifetime; header, which is where §3.12's
prepare horizon does the arming; footer, which frees the strips, voices and
channels; and the group trim of §3.6, which is the bank's **set level**. Its
members are ordinary media cues (audio; video *TBC* — opacity from zero is
fader-start for a picture, Phase 8's problem) and own their outputs, levels and
mappings as §4.12 requires. What reads as the group's direct out is §3.5's
bulk-edit view over its members, never a property of the group.

*Amended 2026-10-09, at the author's direction* (`docs/godot-namespace-draft-0.1.md` §49): **video cues
are members too** - any of them: a fill, a mask, a still, a movie, a capture (AAZ). **A strip's fader is
the picture's opacity**, along the fader's travel as a DCA's is (AAV). **It waits at the member's set
level**, the same rule and the same row as a sound's (AAW). **A still never ends by itself**: the strip's
MUTE kills it, as it kills a sound, and a stop cue stops it (AAX). **Which picture is on top is its
layer's number**, as for any video cue, the later on a tie (AAY). **A movie's locked sound comes with
it**, on a voice of its own from the moment the bank arms, so the press starts both on one sample and
the fader moves both (ABA). Proposed (§6.9): the bank's set level reaches its sounds but not its pictures
(ABC); a restart on a still does nothing (ABD); an armed bank's pictures read ahead (ABF); a picture
strip's colour is its picture's tint, and SELECT on a movie aims its sound (ABG); a still playing out
keeps its strip through a takeover, until MUTE (ABJ). *Built 2026-10-09* (namespace draft §49.7):
a pad brings a picture up on the sample it would start a sound; a movie waits for its sound's voice
and both leave together, a tick later (§6.11, M55).

*Amended 2026-10-16, at the author's direction* (namespace draft §74): **in a cart, a sampler group
holds any cue kind** - an OSC message, a MIDI program change, a script, a group - and a pad fires it;
in a show list it keeps to sounds and pictures. A cart's sampler groups are armed for the whole show,
as a persistent cue is asserted (§3.29) *(proposed)*.

**Strips.** §3.16's word for a fader or a pad. Each strip's role is the
layout's (§3.9a): a **DCA strip** is pinned; a **sampler strip** is filled by
whichever sampler group is armed, in member order, left to right. A member may
pin its strip ~~*(proposed)*~~ — "the gunshot is always the rightmost fader" is a
decision somebody may want to write down; derived from order is the half that
exists first. **A pad is a fader-start fader without a motor**: the same
binding at one bit, a *gate* endpoint (§3.16). ~~No pressure,~~ no XY.

*Amended in 0.8, at the author's direction (2026-09-25).* **A member names its
strip.** The author, with the D700 on the desk: *"I need to specify which track
goes where."* The member carries a `strip` row naming a fader or a pad; empty is
automatic. Placement is one rule, used by the arm, the re-arm and the menu
alike: members that name a sampler strip have it, the first in member order
when two name the same one; every other member takes the next sampler strip
nobody in its group has named, in member order. A name that is no sampler strip
of this layout — deleted since, or made a DCA strip — is no pin, and the member
is placed automatically rather than left silent. It is chosen from a menu on
the member that, like the direct-out menu (§3.9b), says what each strip carries,
*"what is the previous assignment in chronological order of the cuelist unless
it's free"*: another member of the same group, the member the nearest earlier
sampler group in the list put there, or free. Faders and pads are one menu. The
engine publishes both halves — `stripNow`, where the member is played from, and
`stripsBefore`, what the list put on each strip before its group — so the words
are computed where the rule lives.

*Amended in 0.8, at the author's direction (2026-09-23) — decision AA,
`docs/godot-namespace-draft-0.1.md` §9.* **Pressure yes, XY no.** Per clip and
off by default, velocity sets the level a clip starts at and pressure rides that
level while the pad is held — the trim a fader would ride, which is why the
sentence above already had the words for it; the author's own are *"a pad is a
fader without a motor."* The press and the release stay one bit. Per-note pitch
and XY stay out, with anything else that would make a pad an instrument rather
than a trigger with a level.

**Per clip, on the member's fader-movement trigger** (§3.7), edited across the
bank through the bulk-edit view so that nothing inherits downward:

| Attribute | Values | On a pad | On a touch fader |
|---|---|---|---|
| **release** | `hold` \| `playOut` | hold stops on release, with a short release fade so it does not click; play-out runs to the end | hold stops on release at -inf, §3.9a's fader-stop word for word; play-out means -inf is a mute and the clip runs to its end |
| **second press**, play-out only | `restart` \| `noop`, and `stop` *(proposed)* | as named | a start edge from a *parked* fader (§3.9a) |

A trigger that has no release — a fired command, an OSC message — on a `hold`
clip plays it out *(proposed)*; hold only means something to a trigger that can
let go. The same clip pressed from a second surface while held *(proposed)*: the
origin that started it owns it, a press from elsewhere is a no-op and so is that
origin's release — origin tagging exists for exactly this. Layering is absent
(§3.8).

*Amended in 0.8, at the author's direction (2026-09-25).* **MUTE on a sampler
strip is its kill switch**, not a temporary mute: *"kill as the X in the active
cue list panel"*. On a Mackie surface or a D700, a strip's MUTE sends `run.kill`
for the run holding the strip while something sounds there. That is the
running pane's cross, under the hand already on the surface. The member is
armed on its fader again for the next touch, as after any end. On a DCA strip,
and on a member armed and waiting, MUTE does nothing. **Its red light flashes
for half a second when it kills** (*"to have feedback on the killed sample"*).
A press with nothing to kill lights nothing, which is its own answer.

*Amended in 0.8, at the author's direction (2026-09-25).* **A sampler strip
meters what it plays, after the fader** (*"On the sampler fader displays of the
D700 can we have a post fader level meter too?"*). The level is measured, not
estimated: the loudest sample the voice's output stage sent, after its EQ, its
inserts, the level and the fader, taken once a tick and published as the run's
`meter`. A Mackie surface or a D700 draws it on the strip that holds the run, as
Mackie's own meter, about sixteen times a second while the strip sounds,
the loudest since the last message. It goes dark when the strip stops, and the
peak hold is cleared for each new run. DCA strips have no meter.

*Amended in 0.8, at the author's direction (2026-09-25).* **SOLO on a sampler
strip locks its bank to it** (*"The solo switch could be engaged on a track to
prevent other faders in the bank to trigger. The solo switch blink before the
sample is triggered. Stays on while it plays and is turned off once the sample
has finished playing or is stopped."*). The button sends `run.solo` for the clip
on its strip, as a toggle. While that solo holds, a press on any other strip of
the same bank starts nothing: a fader's touch, a pad, a member fired by name.
Several strips of one bank may be soloed at once. The solo belongs to the clip
and lets go by itself when the clip stops - its end, a stop, a kill, a release -
so a solo left on never outlives what it protected. Its light flashes while the
soloed clip waits for its start, is lit while it sounds, and goes out with it.
A performance and not an edit: nothing is written to the show.

**REC on a sampler strip sets where its fader starts** (*"Pressing Rec on a
sampler fader sets the starting level. Confirm with a LED pulse."*). The level
the fader is at is written as the member's `initialLevel` - an edit to the show,
one undo step - and the REC light is lit for half a second to say so. A locked
show takes no edit, and then nothing is lit.

**A sampler strip's ring is its clip's progress** (*"So use the rotary LED ring
then"*): filled from the left as far as the clip has got through the span it
plays, and empty when nothing sounds. The thin white bar at the top of a D700
screen, first asked for, is the D700's own mark of a lit SELECT - on while the
strip sounds - and cannot show a length. Turning the knob still does nothing.

*Amended later the same day (2026-09-25).* **SELECT picks the strip's sample
for the rotaries** (§3.16's EQ and Send pages), and **its light - the thin
white bar - is the pick**, on the one strip whose cue the rotaries are aimed
at, and no longer says the strip sounds: the ring's progress and the pulsing
colour say that. The strip's third row reads "picked". A lit SELECT pressed
again lets go. On an EQ or Send page the strips' faders, MUTE, SOLO and REC
keep their meaning; the rotary's press switches the control under it and never
starts a clip.

*Added in 0.8, at the author's direction (2026-12-19).* **A panel opened in the
window puts its page on the surfaces**, its key lit: the EQ panel the EQ page,
the dynamics the Dyn page, the send mixer the Send page, the chain the FX page.
Until then it went one way, the surface's page opening the panel. `*` puts it
down, **and so does the panel shut or left for one no page turns** - a
waveform, a fade: the surface goes back to its own page, the sampler, the DCAs
or the bindings *(the author's, 2026-12-25, a D700 on the desk; until then it
was left to `*`)*. Nothing is asked while the faders are flipped for automation
*(the implementer's, proposed)* (namespace draft §170, §193).

**Under the show lock, EQ and sends ride live and unsaved** (the author's
decision, against a recommendation to close the pages under the lock): a turn
on a locked show is heard at once and is written to nothing, like a fader's
trim, and so is a send added to a mix channel the cue did not send to. The live
values last until the show is unlocked; then the window asks, in one bar,
whether to keep them in the show - one undo step - or discard them, returning
the cues to their saved sound. The window's EQ panel and send mixer, and the
page, ride live under the lock the same way.

**Takeover.** Two modes, one attribute on the group that arms — the scene change
is where the designer is thinking about it, and §4.10 wants the decision in the
file:

- **group exclusive** — the whole group takes over; every other sampler group
  is closed.
- **strip exclusive** — only the strips this group uses are taken; the others
  keep whatever an earlier sampler group put on them. Several sampler groups run
  at once, each owning what nobody has taken from it, and a group that has lost
  every strip has nothing left to offer and **completes**, as an emptied round
  completes a loop (§3.6).

Taking over follows §3.9e's rules: **eviction is a close, not a kill.** The
evicted group launches nothing new; **a playing clip always finishes before its
strip switches** — however it ends: file end, release at -inf, a stop cue, Esc;
idle strips hand over at once; the new member on a busy strip shows *pending*
until it lands. At every handover the strip flies to -inf first (§3.9a). Two
sampler groups on different strips coexist, and §3.9c's conservative analysis
does not warn about successive banks on the same strips, because a sampler
claim declares its eviction policy and the overlap is the intended pattern. A
**stop cue** (§3.8) aimed at the group is the explicit disarm; no new cue kind.

**Refresh.** A GO on a running sampler group **re-issues the claims of every
member that has no strip, in the group's own takeover mode**. A complete group
has no such member, so the GO does nothing and decision N needs no exception. A
refresh cannot conjure strips the layout does not have — that is §3.9d's
banking question, unchanged; only claims lost to eviction come back. The row
shows *partially armed* (§3.6) in words, so the state the operator sees and the
action GO performs line up.

**Pointers and the solver.** GO on a sampler group advances standby to the next
sibling and never descends; members are refused by standby-set the way header
and footer cues are. Fader-start and pad presses fire without moving standby
(§3.5). Strip ownership under strip-exclusive takeover is history-dependent, so
load-to-time (§3.13) replays arms and refreshes in list order from the last
waypoint — which its forward walk does, provided a refresh is an event it sees.
A show-long soundboard needs none of this: a parallel list with only fader
triggers is live all night with no arm and no release. The sampler group is the
scene-scoped form.

*One sentence above — "members are refused by standby-set the way header and
footer cues are" — is flagged rather than amended (2026-09-16), because the
answer is the author's and they have not been asked.* §3.5 now lets the pointer
stand on any cue that is not in a header, a footer or a persistent section, and
a sampler group's members are none of those, so this refusal is the one place
the document still says otherwise. What the author was asked was whether a
member of a **timeline or automatic** group is a place to park, and they
answered *every group*; a sampler group is a scheduling mode rather than a
container, and whether the pointer may sit on a member the operator's own hand
launches is a question about what GO would mean there. It stays as written until
they say so, and nothing in this section is built either way for several phases
yet.

*Added 2026-09-23:* Phase 6 is that phase, and it builds the refusal as written
— `standby.set` on a member of a sampler group answers `not-a-stop` — which
remains the author's to overturn (`docs/godot-namespace-draft-0.1.md` §16.5).

*Answered 2026-09-26, at the author's direction:* a member is still not a stop —
the walk never enters a bank — but **parking on one lands on the sampler group
that holds it** rather than being refused (*"move the pointer to the group
instead of showing an error"*). A header's or a footer's cue lands on its group
the same way (§3.5); a persistent cue and a disabled one are still refused. The
document's own write of the standby stays strict — only the gesture is lifted
(`docs/godot-namespace-draft-0.1.md` §17.17, BH-BL).

*Added in 0.8, at the author's direction (2026-12-15) - namespace draft §168.* **A strip may
hold a pool.** Several members given one strip become a pool: a subgroup of the bank, drawn as
one, that plays one of its clips per press - in their order, or shuffled as a group shuffles
(§3.6), every clip once before any comes again. Pressed while the clip it started before still
plays, a pool either lets that clip play out under the new one or takes it out over its release
fade, as the pool says. A member given a strip another member holds, or dropped onto it, makes the
pool; a pool left with one member is a member again. A key, a note, a deck key or a sound is put
on the pool and plays the pool; two cues given one key still both start. *(proposed)* The pool is
a group of mode `pool` whose run holds the strip, its members armed under it, a voice each; its
fader is a trim over its members' levels; where it is in its order belongs to the run, and a bank
armed again starts it at its first clip.

**Voices.** Each playing member is a track (§3.25), and a full bank as one
track per cell is the wrong price; the group declares its voices, and the claim
shape is §3.25's *(proposed)* item, to be measured before the allocator is
written.

*Amended in 0.8, at the author's direction (2026-09-23) — decision Z,
`docs/godot-namespace-draft-0.1.md` §9.* Answered, and against the lean above:
**one voice per armed member.** Every member is armed on a track of its own when
the group is armed, so a press is a launch and nothing else — the premise of
§3.9a's fader-start — and the price the paragraph above objected to is paid in
tracks, which `Show/Audio/@tracks` bounds and the designer declares. A member
that finds none free **waits**, showing *pending* in words, and lands when one
frees (§3.9e). The group does not declare its voices: a strip's fader rides one
run's level, and a run's level is its track's, so two members sharing a track
would share a fader.

### 3.28 DCAs — an object of their own

*Added in 0.8, at the author's direction (2026-09-07). This settles the question
`docs/godot-open-questions-0.1.md` §3 left open: a DCA is neither a cue nor a
group.*

**A DCA is an object of its own, cross-cutting the hierarchy.** Audio cues,
video cues and groups may be **assigned** to one; DCAs may be assigned to DCAs,
so influences nest; and each assignment says **what the DCA controls on that
member and with what mapping**.

- **The arithmetic is §3.6's, unchanged.** A run's level is already its own
  plus every ancestor's trim; a DCA **adds terms to the same sum**, and a nested
  DCA adds its parent's term to its own. Sums are order-independent, which is
  the property that matters because cues arrive in whatever order the operator
  pressed GO. A cycle is refused at edit time.
- **Membership is a mark on the member, carrying its mapping** — not a list on
  the DCA. Assigning eight cues to a DCA is a multi-select edit (§4.12); the DCA
  object holds only a name, a role and a strip. Assigning a *group* adds the
  DCA's term to the group run's trim, which is what §3.6's derived exposure
  already is.
- **How a trim composes is a fact about the parameter's type**, not about the
  DCA: additive in dB on a level, multiplicative on an opacity, additive in
  metres on a position. It is the same derivation the relative-fade question
  wants (`docs/godot-open-questions-0.1.md` §2), decided once for both.
- **A DCA sits on a pinned strip** (§3.9a) and is a node like any other, so a
  show loaded on a laptop with no faders still has its DCAs on screen (§4.11).
  On release the trim parks (§3.6).

*Amended 2026-10-07, at the author's direction* (`docs/godot-namespace-draft-0.1.md`
§38): **an output and a canvas may be marked with a DCA too**, and each carries a
level of its own - an output's **trim** in dB, a canvas's **level** in percent
*(proposed)*. An output's gain is applied after everything has reached it; a
canvas's level takes its whole composite towards black at once. A DCA **counts at
each place** it is marked: on a cue and on the output it plays through, twice, as a
VCA on a channel and on its master would. And a **DCA strip's ring shows what the
DCA rides** as one colour: its sounds by their timbre (§3.30) weighted by loudness,
its pictures by their average tint, their opacity in it - a tenth of white while a
picture is up but see-through, so the rotary stays visible.

*Decided 2026-10-09, at the author's direction - not built yet, its own round after
video in a sampler group (namespace draft §49.8).* **The knob above a DCA strip
shapes what the DCA does**, which nothing used: a turn on the surface's own page
moved nothing. It sets two numbers, and **a press of it switches** between them,
the strip's screen saying which and its value and the ring showing it: **the
picture's curve** - in its middle the fader's straight travel as today, one way a
picture that comes in slowly at first, the other way one that comes in fast - and
**an offset in dB on the DCA's sounds**, so a sound can sit under or over its
picture on one fader. Both are **kept on each cue's mark of its DCA** - this
section's "what the DCA controls on that member and with what mapping" - so they
move through the show with the cues: a turn writes the cues playing under that
DCA now, one undo step, live and unsaved under the lock as the EQ page is; a new
cue starts straight, with no offset. A picture under two DCAs then takes each
one's curve in turn, multiplying, as nested trims on an opacity compose.

*Planned 2026-10-09* (namespace draft §50). The author's further picks: **one
curve and one offset per mark**, written by the knob above any DCA the mark
reaches - the cue's own, or one that DCA sits inside - the last turned winning;
**marks multiply** on a picture; and **the window's panel has the knob too**.
Proposed (§6.9): the rows' ranges and names, a curve law, an offset that never
lifts silence, within one mark its DCAs' trims adding in dB as before and across
marks the factors multiplying - a sampler member's hand a factor of its own - and
the press no longer resetting the DCA to nought on a desk. *Built 2026-10-09* (namespace draft §50.7), on the D700, a
Mackie desk and the window's panel, in the inspector and under the lock.

*Decided 2026-10-24, at the author's direction* (namespace draft §109). **The knob
reaches the outputs and canvases a DCA rides** as well: its sound offset moves each
output's trim, its picture curve each canvas's own curve - a canvas's DCA now has
one - each by the same detents from its own value, so several keep their
differences. A turn moves the playing cues' marks and these together, each place
counting as the DCA's fader already does. Proposed (§6.9): the canvas's row, the
outputs and canvases reached with nothing playing, a mark set where an output is
moved, both riding live under the lock. *Built 2026-10-24* (namespace draft §109.5).

### 3.29 Persistent cues — a section that is checked, not fired

*Added in 0.8, at the author's direction (2026-09-07). How the user sets them up
is deliberately not designed here.*

A **persistent cue** is the thing that should be running at all times and is
**relaunched if it is not**. It lives in a **section of its own** in the cue
list — not the header: a header fires once, ahead, and what it set is never
reset, while a persistent cue re-asserts. They are opposites on exactly the
point that matters. Typical content: an effect chain that must run all show, a
video overlay, a background bed, and — since §3.5 already says a list with only
event triggers is a background dataflow process — **an OSC or MIDI state
machine**, which is the deferred state-machine phase given a home and the
self-healing it lacked. §3.10's *persistent* binding lifetime is the same word
for the same reason.

**The rule, in one sentence:** a persistent cue is **asserted at every trigger
in the engine while its container runs**; the first assertion launches it, later
ones relaunch it if it is not running or re-send its state where the world
differs, and the container's footer ends it. *Asserted* is §3.13's
reconstruct-and-diff applied to a designated set at trigger time — the check
reuses the solver rather than a second mechanism. The section belongs to the
list; a group may carry one too *(proposed)*, the same mark giving act-scoped
persistence for nothing. Checking at triggers rather than every tick is
deliberate: a tick-rate check makes a stop impossible, a trigger-rate check is
human-paced, and a timecode list firing makes it as frequent as anyone needs.

What suspends the assertion, and what does not *(the first two amended in 0.8,
at the author's direction, 2026-09-10 — decision S,
`docs/godot-namespace-draft-0.1.md` §9)*:

- a **stop cue** in the list before the standby, aimed at the persistent cue,
  does: it is the last writer, and the document holds the decision (§4.10);
- a **kill from the running pane** does, run-local like a prune and for the
  session, until a load-to-time re-solves the list and lifts it; otherwise the
  operator fights the machine (decision S, 2026-09-07);
- a **double Esc** does not: the next GO restoring the declared world is the
  point of declaring it, and it is §4.4's price of an emergency, paid once;
- **Esc** on a persistent *media* cue is a **pause** *(decided by the author,
  2026-10-02; built as K8, `docs/godot-namespace-draft-0.1.md` §23.17)*: a stop
  that remembers its position, resumed at that offset by the next assertion —
  load-to-time's operation at load-to-time's cost (§3.25: offset in prepare, a
  relaunch when already playing). It still comes down over the panic fade like
  everything Esc takes. No footer runs on a pause. The position is the cue's own
  playhead at the press, carried on the logged assertion, so a replay resumes at
  the same second; a cue with ranges carries on inside the range it was in, at
  the same point and in the same pass; and the cue comes back over §3.32's
  0.1 s de-click *(2026-10-02, K8's review: the playhead and the loop are the
  author's answers, replacing a count of ticks at the cue's speed and a range
  resumed at its start)*. For a mic, a still, an effect chain or a data process — OSC
  and MIDI included — there is nothing to remember and the resume is a relaunch.
  A load-to-time forgets the position (it re-solves the world), and so does a
  double Esc, which on a persistent cue stays what it was: stopped at once, back
  from the top at the next GO. Esc also takes back an assertion a step just
  before it had opened, as the double Esc does: the next step is what puts the
  section back. §4.4 says so in one sentence.

A relaunch is a **machine action**: logged with its origin, shown on the run,
and it never moves standby (§3.5). A stateful data process — a counter, a latch
— loses its state on relaunch and restarts at its resting state (§4.6); the
solver cannot rebuild it, because the stream that fed it is not in the list. A
stateless transform relaunches for free, and §4.9 holds either way *(2026-10-09:
the data process is the process cue, §3.21 and namespace draft §51; a relaunch
opens its patch again, from its beginning)*. Persistent
rows are not GO targets; the cursor skips the section as it skips a footer.

*Amended 2026-10-12 (namespace draft §60, AIW):* a **time group** may stand in the section: asserted,
it is armed at the first step and stays armed all show, its members starting when the code reaches
their time; Esc stops it rather than pausing it, and the next step arms it again.

**Why sampler groups, rack channels and persistent cues share one design.** Not
economy of mechanism: it is that everything that runs has a row in a list, a
run in the running pane, a lifetime a footer ends, the same three stop levels
and the same solver as any other cue. A sampler bank, a rack chain and a state
machine differ only in what starts them. That is what keeps them from being
panels bolted onto the side of a cue list.

*Amended in 0.8 (2026-09-26), with the live rack (§3.18, `docs/godot-namespace-draft-0.1.md`
§18.8).* A mic cue is asserted as a media cue is, and its resume is a relaunch: an input has no
position to remember. Drawing it found two places where the code did not do what this section
says, both fixed with it: a **double Esc suspended every persistent cue** for the session — it
marked runs killed, which is how the running pane's kill suspends — and a **load-to-time ended the
section's runs**, which the solver does not plan, leaving them silent until the next GO.

### 3.30 Spectral colour — timbre on the waveform, in Gogo, and on the strip

*Added in 0.8, at the author's direction (2026-09-09).*

Samplitude colours its waveforms by spectrum and not only by level: dark —
black, purple, deep blue — for low frequencies, rising through red, orange and
yellow to green. A pure tone comes out saturated; a broadband noise comes out
grey, because its bins mix. The author has read waveforms that way for years
and wants it in three places: the **editor's waveform**, the **Gogo progress
bar** of a running media cue, and the **colour of the strip** a running cue
sits on — so that a desk of eight sampler faders says at a glance which is the
bass bed and which is the high effect, and nobody guesses.

**The analysis.** Per window, on a log-frequency axis: the **spectral centroid**
gives the hue along the ramp, the **spectral flatness** gives the saturation —
a sine saturated, noise grey — and amplitude stays what the waveform's shape
already carries. **Lightness is monotonic with frequency**, dark low to bright
high, which the ramp already nearly is, and that is what makes §4.8 hold on its
own terms: a colourblind operator still reads low from high by brightness, and
the hue is the extra. Timbre has no other carrier, and it is an aid to mixing
rather than a state the show depends on — which is the honest reading of the
rule.

**It is a cache, not document content.** §4.10: the document holds what
somebody decided, and an analysis is regenerable from the file. So it lives in
a **cache beside the media, keyed by content hash**, like a peak file — §3.20's
derived state, never in the show — built by a **background job at import**,
off the audio thread (§4.2) and off the GO path (§4.1) the way plugin scanning
is off the show. Show load never waits for it; a clip whose cache is missing
draws grey until it arrives. The analysis of files no longer in the media folder is swept away by
itself when a show opens, and on demand from the Show menu (namespace draft §52,
*added 2026-10-10 at the author's direction*). Stored as a **pyramid** — one window per hop at
the finest level, then halvings — so the editor at any zoom and a forty-pixel
Gogo bar both read one level and nothing recomputes. PR 4.1's `MediaInfo`
side table, keyed by path and already holding a file's duration, is where the
cache is looked up.

**Gogo** draws the bar from the pyramid at the bar's width, per range for a
ranged cue (§3.24), and the playhead over a coloured bar answers *where in the
clip* without a number being read.

**The strip is a binding, not a D700 feature.** A run **publishes its timbre**
— hue and saturation at its current position — as a read-only node beside
`/godot/run/<id>/position`, updated on the tick thread by a table lookup (§3.4:
control rate, two values per running clip). The **layout binds it to the
strip's colour cell**, the cell §3.16's display vocabulary already has, so a
Stream Deck tile, the tablet row and the Gogo row show the same colour for
nothing, and the D700's master dial follows the same rule. The profile
**quantises and rate-limits**: a colour is sent only when it has moved a
visible step and no faster than about ten times a second.

*Corrected 2026-09-10.* On the D700 the colour goes **over MIDI** — note-on at
the element's own button note, 7 bits per component, by physical position, with
no provisioning and no pacing. The HID route this paragraph first named is not
needed. The colour-bearing element of a strip is the **encoder surround above
the fader**: the fader and its buttons are single-colour, so that is where a
strip's timbre shows. The firmware's idle animation takes the LEDs back when
nothing drives them, so the profile re-asserts — a timbre binding does so
anyway while a clip sounds, and at idle the profile repaints on a timer. MCU
SysEx `0x72`'s eight colours are too coarse for timbre, and a generic MCU
profile says so rather than approximating
(`docs/godot-asparion-d700-protocol-0.1.md` §4).

*(proposed)*, the author's to take: **authored colour at idle, timbre while
sounding**, with timbre a layout option that can be off, so a desk that uses
colour for provenance keeps it.

*Amended in 0.8, at the author's direction (2026-09-25).* **While it sounds,
the strip's colour pulses with how the sound moves, not with how loud it is.**
*"Can the brightness of the RGB LEDs be modulated by the sound level or
variations of it? … Don't use the full 16 or 24 bit resolution. It can be
squashed, but variation/modulation is a better clue."* The hue and saturation
stay the timbre's. The brightness follows the clip's own envelope: the engine
publishes, for each run, the analysed peak where it has got to, in dB below the
file's loudest moment (`run/envelope`, before the fader and any DCA). The
profile keeps a slow average of it over about 0.6 s: a steady sound rests at a
middle glow whatever its level, a rise above the average flashes towards full,
and a dip dims towards a floor, never dark, because dark is silence. A flash is
held and released over a few hundred milliseconds, so the ten-a-second colour
limit above cannot skip it. The resting glow, the dB range, the floor, the
average and the release are the bench's to tune (`SurfaceProfile.h`).
**Half of the light is the level, half the movement** (*"The low level sounds
with a little variation come out with as much variation in the lights as a
more dynamic sound. Maybe make part of the LED level match the long term level
of the music and the other 'half' the shorter term variations"*). The
envelope is in dB below full scale. Its average over about three seconds,
squashed between -48 and -6 dBFS, is half of the brightness, so quiet material
glows low. The other half is the rise above a 0.6 s average, measured against
how far the sound has strayed lately. That measure adapts, so a dense loud
passage still shows its movement (*"at louder volume the modulation gets a bit
lost"*), but it never counts less than 4 dB as a full swing, so a quiet sound
that barely moves stays nearly still. **What the LEDs are sent is shaped for
their light** (*"The white 'looks' louder. I think the LED's of the D700 are
not super linear and not all channels match totally"*): the total light is
held to one and a half channels' worth, since white lights all three; each
channel has its trim; and the response is straightened by a gamma of 2. All of
these are the bench's numbers.

**And noise is grey wherever it sits** (*"the colours … don't desaturate on a
broader, noisier signal which I find quite a telling visual cue"*). The
saturation was one minus the spectral flatness of the whole band, which reads
only white noise as grey: a hi-hat, breath, rain or rumble is noise in part of
the band, and the near-silent rest made it vivid. It is now how tonal the
sound is where its energy is: each bin against its own neighbourhood, a ninth
of an octave either side, weighted by that neighbourhood's power. Noise of any
colour or bandwidth reads grey, a tone or a harmonic sound vivid. **Below 200
Hz sound reads by its pitch**, never as noise: the analysis window cannot tell a
tone from noise there, and the ear hears a thump or a note rather than hiss.
A sub-bass pulse had come out grey beside Samplitude's dark blue (*"It's like
pulsating bass drum"*). A rumble reads coloured too; that is the price. The
stops lean blue as well (*"I would bias a bit towards the blues"*): deep blue
to 250 Hz, red not before 800 (the analysis's format version 4; every file is
analysed again once).

**The waveform's height is finer than its colour** (*"Can the waveform be more
precise in level, not colour when zooming in"*). The same pass keeps, for every
64 samples, the lowest and the highest sample, in sixteen bits. It is halved
into coarser levels as the colour frames are, and cached beside them
(`<hash>.tpk`, beside the `.tpy`, which the page reads unchanged). A zoomed-in
waveform takes its shape from that trace, lowest to highest rather than
mirrored, and its colour from the colour frames. Before, the height was a frame
of 1024 samples and eight bits: a staircase when zoomed.

**A test exists before the UI does.** A 1 kHz sine must come out saturated at
1 kHz's hue, white noise grey, and a sweep must walk the ramp — a black-box
check on the cache alone, in the style of the routing spike, and where the work
starts when it is scheduled: Phase 5 for the cache, the editor and Gogo; Phase 6
for the strip.

### 3.31 Live sampling channels — a take, its layers and its loop

*Added in 0.8, at the author's direction (2026-09-26) — decisions BZ, CA, CB, CC, CD and CF, and the
implementer's calls CQ to CT, `docs/godot-namespace-draft-0.1.md` §19.* The author's words: *"live
sampling channels that can take in an input, loop with continuously variable in and out points with
pre-recording and post-looping/playback effects."*

A rack channel (§3.18) may carry a **recorder**, and a mic cue on it becomes a sampler of what it
hears. The channel's plugins sit on either side of the recorder: **before** it, printed into what is
recorded, and **after the player**, heard as the loop plays and changeable without recording again.
Go.dot's own EQ is after the player.

- **A take, and layers on it.** *Rec* records; *Rec* again — or *Loop* — closes the take and loops it
  between an **in** and an **out** point; *Rec* while it loops lays a new pass on top, a **layer**,
  and *Undo* takes the top layer off. *Clear* empties the channel. Rec never destroys a take: only
  Clear empties, and Undo takes one layer at a time. The longest take and how many layers a channel
  keeps are declared on the channel, and their memory is set aside when the show opens, never
  during it. *(A single take, replaced by the next Rec, was recommended; the author chose layers.)*
- **The loop moves while it plays.** The in and out points are ridden continuously — from the D700's
  **Loop page** (in, out, a rotary sliding both and keeping the length, and the level), the take's
  picture in the window, the master dial — and the loop plays on through every move, every wrap
  crossfaded so that no move clicks. The points are the channel's for the night, like the take, and
  not rows of the show.
- **Cues and hands drive it.** GO opens the sampling cue — its input and both chains live — and does
  with a take already on the channel what the cue says: wait for a hand (the default), loop it, or
  clear it for a fresh one. Record, loop, overdub and clear come from transport cues aimed at it
  (§3.8) and from the hands — the D700's Rec, the window. Esc ends it through its footer; a double
  Esc stops everything that sounds and unmakes nothing recorded.
- **A take is tonight's** (§4.10): it lives in memory for the session and belongs to the channel, so a
  later sampling cue on the channel finds it; **Keep** writes it into the show's media as a file,
  which a media cue can play — and *Keep as cue* makes that cue, looping at the take's points. The
  Keep is the decision; the take never was.
- **Not a DAW** (§1): one take a channel with its layers — no editing, no arrangement, no second take
  beside the first.

What it costs: a take's memory is its length times the rate times the layers kept plus one — sixty
seconds and four layers at 48 kHz is 115 MB a channel — held for the session whether or not anything
is recorded, and a channel that has used every layer refuses another pass until one is undone.

*As built, 2026-09-27 (namespace draft §19.11):* all of the above, in seven stages - the recorder, its
place in the graph, the take verbs and transport cues, the take's picture at the foot of the window,
the Loop page on the D700 (on its Pan button), and Keep, which writes a take and its layers into
`media/takes` as a float WAV and, as a cue, adds a media cue looping it at the take's points. Rec and
a layer are not refused while Keep writes the file; Undo and Clear wait for it. Measured (§6.11,
M41–M44): a minute and four layers is 115.7 MB at 48 kHz, set aside in 33 ms when the show opens; a
block of a loop with sixteen layers costs 56 µs of its 2667; a wrap on a sine steps no further than
the sine does; and a take starts on the sample Rec was placed at. What waits for the bench is the
D700's own buttons and the page's law for a point.

*Added at the author's direction, 2026-10-22 (namespace draft §105):* the longest take is typed, up to a
day, and the takes together are given no more than half the computer's memory, a channel past that line
recording nothing and saying why. And a take plays from **pads**: a media cue may name a sampling
channel's take instead of a file, and plays a slice of it - its first range, kept in the show though the
take is tonight's - as a sampler member, a cart cue or a key plays any sound, through its own EQ,
plugins and sends. A pad hears the take and its closed layers mixed and never past the record head, so
one can fire while the take still records; *Pad from loop* on the take's panel makes one at the loop's
points; and Keep moves every pad on the take onto the kept file, its slice unchanged, in one step.

### 3.32 Doh! — taking back the last GO

*Added in 0.8, at the author's direction (2026-09-30), with his answers of that evening and of
2026-10-01 — the decisions, the inventory of everything a GO leaves in flight and the named
limitations are `docs/godot-namespace-draft-0.1.md` §24.* Each of the author's rules below names the
day he decided it; what is the implementer's call is marked so, and is the author's to overrule.
*Named **Go Doh!** until 2026-10-02, when the author made **Doh!** its name ("Doh! is officially
its name" — Godot's GO, and Homer Simpson's); §4.4 says it so too. The command stays `go.doh`.*

GO was pressed before its moment — a line misheard, a standby taken for a go — and the cue is
already playing. Esc would stop it, and everything else running, footers (§3.6) and all, and leave
the pointer past it. **Doh!** takes that GO back instead: the pointer returns to the cue, what
the GO started is held where it is, and what it changed is put back — inside Go.dot always, and on
another department's device only where that device, or the cue, says take back (below). The next GO,
the one the operator meant — called here the **corrected GO** — carries on.

It is §4.4's third level of stop, aimed at the failure that happens weekly: a trigger fired ahead of
time. Of §3.7's triggers, this version takes back GO alone (the author, 2026-09-30); a timecode,
clock, OSC, MIDI, fader or pad trigger fired early is a later version's to take back, and one fired
after the GO makes Doh! refuse (below). And it answers §4.5's revert of a GO: honest that the audio
already escaped, and whole in Go.dot where nothing has been heard yet. By the author's choice
(2026-10-01), §4.5's re-assertion of pre-GO state stops at a device left to its operator, where
re-asserting it would *"do more damage than the light operator handling the damage"*.

Below, a **scene** is a group (§3.6) that one GO starts from its row, and an **act** is a manual
sequence group the operator is stepping through, GO by GO.

**A gesture of its own** (the author, 2026-09-30). Doh! is a named command, `go.doh` (§4.11),
with its own button and its own key, and Undo never touches a GO. On the desktop the button,
labelled **Doh!**, sits to the left of PANIC (the desktop's Esc; pressed twice, a double Esc), a
row's width of air between the two so a hurried hand cannot find one for the other (the author,
2026-10-02: *"to avoid a total disaster"*), and the Show menu carries it too. While a GO can still
be taken back, the button names its cue and wears a colour of its own, fading to the idle look as
the window runs out and disabled once it is over (the author, 2026-10-02) — the colour never alone:
the cue it names, the seconds left in its tooltip and the disabled button say it too (§4.8). Its
key is **F9**, one press however long it is held *(implementer's calls: no text editing and
no walk through the list reaches F9, and it is far from GO's Space bar; the key and the button's
look are the author's at first look)*. On the D700 it waits for a bench session, and is never a
double press of PLAY *(implementer's call)*: a double press is the very fault it mends.

**The last GO, inside its window** (the author, 2026-09-30). It takes back the last GO only, and
only for a set time after it: `/godot/list/dohWindow`, a show setting on Show settings > Playback,
directly after the GO debounce (§3.7). The window is ten seconds unless the show says otherwise,
from nought to sixty, and nought turns Doh! off *(implementer's call)*. Which GO counts as the
last, where Doh! acts and what forgets the GO are implementer's calls too: the last GO is the last
one that fired something, on whichever list — a refused GO, or one with nothing in standby, is none;
Doh! acts on the list that GO moved, whichever list has focus by then; and a jump on that list
(load-to-time, §3.13) forgets the GO, having rewritten the history it lived in. A press that cannot
be acted on is refused, and the transport line says why: too late, nothing to take back, pressed
again too soon, the cue gone or no longer one the pointer may stand on (§3.5), or, in the author's
words, *"a trigger fired after the last GO"* (below). Doh! is accepted under the show lock, which
stops editing and not the show, and while the interface is reconnecting, as Esc is (§6.2): the
pointer goes back at once, and the rest waits for the device *(implementer's calls)*.

**A trigger after the GO** (the author, 2026-09-30, evening). After a trigger other than GO (§3.7),
or a fire by name, on the same list following the GO, Doh! is refused with a sentence — *"a trigger
fired after the last GO"* — so a correct GO is never undone by mistake. Taking back triggers is for
a later version. A sampler pad (§3.27) counts: a pad fired by name or by a trigger, and a hand on a
pad of the bank the GO armed, since that GO is being played *(implementer's reading, the author's to
overrule)*; the GO's own start cues firing their targets do not *(implementer's call)*.

**What goes back on the list.** The pointer returns to the cue the GO fired — §4.5's "restores
standby". With it *(implementer's calls)*: the list's record that it ran out (§3.5) is as it was
before the GO; the GO debounce forgets the mistaken GO, so the corrected GO is never refused as too
soon; the list's history (§3.13) loses the GO and records the Doh! in its place, so a later jump
does not bring back what was taken back; the strips, slots and voices the GO's runs held (§3.9e,
§3.27) are let go as those runs come down, by the ordinary rules — §4.5's "releases bindings"; and
the list's persistent section (§3.29) is checked again at the restored pointer, so a bed the GO's
stop had suspended comes back — §4.5's "re-asserts pre-GO state".

**Was any of it heard?** What the GO started is sorted by one question: had any of it reached the
room yet? It has when a media or mic cue it started has begun to play, or when a MIDI cue it started
has gone out to a port that **plays sound** — a toggle on each MIDI port, on its row in
Show settings > MIDI and saved with the show, because nothing on the wire tells a synth from a
lighting desk (the author, 2026-10-01, morning: *"Should we have a toggle for this rather than
assume?"*). It is off unless set *(implementer's call, as is its place)*. Lighting, OSC, and MIDI to
any other port are never heard, however long a scene of them has visibly run, and whether a cue was
heard never depends on the Doh! setting below.

- **Heard: paused, and carried on** (the author, 2026-09-30). It comes down over the panic fade
  (`/godot/audio/panicFade`, the one Esc uses) with no footer and no post-wait, and nothing is
  killed — a mic's tail rings as under Esc *(implementer's call)*. The corrected GO carries it on
  from where it was when Doh! was pressed, the part that faded heard again *(implementer's call)*,
  and brings it in over a **0.1 s de-click** — just long enough not to click — rather than a fade-in
  (the author, 2026-09-30, evening). A paused media cue is armed again at that point as soon as its
  old voice is free, so the corrected GO is as instant as any armed GO, and a GO pressed while a
  sound is still fading brings that same sound back up, unless something else has asked it to stop
  since *(implementer's calls)*. A heard scene is paused with everything in it and set going again
  at the corrected GO: what had finished stays finished, what was sounding comes back where it was,
  what was due is due at its remaining time, and what it had fired — stops (§3.8), fades on cues
  outside it — fires again from its start *(implementer's calls)*. Its sends follow the Doh!
  setting (below); those sent again go out as a burst at the corrected GO, one tick apart per
  address *(implementer's call, the author's to overrule)*.
- **Not heard: taken back exactly** (the author, 2026-09-30, evening — §4.5's *"fully recoverable"*,
  and the common case). A cue still in its pre-wait, a sound still arming, a scene whose header had
  made no sound yet, a scene of lighting or OSC cues only: each is handed back as it was before the
  GO — the same armed sound, the same prepared scene with its values still on the desk — and the
  corrected GO is the rehearsed one, its pre-wait counted again and its header run again, sending
  nothing of what had already reached a device left to its operator (below). This is what §3.12's
  horizon gives Doh! to recover: the GO had only committed what was prepared, and the commit is
  handed back.
- **Only what plays is held.** A fade, a stop, a memo, or an OSC or MIDI cue the GO fired is not:
  what it did is put back — an OSC or MIDI cue's only where it can be, on a device that takes back —
  and the corrected GO fires it again from its start *(implementer's call)*. An OSC or MIDI cue left
  to its operator runs again with its timing and sends nothing (below).
- **A second Doh!** means the corrected GO starts the cue from the top (the author, 2026-09-30,
  evening): a short effect caught part-way carries on, and a second press is how to have it whole.
  It leaves nothing armed at the old point for a GO to launch. A press within the GO debounce
  (`/godot/list/goDebounce`) of the Doh! before it is refused as a bounce or a held key, so it is
  never taken for the second press *(implementer's call)*.

**What the GO changed elsewhere is put back as it was** (the author, 2026-09-30): a cue it stopped
or faded comes back to where it would be now, fading in — over the panic fade, where a paused sound
arrives over the de-click (the author, 2026-09-30, evening) — and each value it wrote on a desk goes
back to what the desk held before the GO, on a device that takes back (below). With it
*(implementer's calls)*: speeds and DCA trims (§3.28) it moved return to where they would be; a stop
it issued that has not landed is called off; a sampler bank it closed opens again; a Rec or a Loop
it pressed on a sampling channel (§3.31) is undone by its exact inverse; and what somebody else has
changed since — a hand on the desk, another cue's fade — is left alone and named. **An act the GO
ended**, by firing its last member or stopping its last sounding one, is brought back to life with
its footer undone, so the corrected GO joins it: its header does not run again, and its footer runs
once, after it *(implementer's reading, the author's to overrule)*. **A sampler bank its stop cue
disarmed** is armed again, its header not run again, and each clip it was playing comes back on its
strip where it would be now, fading in over the panic fade at its fader's level — a hold clip only
while the hand that held it has not let go of its strip since; a clip a stop cue stopped on its own
comes back in its bank the same way (the author, 2026-10-17; `docs/godot-namespace-draft-0.1.md`
§77). A time group the GO stopped is still not brought back.

**What reached a device is its operator's** (the author, 2026-10-01). His case: *"on a show I had
OSC cues sent to the light board that triggered the lights, sometimes sequences, not just a simple
change of levels. This could mean moving heads had been repositioning before being lit that would
fly back to the beginning of a sequence. In this case fixing with Doh would really do more damage
than the light operator handling the damage."* Asked, he answered *"I would have a default per
device that can be overriden at cue level"*; when nobody chose, *"Always leave to its operator"*;
and on sending again, *"a cue level toggle to override the recall with a Doh rather than hard
rules"*. So:

- **Every network device and every MIDI port has a Doh! setting**: **leave** — to its operator,
  the default for every device whatever its kind — or **take back**; on screen, **Meh** and
  **Undo(h)** (the author's words, 2026-10-02). Each OSC and MIDI cue — and any
  cue kind that comes to send to a device — follows its device, or overrides it either way. The
  setting is saved with the show, and set on the device's row in Show settings (the Network devices
  and MIDI tabs) and in the cue's inspector *(its place, the implementer's call)*.
- **Leave**: nothing the cue sent to that device is put back, the corrected GO does not send it
  again, and Doh! names the device and the cue as left to its operator. The corrected GO still runs
  the cue, its pre-wait and post-wait with it, so the scene around it keeps its timing; it sends
  nothing *(implementer's call)*.
- **Take back**: what the cue wrote is put back where it can be — a value on a device that describes
  itself (§3.11) — and the corrected GO sends the cue again. This is the author's answer of
  2026-09-30, evening, now for these devices and cues only: what cannot be taken back — a MIDI
  message, an OSC event (§3.3), anything sent to an opaque device (§3.11) — is sent again by the
  corrected GO, which behaves exactly like a first GO for it, and Doh! names it
  *"could not be taken back"*.
- **The rollback** (the author, 2026-10-03). What takes a desk back is not always what was sent
  again in mirror: *"we might send a go back command or a different cue or scene number if for
  instance the light board has autofollow cues after the last one sent. So we don't restart the
  whole chain"*. So under Undo(h), a device and a cue can carry a **rollback** — a message of the
  cue's own kind, written as its message is — that Doh! sends to the device in place of *"could not
  be taken back"*, for what nothing can read back (a value the device reads back is still put back
  exactly, *implementer's call*). In his words: *"We could have a default for the device that is
  in the editable Doh rollback field. If the device default is left blank then the previous message
  is in the field and can be edited too. This way a general go back command overrides at the device
  level, but can be edited. Otherwise the previous command is the cue's default and can be edited for
  an intermediate cue number for instance."* So a device's rollback, blank unless set, is a desk's
  general go-back command; a cue's rollback field shows its device's when there is one, otherwise the
  **previous command** — what the last cue before it in the list sent to the same device
  *(implementer's reading, the author's to confirm)* — and either can be edited there. It is written
  ahead, in the cue and on the device's row, never at the moment of the Doh!; the corrected GO sends
  the cue again, as under Undo(h) (the author, 2026-10-03: one slot, the rollback only). With it
  *(implementer's calls)*: the field stores only what somebody typed (§4.10), the rest is shown as
  what will be sent; the previous command is read from the document's list order, not from what this
  session happened to send; a GO that sent one device several messages — a scene's cues 12 then
  12.5 — gets one rollback per device, the first sent cue's, since it alone names where the desk was
  before the GO, and when that cue has none nothing is sent, since a later cue's previous command is
  a state the GO itself made; a cue with no rollback and nothing before it is *"could not be taken back"* as
  today; a second Doh! sends nothing more; and the rollback each Doh! sent is in its report.
- **Only what had already left is concerned** *(implementer's reading, the author's to confirm)*.
  What the early GO had not sent yet is no device's: it goes out on the corrected GO's clock,
  whatever the setting, so a lighting scene like the author's, caught part-way, leaves its first
  cues to the light operator and sends the rest at their time. What the standby pre-sent ahead of a
  GO follows §3.12's rule whatever the setting, unless the GO had committed it and its scene is then
  paused or ended: then it goes back only for a cue that takes back. Only a device declared
  anticipatable (§3.3) is ever pre-sent to, so a lighting desk sees none.
- **What Go.dot plays and processes inside itself is always taken back** — media, mics, levels,
  speeds, DCA trims, the cues it stopped. The setting is only about what leaves Go.dot for a device,
  and it is Doh!'s alone: a jump, a fire by name, a trigger, Esc and a double Esc send and stop
  as they always have *(implementer's call)*.
- **It is read once**, when Doh! is pressed, and Doh! says then what will happen; a setting changed
  afterwards changes the next Doh!, not this one *(implementer's call)*.

*Three readings of his answer were the implementer's, and two are now the author's* (2026-10-02):
**one setting with two consequences** — put back, and sent again — stays one: it is only a default
switch, and as much as possible is left to the operator; and every device leaves by default,
**Go.dot's own external processors included** (§3.11; a WFS-DIY among them). The third is still his
to confirm: a **second Doh! that keeps what was left** to an operator while it forgets the resume.

**What could not be put back is said once** *(implementer's call)*, after the Doh!, on the transport
line and in the log: what could not be taken back and will be sent again, every device and cue left
to its operator, a value somebody else has changed since, a Rec, Loop or Clear that cannot be
undone, a scene that comes back only once it has ended, and a scene or an act that could not be
brought back.

**The list remembers the resume** *(implementer's calls)* and shows which cue the corrected GO will
carry on. Reading ahead with the arrows keeps it; a GO on another cue of the list, a jump, the cue
fired by name or by a trigger, or a second Doh! forgets it — the second Doh! the resume only, never
what was left to an operator.

**The three levels of stop, side by side** (§4.4; namespace draft §21 for the panic fade, §23 for
Esc and double Esc as built):

| Level | What it stops | Footers | What it puts back | The next GO |
|---|---|---|---|---|
| **Esc** — graceful abort | every running cue; what sounds fades out over the panic fade first | run, as at a normal end | nothing | fires the standby, which Esc left where it was |
| **Double Esc** — immediate | everything Go.dot originates, at once, live effects included | skipped | nothing: the world may be left in a state nobody declared | fires the standby |
| **Doh!** — recovery | what the last GO started, inside its window: heard, faded out over the panic fade and paused; not heard, handed back as it was before the GO | none run; a footer the GO set off is taken back with it | the pointer and the history; what the GO changed — inside Go.dot always, on a device when it takes back | carries the paused cue on, or starts what nobody heard over with its full timing |

**A Doh! never undoes an Esc** *(implementer's calls)*: after an Esc between the GO and the Doh!,
only the pointer and the values on devices that take back go back, and what reached a device left to
its operator is not sent again. An Esc or a double Esc after the Doh! leaves the resume standing,
and a double Esc during a Doh!'s fade cuts, as it always does.

**Replayed as it ran.** Every choice a Doh! makes — what was heard, what to pause, what to put back,
what was left to an operator — is taken from what §3.15's one ordered path carries (the show, the
commands and the engine's own logged reports), never from what the audio side happened to be doing
at that instant, so a session with a Doh! in it replays from its log exactly as it ran.

**Two faults are corrected alongside it**, each in its own commit, before the pause and the resume
are built (the author, 2026-10-01, morning: *"Fix it, own commit"*). Doh!'s resume stands on both: a jump into the middle of a scene (§3.13) lands in the round it is in,
rather than playing that round again or, after a manual group's last member, sending the pointer
round the group again instead of on to the next cue; and a GO on a scene inside a running act takes
the block the standby prepared there (§3.12), rather than starting a second copy beside it.

**Named limitations**, each recorded in namespace draft §24 against the decision it leaves intact. A
resumed sound lands up to one launch latency (40–80 ms) past the press point, the faded part heard
again; a mic has no position, and opens again with its old tail cut; a ranged cue (§3.24) resumes at
the in-point of the range it was in; positions follow the cue's own speed, not a speed fade moving
in the window; a sound that ran out by itself before the Doh! starts from the top, and one whose
length the log does not know resumes at the press point even near its end. Inside a resumed scene
the sounding members arm at the corrected GO and land about 0.4 s late against its due ones, and a
note whose note-on and note-off had both gone to a port that takes back is sent again as a blip.
Scenes that loop or shuffle, sampler banks, a scene heard before it reached its members and one in
its footer start from the top, and a start cue's target starts again from its top. A synth note a
paused scene holds rings through the pause, and Doh! sends it no note-off (the author, 2026-10-02:
*"a Go should only act on an unpaused system"*). MIDI, OSC events and anything sent to an opaque device are never put back, and,
on a device that takes back, a hand on the desk that no read-back saw is overridden. Of the scenes
the GO stopped, only a timeline or an automatic sequence that plays once and in order comes back,
and only after it has ended and its footer has run, unless a GO on the list comes first; what that
footer did elsewhere stands, and is named. A manual or sampler group the GO stopped, and a member of
an automatic sequence or a timeline, are named rather than relaunched. An act the GO ended that
loops, sits under an automatic sequence or a timeline, or that another hand stopped, is left ended
and named; a Clear, and a first pass or a layer that a Rec or Loop closed, cannot be undone. A cue
left to its operator is held back once, on the corrected GO's first run of it: a scene that starts
over and loops sends it in its later rounds. With a plugin's own window in front (§3.18), F9 stays
in that window, which hands back only Space and Esc; the Doh! button still works. The namespace
draft lists the rest.

### 3.33 A newer Go.dot, said

*Added in 0.8, at the author's direction (2026-10-17); the mechanics are the namespace draft's §78.*
The author: *"an automatic update checking for newer version on GH"*, and *"as soon as this is ready
we can start cutting real release version"*.

- **Go.dot says when a newer release is out, and never installs anything.** Once a day, at launch,
  the window asks GitHub for the latest release - a real one, never a pre-release - and a newer one
  is a quiet mark on the title line, in words, which opens the release's page or is put off until
  the next. A show computer never changes itself.
- **A Help menu**: About Go.dot, a look for a newer one now, the switch that turns the look at launch
  off on that computer, and the release page.
- **It can never touch the show**: a thread of its own, never waited for, nothing on the audio
  thread, nothing in the document or the log (§4.10). Only a window started by the launchers looks by
  itself; the headless engine, the tests and CI never reach the network.
- **Versions are three numbers** (the author: *"no beta in the version number"*): 0.1.x is
  maintenance, and 0.2.0 brings an MCP server. A tag `vX.Y.Z` is published as a release, marked
  latest - ready to try, not yet for a show (the author: *"reliable enough for testing from day-1,
  but not show ready before we spend some time putting it through its paces"*).

### 3.34 Pause - holding the show

*Added in 0.8, at the author's direction (2026-10-25); the mechanics are the namespace draft's
§120.* The author: *"Next to Doh, can we add a pause button to hold all actions until toggled back
to play?"*, and *"Add it to the Android remote too."*

- **Pause holds everything Go.dot originates where it stands, until Play.** Every sound and every
  live input - a mic cue, its live effects, a camera - goes silent and still over a tenth of a
  second (the author's de-click), and every fade, wait, curve, movie, script, patch and outgoing
  timecode stands with it. Play goes on from the same sample, ramping back in over the same tenth.
  A wait counts show time, never the pause. Nothing is sent to the devices: a desk run by its own
  operator is left to them, as Doh!'s Meh leaves it.
- **While paused, nothing starts.** A GO, a fire by name or number, a trigger of any kind, a pad,
  a load to time and Doh! are each refused with a sentence that says the show is paused - never
  queued, so Play starts nothing that was pressed meanwhile. Edits, the standby, Play, Esc and double
  Esc are let in. A time-of-day trigger that falls inside the pause is dropped, as in an outage
  (§6.2).
- **Esc and double Esc still work, and end the pause.** Esc's footers run and double Esc drops
  everything, as always (§4.4) - with no panic fade, since nothing is heard - and not a sample of
  what was paused is heard again.
- **Its own button, beside Doh!, and F8.** The button's word is the state's - *Pause* while the show
  runs, *Play* while it is held - and the transport says *Paused* in words (§4.8). The same on the
  web console, on a Stream Deck of fifteen keys or more, and on the Android remote. Two named
  commands, `run.pauseAll` and `run.playAll` (§4.11), so a press made on a screen a moment behind
  cannot undo itself.
- **What the machine is doing, not what someone decided** (§4.10): never saved, so a show opened
  again is not paused. A backup follows its main into a pause and out of it, and a backup taking
  over keeps a pause its main may not have confirmed.

### 3.35 Radio microphones

*Added in 0.8, at the author's direction (2026-10-30); the mechanics are the namespace draft's
§124.* The author: *"Do you think we can add wireless microphone control to Go.dot? Sennheiser
Spectera can be reprogrammed on the fly from the Streamdeck thanks to Bitfocus Companion."*

- **A receiver is a device**, as a desk is (§3.22): made from a preset in the Network tab, aimed at
  by ordinary OSC cues, heard when it tells. Shure (Axient Digital, ULX-D, SLX-D, QLX-D) and
  Sennheiser (Spectera, Digital 6000, EW-DX) publish how they are reached, and are built first.
- **Every role**: a cue changes a receiver - a name, a mute, a gain, a frequency, a pack swapped;
  Go.dot watches what the receivers say; a deck key or a dial works a channel; a rack channel takes
  its name from its radio.
- **Spectera speaks HTTPS**, so Go.dot carries a TLS library of its own, Mbed TLS. OpenSSL is still
  refused.
- **Tried at JTSE**, Paris, 25-26 November 2026: until then each protocol is built against the
  maker's document and a mock receiver, and no preset says it was verified.
- *(proposed)* **Stops leave the radios alone** (§4.4): Esc and double Esc are about what Go.dot
  originates, and a performer's mic is not. A change that can cut a performer off - a frequency, an
  RF channel - is left out of Doh! and pressed twice on a deck.
- **Watched, never saved** (§4.10; at the author's direction, 2026-12-02, namespace draft §161): a
  Radio cue per mic puts it on the watch list from its GO until it is stopped - a little ahead as
  the standby, always from the persistent section. Battery, pack, RF and audio gather in one panel
  at the foot, pinned until shut and opened from the title line's warning button even when all is
  green; a strip of the least height while the show is locked. Green, orange and red, each with
  its own shape and word (§4.8), on the panel, the cue's row and as problem marks.

---

## 4. Constraints as law

1. **The GO path is small, boring and merciless.** GO never blocks.
2. **The audio thread is a lipogram**: no allocation, no locks, no exceptions,
   no syscalls, no logging.
3. **Undo, crash-safe autosave, and a GO button that never blocks** are why
   anyone trusts show software.
4. **Three levels of stop, three distinct guarantees:**
   - **Esc — graceful abort.** Stops running cues and **runs footers**. Same code
     path as normal completion, entered early: a group aborted at 04:12 releases
     its channels and kills its LFOs exactly as it would have at 06:00.
     A persistent media cue is paused rather than stopped, and the next GO
     resumes it where it was (§3.29).
   - **Double Esc — immediate.** Drops all actions, **skips footers**, kills all
     internal processing including live effects. Scope is **everything Go.dot
     originates** — it does not mute the PA or shut down the projector. The world
     may be left in a state nobody declared; that is the price of an emergency.
   - **Doh! — recovery.** Aimed at the failure that actually happens weekly:
     a trigger fired ahead of time. Recovery-oriented, not destructive.
     Specified in §3.32 *(added in 0.8, at the author's direction, 2026-09-30)*.
5. **Undo of a GO is *revert*, not undo.** Restores standby, releases bindings,
   re-asserts pre-GO state; honest that the audio already escaped. A double-GO
   caught inside the anticipation window is fully recoverable and is the common
   case.
6. **Every parameter has a defined resting state** (§3.3 panic value).
7. **Easter eggs live where idle eyes wander** — splash, About, empty states,
   idle strings. Never in the error path.
8. **Colour is never the sole carrier of information.**
9. **The controller arrives knowing nothing and leaves knowing nothing.**
10. **The document holds what someone decided**, never what the machine happened
    to be doing.
11. **Every gesture-reachable action exists as a named command.**
12. **Containers describe behaviour; content describes output.** Nothing
    inherits downward. Groups organise time, order and lifetime; cues own
    outputs, media and parameters. Repetition of an assignment is multi-select
    edit, not inheritance.

---

## 5. Phasing

Indicative only. Implementation will be broken down into many subphases as it
proceeds; the columns below say what belongs to the first complete product, not
the order in which it gets built.

**v1** — cue lists (parallel) + groups + triggers, audio playback with ranges
and in-cue loops, built-in video, bindings and DCAs (§3.28), sampler groups
(§3.27), persistent cues (§3.29), fader linking with fader-start/stop, fades and
lanes, closed-loop cues, prepare/commit with headers/footers, state solver with
waypoints, timecode chase+generate, Mackie surface profile, tablet client,
plugin rack with channels as slots (§3.18), spectral waveform colouring (§3.30),
XML document + schema.

**v1.x** — further surface profiles (HUI, OSC, Icon/Behringer/PreSonus, Stream
Deck, SpaceMouse), script nodes, engine redundancy, experiment protocol runner,
latency-alignment test clip.

**Later** — deterministic replay tooling on tick-indexed input logging. *(MQTT
stood here until 2026-10-15; it is built as §3.21's device, namespace draft §67.)*

---

## 6. Open questions and spikes

### 6.1 Tracktion Engine — **decided** (see §3.25); validation spikes remain

The decision rests on the inversion in §3.25: Go.dot owns time, TE is the
player. The spikes no longer gate the choice; they validate the model and locate
its edges. All seven are answerable in about a fortnight.

1. Launcher clip → arbitrary multichannel bus routing at target channel counts.
2. **Launcher start at an arbitrary in-file offset** — load-to-time depends on
   it; if absent, this is the one genuine gap.
3. Follow-action join quality: sample-accurate? crossfade at the boundary
   achievable without a custom clip?
4. **Graph stability under sustained launching with a fixed track set** — no
   rebuild, no crossfade tax on already-playing material.
5. External parameter control at 50 Hz without disturbing the message thread.
6. Live-input latency through a Rack, with TE's PDC behaviour on live tracks
   understood (it may insert alignment delay exactly where none is wanted).
7. The proxy-plugin sandbox as a custom TE plugin type wrapping the IPC.

*Amended in 0.8.* All seven were run; reports are in `docs/spikes/`, one file per
spike, and the index there carries the verdicts and the machine they were measured
on. In summary: **all seven pass.** Item 2's premise was false — the
offset capability is present, so the "one genuine gap" it names does not exist —
and item 6's parenthesis was correct. §9.2's rule that "the polyphony model stands
unless #2 or #4 fails" is therefore satisfied: **the model stands.**

Neither of the two unnumbered items below was addressed by any spike, and both
remain fully open. MTC needs a real or virtual MIDI port; the multiple-Edits
question was never exercised.

The multiple-Edits item is a fallback held in reserve, with no deadline on it:
the live rack stays in the single Edit.

Also verify: TE transport chasing MTC; multiple active Edits summed by the
DeviceManager (fallback if the single-Edit model proves insufficient).

*Removed in 0.7:* the `OSCClip` fork and the MidiClip-smuggling spike. Curves
never enter the audio graph (§3.25), so neither is needed.

### 6.2 Audio specification — partly specified

Destination model, slot allocation and lifecycle are now in §3.9b–c. Still open:
file playback channel counts, live input handling, device management, and the
interface channel pool that footers recycle.

*Amended in 0.8 — `docs/spikes/spike01-bus-routing.md`.* **File playback channel
counts are closed, and by hardware rather than preference:** the target interface
(RME Digiface Dante) presents **64 channels**, shared between mono direct outs,
stereo sources and mix tracks. A mixed rig of that shape — 32 mono direct outs
interleaved with 16 stereo buses — routes exactly, with every track reaching its
own destination and nothing leaking elsewhere. Mono destinations stay mono; a
track can carry discrete multichannel content where wanted.

One narrower question replaces it: at **96 kHz** the measured ceiling on
*simultaneously launched* streaming clips fell to around 40 on the development
laptop, against roughly 72 at 48 kHz. That tracks total sample throughput rather
than channel count, was not fixed by pacing the render to real time, and has not
been reproduced on other hardware — so it is recorded as a property of that
machine under that load, not as an engine limit. **It wants confirming on the
show machine before a rig is planned around it.** That confirmation does not need
the interface: the spikes drive TE through a `HostedAudioDeviceInterface` with the
device manager disabled, so their sample rate is a software parameter and the
figure is a CPU measurement, independent of what any device can be told to do.

*Amended in 0.8 — device clock ownership.* **Go.dot does not own the sample rate,
and on the target rig it cannot set it.** The Digiface Dante takes its clock from
the Dante domain, configured in Dante Controller; the interface follows the
domain, the driver reports what it is given, and the application is last in that
chain rather than first. The same is true of any interface slaved to external
clock — word clock, MADI, AES — but Dante makes it the normal case rather than
the exception, and a Dante Virtual Soundcard on the same machine sits in the same
domain.

So **the sample rate is an observed property, not a setting**, and three things
follow:

- **A show file's sample rate is a declaration of intent, not a command.** Go.dot
  can record what a show was authored at and compare it with what the device
  reports, but it cannot impose it. **Behaviour on mismatch is an author
  decision** — refuse to load, load with a warning, or adapt and resample — and
  it is not answered here. Note that §3.3's "every parameter has a defined
  resting state" does not apply: this is not a parameter Go.dot owns.
- **The rate can change from outside the application, mid-show.** Someone opening
  Dante Controller and moving the domain to another rate re-clocks the interface
  underneath a running show; the driver signals a reset and playback restarts.
  This is an asynchronous failure mode with no defined behaviour yet, and it is
  the sharp one — §4.4's three levels of stop do not cover a stop nobody asked
  for.
- **Clock lock is a first-class state to surface**, distinct from device presence.
  An unlocked device is present, enumerated and producing nothing. "No clock" and
  "no interface" are different failures with different remedies, and an operator
  needs to be able to tell them apart at a glance.

None of this bears on the seven spike results, which never opened a device.

*Amended 2026-09-21 — the interface going away, and the clock being moved.* The
second and third bullets above are now answered, and the first is answered with
them. Losing a device and having its rate changed underneath the show are
**different failures with different right answers**, and the distinction is the
whole of this amendment: one is an interruption, the other is a new world.

**A device that goes away and comes back the same is a pause, not a stop.** No
footer runs, no cue is replaced, nothing is declared. The show tick freezes where
it stood, every run keeps its position and its launch handle, and when the same
interface returns — same type, name, rate, block size and channel layouts — the
graph continues from where it was. This is the case that actually happens: a USB
interface knocked, a driver restarted, a Dante device that drops out and comes
back. Recovery is not a favour to the operator; it is the difference between a
gap and a wrecked cue.

**A rate change is a stop, and then an adaptation.** When the clock domain moves
— someone in Dante Controller taking 48 kHz to 96 — the device that returns is
not the device that left, and pretending otherwise is worse than stopping.
**Playback stops** rather than pausing: there is nothing to resume onto, because
the thing the runs were launched against no longer exists. Go.dot then **adapts
to the rate it is given** rather than refusing to run at it, and adapts by
**resampling** — the author's own test of it (2026-09-21): *"up or down sample, no
Alvin and the Chipmunks."* Pitch and duration are preserved; reinterpreting the
same samples at the new rate, which is the cheap thing to do and shifts
everything by the ratio, is precisely the failure this forbids.

*(Proposed, and the one thing here nobody has said yet.)* The first bullet's open
decision — a show **file** whose authored rate is not the rate the device reports,
at load rather than mid-show — looks like the same question with the same answer,
**adapt and resample**. It is written as a proposal rather than a decision because
the author decided the mid-show case and this one was inferred from it, and the two
can reasonably differ: a rate moving under a running show gives no opportunity to
ask, while opening a file does, and "this show was written at 96, your device is at
48, carry on?" may be a question worth putting rather than answering silently.

**GO is suspended while reconnecting, and a suspended GO is dropped, not
remembered.** This is the sharp operational point and the reason the gate is a
refusal rather than a queue: an operator who does not yet know the interface is
gone will press GO, and press it again, and keep pressing. Twenty presses during
an outage must fire **nothing** when the device returns — not twenty cues, not
one. Each press is refused as it arrives, with a reason that says why. The
refusal is **logged**, because a log that shows an operator pressing GO eleven
times is exactly what somebody wants the morning after; what does not survive is
anything *pending*, and that is the half that matters here.

**Esc is accepted at any moment, and takes effect when the device returns.** An
operator may always abort, outage or not; the abort is never the thing that is
refused. What it cannot do is run its footers into a dead device, so the runs are
flushed out once the interface is back — §4.4's "same code path as normal
completion, entered early", entered during an outage and completed on the other
side of it.

**The operator must be able to see that it is reconnecting**, and not by
inference from a cue that will not start. This is §4.8's rule as much as this
section's: the state is a first-class one, it is distinct from both "running" and
"stopped", and colour alone does not carry it.

*Built as of 2026-09-21:* the pause, the frozen tick, the same-hardware
validation, the dropped GO and the resume. *Not yet built:* the rate-change stop,
the resampling, and the operator-facing indication that reconnection is under way.

*Built 2026-09-28, at the author's direction — the rate-change stop and the adaptation.* Asked
*"Don't you think we will need the flexibility to adapt to a new sample rate? If the computer
interface goes between locations with 48kHz and others with 96kHz..."*, and of the mid-show case,
*"I hope the rate never changes while running, at least not during a show. But at setup this might
happen"* — both built. The same interface coming back from an outage on another clock is first
**asked for the clock the show ran on** (JUCE's own ASIO reset asks the same), and only a clock it
**insists on** is followed: a USB interface power-cycled mid-show takes the old rate back and the
outage stays the pause above; a Dante interface whose domain moved cannot, and the show follows it.
Following is this section's stop and adaptation. Whatever is playing is stopped **the Esc way** —
members down in order, every footer run, the sound itself gone since the outage began — the
prepared runs are revoked, and the engine is brought up again on the interface as it runs,
**without closing it**, with the graph it had. At setup there is nothing to stop, and it is simply
the show following the room. The operator is told in words on the transport line of both clients
(`/godot/audio/rateMoved`) until something newer is refused.

**The resampling is Tracktion's, and was already there.** Every file is read at its own rate and
converted to the graph's as it plays, so following a clock converts nothing on disk. The author's
test is now a unit test — a thousand hertz written at 48 kHz counted back out of a 96 kHz graph by
its zero crossings, the reverse, and 44.1 on 48 — and it passes: no Alvin. What cannot follow a
clock is what is held in memory at the old rate: a live-sampling take not yet kept is cleared, with
its sentence (*"the take was cleared: the interface's rate changed"*), as the take store has done
since Phase 9c (namespace draft §19).

**The same interface is its type and its name, not its channel count:** a Dante or MADI interface
at double speed offers half its channels and is still the box the show was playing through. A show
whose patch names a channel the interface no longer has at the new rate fails the follow, and says
which. **Apply is let through an outage when nothing plays** — refused `audio-busy` when something
does — the way out when the interface is gone for good, which until now was a relaunch. These are
implementer's calls, recorded as decisions DF–DJ in the namespace draft's §11.1 with the rest of
what was built, and the author's to overrule.

**At load nothing is compared, because nothing is stored.** A show file carries no rate
(`AudioSettings` has none), every open asks the interface for its own, and a show made at 48 kHz
opened in a 96 kHz room runs at 96: the *(proposed)* paragraph above describes what the code has
always done. Whether opening such a file should *ask* first stays the open question it was — and a
moot one until a show records the rate it was made at.

*Still not built:* reconnection shown as a state rather than a line of text (§4.8). *Owed to the
bench:* the Digiface Dante with its domain moved in Dante Controller, at setup and under a playing
cue — the CI tests move the clock of an interface that exists only in the test.

*Amended 2026-09-26 — live input handling answered* (§3.18, `docs/godot-namespace-draft-0.1.md`
§18). A live input is a **named input** of the show — packed onto the logical inputs the input patch
already maps to hardware, with a meter whether or not anything listens — and is heard only through a
mic cue on a rack channel. Tracktion's input devices stay unused: they lock and allocate on the
audio thread. The interface's input and output delays are read when it opens and published, since
§3.18's budget is said against them.

### 6.3 Video — DeckLink vs GPU

**Answered 2026-10-06, at the author's direction** (namespace draft §35, UW and UX): **GPU outputs
in v1, DeckLink later.** The author asked which graphics API gives the best compatibility with
DeckLink cards when they come; the answer, approved with the plan, is **OpenGL** with the output as
a swappable part. A DeckLink card takes a finished frame in memory, whatever drew it, and
Blackmagic's examples of fast GPU-to-card transfer are OpenGL on all three systems. So each canvas
is drawn into an offscreen image against the audio clock, and an output sink sends it on — a
fullscreen window now, a card later — and the compositor sits behind an interface of its own so a
Metal back end can follow. Before any DeckLink code: the SDK's licence read against GPL-3.

*Amended 2026-10-08, at the author's direction* (namespace draft §44, XZ): **the renderer leaves
OpenGL for each system's own graphics**, through **sokol_gfx** - Direct3D 11 on Windows, Metal on
macOS, OpenGL through EGL on Linux - before NDI, Spout and Syphon are built on it. One graphics
device draws each canvas once a frame for every projector, sender and insert, where each projector
window used to draw everything again in an OpenGL context of its own; Spout is Direct3D at heart and
Syphon's current path is Metal. A DeckLink card still takes a finished frame read back from the same
device. Each display is paced by its own refresh (YJ).

*Amended 2026-10-16, at the author's direction* (namespace draft §71): **the licence is read, and the
cards are built.** Desktop Video SDK 16.0's agreement lifts its restrictive clauses - the permitted
use, the bar on copying, distribution, termination and export - for the SDK's three `include` folders,
whose headers grant use, copying, distribution and derivative works so long as their notice stays; what
remains (warranty, liability, ownership, trademarks) is what GPL-3 §7 lets a work add. So Go.dot
carries the headers, as it carries NDI's, and never the library, which comes with the user's Desktop
Video; the SDK's examples are read, never copied in. The author's answers: all four parts in one push -
pictures out, capture in, sound with the picture, fill and key (AOX) - and a new card output at 1080p50
(AOY).

### 6.4 Asparion — remaining asks

- ~~Request the **byte-level list of the Mackie extensions** (OLED lines, encoder
  RGB).~~ **Answered on the unit, 2026-09-08 to 2026-09-10**
  (`docs/godot-asparion-d700-protocol-0.1.md`): encoder RGB is note-on on
  channels 2, 3 and 4, and the display is three native rows. Both came from
  Asparion's published Bitwig script, read under the source discipline below.
- Push on **demo mode** — a surface that renders a layout with no engine attached
  is how the profile gets developed on a train and how a user evaluates the app
  without owning hardware. A profile can meanwhile be developed without the
  hardware against the measured maps.
- **Multi-DAW** may already provide multiple simultaneous MIDI endpoints. Read
  `Multi DAW [en].pdf`.

Source discipline: vendor-published files only (`.mst`, Bitwig script, Mixbus
`.map`, `D700.cpsxml`), now with explicit written permission from Asparion.
CSICode itself has **no licence** — read for facts and concepts, never copy.

### 6.5 Script language

EEL2 (WDL, permissive, no GC, compiles to machine code) for tick-path mapping
math; Lua for orchestration outside it. Verify EEL2 licence terms.

*Answered 2026-10-09, at the author's direction* (namespace draft §51, ACC): **Pure Data patches, run
by libpd** (BSD-3) - neither EEL2 nor Lua is taken. A script object *inside* Pd - Lua through pd-lua
(GPL-2 or later), or JavaScript - comes later *(proposed)*: the author's "both over time".

*Answered again 2026-10-15, at the author's direction* (namespace draft §66, AMM, AMN): **JavaScript,
then Lua, each in a script cue of its own** - not an object inside Pd. JavaScript through JUCE's
`juce_javascript` (QuickJS), Lua 5.4 (MIT) built by Go.dot. EEL2 is still not taken.

### 6.6 Restart-vs-second-instance (§3.8); banking policy (§3.9d)

Restart-vs-second-instance is **settled** per kind — §3.8's table, decision N
plus the 2026-09-07 sampler additions. Banking policy is still decided with the
hardware, and a sampler group's *refresh* (§3.27) does not change it: a refresh
re-claims strips lost to eviction and cannot conjure strips the layout lacks.
Decided for a plain Mackie surface on 2026-11-03 (§3.9d): banks in strip order,
the bank on view never moves by itself and points at a clip waiting elsewhere.

### 6.7 Modifier vocabulary (§3.17) — after the needs are collected

### 6.8 Choufleur (§3.23)

- Mapping between Choufleur's cue notation / line identity
  (`docs/choufleur-notation_1.md`) and Go.dot stable cue IDs.
- ~~Embedded webview vs docked external window~~ — settled 2026-10-16 by the author:
  no desktop pane. Choufleur is shown by the Android remote's Script tab or any
  browser, and the remote pairs the buzzer (§3.23's amendment).
- Read `docs/choufleur-prd_1.md` and `docs/choufleur-notation_1.md` before
  designing the exposed cue-list namespace; the show file format is already
  specified there and should not be duplicated.

### 6.9 Proposals awaiting a yes or a no

Marked *(proposed)* in the text. The ones worth a decision before they get
built into something: stereo cue → two mono slots (§3.9b); tag targeting
(§3.8). The infinite-loop load-to-time case (§3.24) is settled as
solve-in-practice.

*Answered 2026-10-16, at the author's direction* (`docs/godot-namespace-draft-0.1.md`
§70): per-destination latency and machine-level storage (§3.19c), no. The delay
is on the cue, saved with the show, and names the stream it holds back — *Delay:
None / Sound / Picture*, *Delay by* milliseconds — and the cue ends with its later
stream.

*Answered since* (amended in 0.8, at the author's direction, 2026-09-10; the
decisions are in `docs/godot-namespace-draft-0.1.md` §9): processor-declared
slots, where the show declares them and they are checked against the mounted
namespace (decision P); non-contiguous ranges and edit-at-next-iteration, yes
(decision L); the running-pane kill suspending a persistent assertion, yes
(decision S).

Added 2026-09-07, with the sections that carry them: a member pinning its strip
(§3.27); the parked-fader start edge and the dwell for faders without touch
(§3.9a); `stop` as a second-press value (§3.8); release-less triggers on a hold
clip and the second-surface rule (§3.27); the voices claim shape (§3.25,
measured by M16 and now the author's to pick); the bypassed stack in a rack
channel (§3.18); a group carrying a persistent section and Esc as a pause on
persistent media (§3.29). *Answered 2026-10-02 for the second: Esc is a pause
(§3.29, §4.4; `docs/godot-namespace-draft-0.1.md` §23.17).*

Added 2026-09-09: authored colour at idle and timbre while sounding, as a
layout option (§3.30).

Added 2026-10-10, with the device presets (§3.22; namespace draft §57): the
role words a preset's nodes claim (`scene.recall`, `strip.level`, …, AFM), mine
and not yet the author's; a run to a closed TCP link failing rather than ending
`not-sent`, since the Runner cannot see the link (AFJ); a retarget of a whole
show from one desk to another by those roles; SSL Live taking a scene recall over
OSC (to ask SSL), and the grandMA1's remote (its manual).

Added 2026-10-10, with authoring from a processor (§3.26; namespace draft §56):
an OSC cue that waits for the processor's own report that a recall landed (a
`heard` wait, decision AEL); a value checked against the node's enumerated values
when a cue fires; two processors of one root kept as two devices.

*Answered 2026-09-26* (the author's decisions, `docs/godot-namespace-draft-0.1.md`
§17.15): scanning from the app, yes (decision AQ); AU and LV2, yes (AS); a plugin
making a mono cue stereo, yes, with the routing reading the width after the
inserts (AT). The width class mono→stereo that §3.18 drew for rack channels is
built on the voice inserts; the rack channels themselves stay Phase 9b's.

Added 2026-09-22, with the network devices (§3.3, §3.11, §3.22):

- **Two of the same desk in one rig.** A cue is aimed by the root its address
  carries, so two identical consoles would want the same roots and could not be
  told apart. One of each kind is what a rig usually has, and is what several
  roots per device now covers; the case that would need more is a stored target
  field on the cue, which §3.3's menu deliberately does without.
- **`tx` off finishing a run with the warning `not-sent`**, rather than failing
  it. Built that way, because the alternative makes a rehearsal without the
  desk a list of red rows; flagged because it is a new word in `run/warning`
  and the author may want a different one.
- **Renaming a device's prefix does not rewrite the cues aimed at it**, which
  leaves them aimed at nothing until somebody re-aims them. `wfg validate` says
  so. A rename-and-rewrite command would fix it and does not exist.
- **Machine-level defaults for the network side**, the twin of
  `audio-defaults.xml`: the devices a machine usually talks to, copied into new
  shows. Not built, and worth leaving until the tabs have been used. *(2026-10-17:
  a machine's device presets are its own folder now, namespace draft §76; the
  devices a show talks to are still made in each show.)*
- **The specialised device kinds** (§3.22): a described tree with values,
  two-way OSCQuery, a device that writes its own cues into the show.

Added 2026-09-10: a touch counting as adjusting only once the fader has moved,
with the value resent on release (§3.16).

*Answered 2026-09-18, at the author's direction:* crossfaded joins (§3.24),
yes, as a per-cue choice beside gapless; and the same choice — gap, gapless,
crossfade with an overlap — set once on an automatic sequence group for every
member boundary it owns (§3.6). Added the same day: the group's default join
(§3.6, gap); the edit-time warning where an outgoing footer and an incoming
header touch the same target (§3.6); and where the range join setting lives
(§3.24, per cue).

*Answered 2026-10-16, at the author's direction* (`docs/godot-namespace-draft-0.1.md`
§69): the join is asked of a **manual** sequence as well, and its three choices are
**Let play**, **Gapless** and **Crossfade** (§3.6); a member's waits move the fades
rather than turning the boundary into a gap; a picture dissolves; and the range
crossfade is built with the member joins.

*Answered 2026-09-23, at the author's direction* (decisions Z, AA, AB and AC,
`docs/godot-namespace-draft-0.1.md` §9 and §16.1): the voices claim shape
(§3.25, §3.27) — one voice per armed member, bounded by `Show/Audio/@tracks`,
and a claim that finds no free track waits and says so; pressure on pads (§3.16,
§3.27) — yes, per clip, riding the level while the pad is held, off by default,
with XY and per-note pitch still out; a **Surfaces** tab in the show settings
and a virtual surface panel in the desktop client, which is §3.17's redundancy
path when the hardware is absent; and the build order — the engine and that
panel first, the generic Mackie bridge second, the D700 layer third — which also
answers §6.10 for this phase: Mackie, and HUI not yet.

Built by Phase 6 as the default and still *(proposed)*, each the author's to
overturn once it has been seen working (namespace draft §16): `stop` as a
second-press value (§3.8, §3.27); the second-surface rule, the origin that
started a held clip owning it (§3.27); a release-less trigger on a hold clip
playing it out (§3.27); authored colour at idle and timbre while sounding
(§3.30), with no switch yet to turn timbre off; and a start edge counted only
from a parked fader (§3.9a). Still *(proposed)* and not built: a member pinning
its strip (§3.27), the dwell for faders without touch (§3.9a), and a touch
counting as adjusting only once the fader has moved (§3.16).

*Answered 2026-09-23, at the author's direction, in the evening* (decisions AD,
AE, AF and AG, `docs/godot-namespace-draft-0.1.md` §9 and §17.1): the bypassed
stack (§3.18) — yes, on the voice tracks rather than in rack channels, the show
declaring a plugin set every voice carries; the first of the built-in set is an
EQ of Go.dot's own on every voice (§3.18); the out-of-process proxy is built
before any VST insert rather than after an in-process interim (§3.18); and the
scope of the phase stops at the inspectors, the surface pages of
`docs/godot-surface-pages-draft-0.1.md` following in their own session. Built
as defaults by Phase 9a and the author's to overturn once seen working
(namespace draft §17.11): the EQ as rows on the cue rather than an object of
its own; a preset as a file under the bundle's `plugins/`; the failed-strip
threshold, the deadline and the automatic relaunch; the child's worker
spinning hot while a plugin is in use.

*Answered 2026-09-25, at the author's direction* (decisions AH and AI,
`docs/godot-namespace-draft-0.1.md` §17.13, the PRD overridden where it said no
editor is ever opened): the FX panel at the foot is the signal chain with a
switch a plugin and *Edit…*, which opens the plugin's own window in a separate
editing helper that follows the pick (§3.18); and a plugin's **whole state** is
kept per cue - chosen against the recommendation of parameters only - saved
automatically a moment after the hand stops, the turn and its state one Undo,
and loaded onto the voice before the cue may launch (§3.18). Built as defaults
and the author's to overturn once seen working: the 1.5 s quiet moment, the
125-tick join, greying by hiding the editor, the window above Go.dot only while
Go.dot is in front, and Space and Esc as the only keys handed back.

*Answered 2026-09-26, at the author's direction* (decisions BW to CG,
`docs/godot-namespace-draft-0.1.md` §18.1 and §19.1): the live rack is **mic cues on named rack
channels**, each channel with its own chain (§3.18), a held channel waited for; the rack's latency
budget is five milliseconds of plugins; a stopped mic cue rings out; and live sampling is §3.31 — a
take with layers, loop points ridden live, cues and hands, Keep to a file. Built as defaults and the
author's to overturn once seen working (namespace draft §18.1 and §19.1): named inputs as show
objects; one child per distinct rack plugin; the ten-second cap on a tail and the quarter-second of
quiet that ends it; `through` off; Rec never destroying a take; a Rec refused when every layer is in
use rather than the oldest folded in.

Added 2026-09-26 *(proposed)*, with §3.18 and §3.31:

- **A cue taking over a held rack channel**: the first cue ending, the second moving the sounding
  channel to its own level and values in its fade time — values only, a saved whole state never
  loaded under a sounding microphone. Waiting is what is built.
- **Loop points written in the show**, a cue saying *loop the first two seconds*.
- **Overdub feedback**, each pass decaying the layers under it.
- **Varispeed and reverse on a loop** — the conversation about varispeed on files (2026-09-21) is the
  same one. *2026-09-28:* varispeed on FILES is decided (§3.24, namespace draft §22); a loop's is
  still this proposal. *2026-10-07:* reverse on files is decided and built (namespace draft §41,
  WX), with a **ping-pong** Range that bounces between its points (the author's "ping-pong type of
  loop that goes back and forth"); the live looper's own reverse is still this proposal.
- **A mic cue as a sampler member**: fader-start for a microphone.
- ~~**The shared rack channel**~~ — *decided 2026-10-19*: an aux, fed by the cues' sends and held by the
  show (§3.18, namespace draft §93). A media cue's `Insert` made to sound is still Phase 9b's.

Added 2026-09-27 *(proposed)*, with §3.10's level lane:

- ~~**A lane recorded from a fader**~~ — *decided 2026-09-28*: latch, from a fader taken by touch
  (§3.10, namespace draft §20.9). Touch and write modes stay proposed. *2026-10-06:* the faders flip to a cue
  and record its level and its sends in one pass (namespace draft §34). *2026-12-18:* any playing of the flipped
  cue is that pass (namespace draft §169).
- **The master dial on a lane point's level**, which §17.18's rule against a handle's two numbers
  keeps out today.
- **Lanes on other numbers** — pan, a send, a plugin's parameter — each a row beside the number it
  rides.

Added 2026-09-28 *(proposed)*, with §3.24's speed (namespace draft §22). The implementer's calls
DT-EH in §22.1 are the author's to overrule; these are what the work left out:

- **The speed ridden under the lock**: `run/<id>/rate` through the live door, as EQ and sends are
  ridden (namespace draft §17.14, decision AM). Today the lock refuses it (§17.18, BT).
- **A lane on the speed**, drawn over the waveform as the level's is.
- **A drawn speed curve in a fade**: a fade's `points` stay the level's.
- **A group's speed as a trim** its members multiply by. Today a speed fade aimed at a group moves
  nothing and `wfg validate` says so.
- ~~**Reverse.**~~ - *decided 2026-10-07, at the author's direction (WX), and built (namespace draft
  §41):* a speed from -20 to 20, moving through nought while a cue plays - below nought the file plays
  backwards, a fade from one to minus one turns it round where it crosses nought; for sounds, in
  varispeed and in timestretch, and for HAP movies (a preview through FFmpeg decodes forwards only).
- **Pitch as a number of its own**, apart from the speed.
- ~~**A band-limited resampler above one**~~ - answered 2026-09-29 the author's second way ("or we
  could simply filter out the high frequency content"): above one the file is low-passed before the
  interpolator, and a 5 kHz tone at twenty, which folded back at full level, is 83 dB down (namespace
  draft §22.11).
- **Speed fades in load-to-time**: the solve reads a cue's own speed, not a fade's.
- **A stretcher primed on the message thread**, once its file is in the cache and before the launch:
  M46 measured the prime at 1 to 5 ms on the audio thread, a dropout at blocks of 64. Tracktion's
  CPU-overload mute, which answered a block that long with a block of silence, is off (the author,
  2026-09-29; namespace draft §22.12).
- ~~**Timestretch on a cue with ranges without a gap at each pass**, by a loop below the stretcher~~ -
  built 2026-09-29 (the author: "one less artefact to hear complaints about"): a launched clip's loop
  now sits below its resampler and its stretcher, and a stretched loop passes its wraps with no gap
  and no click (namespace draft §22.12).

Added 2026-10-08 *(proposed)*, with an OSC cue's curves (namespace draft §45). The implementer's
calls YW-ZM in §45.2 are the author's to overrule; these are what the work left out:

- **A top view of a position** - an x curve and a y curve of one cue drawn as a path seen from
  above, a dot following playback, its points dragged (§3.10's 2D paths; the author: later, YU).
- **Ranges on an OSC cue's curves** (§3.24): a loop of the whole only, today.
- **Speed on an OSC cue**, as a media cue has.
- **The SpaceMouse as a live binding**, moving a value outside a pass.
- **Messages of one cue to several devices**, Doh! worked out per device inside the cue (YV keeps
  one).
- **A cue with curves prepared ahead of its GO** (§3.12).
- ~~**Load-to-time inside a cue's curves** (§3.13): the solve plans a curve at its last point.~~ *Lifted
  2026-10-25 (namespace draft §115): inside the cue's own chain the curve is placed at the second and its
  run goes on from there; outside one, at its last point as before.*
- **An OSC cue's messages as a foot part** to copy and paste (namespace draft §38).
- **The SpaceMouse's left button** starting and stopping a pass (ZM).

Added 2026-10-09 *(proposed)*, with pictures read ahead (namespace draft §48). The implementer's calls
AAP-AAU in §48.2 are the author's to overrule; these are what the work left out:

- **Reading further ahead than the standby** - the next few cues, the least recently used let go, as
  namespace draft §35.4 first drew it. Today a picture is read where a sound is armed, and no further.
- **A missing picture said when the show opens**, or by `wfg validate`, rather than when its cue comes
  ahead.
- **A movie's first frame on the graphics card ahead**, as a still's is: a movie's frames are read
  ahead, and uploaded on the frame they show.
- **The older OpenGL renderer** (`--renderer=gl`) putting stills on the card ahead: it decodes them only.
- ~~**Video in a sampler group** (§3.27): what a strip's fader does to a picture, where it waits, a still
  that never ends, and which picture lies on top.~~ *Answered 2026-10-09* - the opacity, the set level,
  MUTE or a stop cue, the layer's number (§3.27; namespace draft §49).

Added 2026-10-09 *(proposed)*, with video in a sampler group (namespace draft §49, built the same day).
The implementer's calls ABB-ABJ in §49.2 are the author's to overrule; what the work leaves out:

- **The bank's set level on a picture** (ABC): today it reaches the sounds only.
- **A curve of its own on a member** - a picture on a strip follows the fader's travel straight. The
  knob above a DCA strip bends a DCA's (decided the same day, its own round after this one).
- **The video monitor following a strip's hand**, or a picture strip's meter showing anything but its
  movie's sound.

Added 2026-10-09 *(proposed)*, with the knob above a DCA strip (namespace draft §50). The implementer's
calls ABT-ACB in §50.2 are the author's to overrule:

- **The rows** `dcaCurve` (%, -100 to 100) and `dcaOffset` (dB, -24 to +12) on one owner, `mark`.
- **The curve law** - the fader's factor raised to 4 to the power minus the curve over 100.
- **An offset that never lifts silence**, added once per mark.
- **Within one mark, its DCAs' trims add in dB**; across marks, and with a sampler member's hand, the
  factors multiply - replacing §37.5's one sum.
- **A detent** of 2 % or 0.5 dB; a strip starting on the curve when its DCA has pictures.
- **The screen's words** (`pic +20`, `snd -3.5`) and a ring filling from its centre.
- **The press no longer resetting the DCA to nought on a desk** - the window's pad still does; REC is free
  if the reset is wanted there.
- **Templates and the `mix` part carrying the mapping.**

What the work leaves out: a curve on an output's or a canvas's DCA, which keep the straight travel; a
curve of its own on a sampler member's hand; one setting per DCA a mark reaches. *(A canvas's curve, and
the knob on an output's trim, were decided and built 2026-10-24, namespace draft §109.)*

Added 2026-10-09 *(proposed)*, with process cues (§3.21, namespace draft §51). The implementer's calls
ACG-ACU in §51.2 are the author's to overrule:

- **A patch's ports are addresses** - `[r /...]` hears, `[s /...]` writes or commands - and `self` names
  the process's own run.
- **Pd's clock is the tick**: 12 800 samples a second, four blocks a tick, 20 ms whatever the interface.
- **Inputs, the blocks, then the outbox**, at most 256 commands and sets a tick from one patch.
- **The bounded wait**: a budget of 2 ms, late, stuck after fifty late ticks.
- **Pd changed only at a quiet point**, and nothing opened in Pd after a patch is stuck until Go.dot
  starts again (measured).
- **A process cue's life**: a second GO does nothing; it ends when its patch stops its own run, or Esc,
  a stop cue or its footer does.
- **The canvas edits the text**, one `node.set` a gesture, the running patch opened again on each.
- **plugdata or Pd as a program of its own** on the same patch, a save there one step of undo - not
  Pd's window on the running instance, which Pd's code showed could end the show; Pd **downloaded on
  first use** as FFmpeg is, never in the installer.
- **No compiled externals**; vanilla objects whole; nothing runs at load.
- **Numbers in C on each patch's own thread.**
- **Serial lines first, then OSC over SLIP as a device.** A port is an object of the show with its own
  tab (Settings, Serial, after MIDI): its path on this machine, its speed, rx and tx, how it is tonight in
  words and the last line it said; a patch hears every line at `[r /godot/serial/<id>/in]` and sends one
  with `[s /godot/serial/<id>/out]`; each line is a `serial.heard` record, so a replay holds it. A port
  reading OSC over SLIP carries a device instead: its transport `serial`, heard, triggered, sent to and
  recorded from as a device on the network is.
- **Nothing a patch does is run again in a replay**; what it made Go.dot do is in the log.
- **A small POSIX-threads stand-in** of Go.dot's own for Windows.
- **The ready-made patches** `go.avg`, `go.minmax`, `go.smooth`, `go.scale`, `go.deadband`, `go.edge`,
  `go.change`, `go.hold`, `go.ratelimit`.

What the work leaves out: subpatches and arrays on the canvas; an edit taken
without opening the patch again; a patch drawn in the browser console; a MIDI message a patch heard, in
the log; a way to stop a stuck patch short of starting Go.dot again - a helper process for the patches,
the option the author did not take, would give it.

Added 2026-10-11 *(proposed)*, with redundancy (§3.15, namespace draft §58). The implementer's calls
from AFV in §58.2 are the author's to overrule:

- **One second of silence** loses the link, a machine setting; several addresses may be given for two
  network paths, and the link is lost only when all are silent.
- **TCP connections stay closed** on a backup that follows, opened when it takes over; a console's
  login costs its time on the first cue after.
- **What the engine writes into the show by itself** (a kept take, a converted or frozen sound, a
  recorded lane) is written by each machine from the same cause, never sent down the link.
- **The backup's undo history is cleared** at link-up and when it takes the main's show text; an undo
  reaching further back marks the backup as differing.
- **A mirrored command the backup refuses for a reason of its own** (its interface restarting) is not
  forced: the backup says it differs and offers to catch up again.
- **"Just started and running nothing"** is a machine that has applied no GO and run no cue since it
  was launched.
- **No secret on the link**: the WebSocket port already takes a GO from anyone on the network.
- **A held pre-send** takes what the machine last wrote to the address for the device's answer, on a
  spare with no main to hear from (RD.1).

What the work leaves out: correcting the drift between two sound clocks by speed; a backup's TCP
connections open but silent, for consoles that take two sessions; a shared secret on the link; finding
the other machine by itself on the network (mDNS), left for the remote app - which the author then
chose to point at its machines by a typed address (2026-10-15, namespace draft §68, ANN). Go.dot
itself announces its OSCQuery server and finds OSCQuery devices by mDNS since 2026-10-17 (§76);
a backup is still pointed at its main by address.

Added 2026-10-12 *(proposed)*, with outgoing timecode (§3.14, namespace draft §59). The implementer's
calls from AHD in §59.2 are the author's to overrule:

- **One kind of cue, `timecode`**, whose format (MTC or LTC) is set by the list that made it; the
  show's settings in a `Sync` element at `/godot/sync/*`, always there, with room for the chase.
- **A cue starts at 01:00:00:00 unless told otherwise**, and its length is rounded up to whole frames.
- **25 frames a second by default**; 23.976, 24, 29.97 drop-frame, 29.97 and 30 offered beside it.
- **LTC at -18 dBFS by default** (0 dBu in EBU alignment), on a one-channel output that carries only
  timecode: the code replaces whatever the show sends there, after the output's trim and DCA, so a
  sound cannot leak onto the line and a DCA pulled down cannot cut it; silence between runs.
- **Esc stops timecode at the next frame boundary, with no fade**; footers run. A double Esc cuts it
  at once.
- **A takeover happens when the new cue starts**, so the line never goes quiet between the two; a
  second GO on a running timecode cue starts it again from its start, taking its own output over.
- **The same sample as the sounds**: a timecode cue started with sounds of its group starts on their
  sample, waiting for one that is still loading.
- **MTC leaves when it is heard**: delayed by the interface's output latency, so a desk chasing it
  sees what the audience hears. One thread of its own sends it; a port shared with SysEx costs up to
  a SysEx's length of jitter, and is warned about.
- **Doh! treats timecode as Go.dot's own sound**: paused, and resumed by the corrected GO.
- **A timecode cue in a Persistent section is ignored there**, with a warning; one cannot join a
  sampler group.
- *Added while building (2026-10-12):* **a jump keeps the code's program and destination**, so a
  scrub or a seek relocates the code in place; **a code Doh! paused comes back at its frame** under a
  new run; **a load to time plans a code that runs until stopped, fired at an earlier step, at its
  start**, and says so; **a MIDI port switched off is asked nothing** - an MTC cue on it runs its course
  as not sent; and **on Windows the MTC thread yields for its last 1.2 ms** before each message, since a
  short sleep there lasts a millisecond - about a tenth of a core while an MTC cue runs.

What the work leaves out: chasing (§3.14's open question); MTC on several ports or LTC on several
outputs at once; user bits; a timecode that follows a sound's playhead rather than starting with it;
MIDI clock and MMC.

Added 2026-10-12 *(proposed)*, with time groups and chase (§3.14, namespace draft §60). The
implementer's calls from AII in §60.2 are the author's to overrule:

- **The tick never follows the code**; each chasing cue is steered on Go.dot's own clock.
- **A member is any sound, picture, timeline group or automatic sequence**; its start is a label read
  at the show's frame rate, the incoming rate detected and shown; it free-runs until told to chase.
- **One input of each kind**, in the Timecode tab; a MIDI port's receive switch now governs MTC.
- **The tolerances**: 10 ms out of step before a chaser acts; 0.25 s before a catch-up jumps instead;
  1 % the most a catch-up adds to the speed; a 10 ms crossfade for a jump. A picture cuts.
- **The log keeps the code's turns only** - appearing, stopping, jumping, drifting half a millisecond -
  and the corrections are worked out from them, so a replay and a backup reproduce them.
- **Latency compensated, a 2 s preload**: a member starts when the code is heard to reach its time,
  loaded two seconds ahead; a free runner fired cold starts from its top, late, and says so.
- **Reading the code**: silent four frames is stopped; a jump is believed after two frames; code
  running backwards fires nothing; the code running into a free runner's time again restarts it.
- **The chase method sets how the sound changes speed**, whatever the cue's own speed mode says.
- **In the Persistent section** a time group is armed at the first step; Esc is a stop for it.
- **Doh! re-arms a time group from the top**, as it does a sampler bank.
- **A wall-clock trigger fires once a calendar day**; a step of the clock fires nothing.

What the work leaves out: several LTC inputs or MTC ports at once; user bits; a code that only
follows (Go.dot as a slave transport for a whole list); MIDI clock and MMC; LTC read off a sound file.

Added 2026-10-13 *(proposed)*, with keys, text cues and blur (§3.19, namespace draft §61). The
implementer's calls from AKE in §61.2 are the author's to overrule:

- **A picture's own alpha stays on by default**; off, it is drawn solid, black where a PNG was
  transparent. **A capture's alpha is read only when its input says it sends one.**
- **One set of key rows for the three modes** - level, softness, invert, and a spill for the colour
  key - at defaults where brightness is exactly the opacity; the panel moves them to suit a green
  screen the first time the colour key is chosen. **The key is read before the grade**; a key on a cue
  with an insert keys what is sent, and the transparency does not come back.
- **A text cue is a slide**: its frame the canvas, its words wrapped in a box 90 % of its width,
  aligned in it, then moved, scaled and turned as a fill is. The size is a % of the canvas's height,
  the outline and its blur in canvas pixels; the words row is `words`. The renderer draws the words
  itself and keeps the last drawing up until the next is ready; the font is checked on each machine.
- **Fields**: `/godot/text/<name>`, accepted under the lock, never an undo step, never saved, logged
  for a replay, the main's applied by a backup and handed to one seated late; left alone by Esc, a
  double Esc and Doh!; forgotten when the show closes.
- **A blur cue's radius is in canvas pixels, 20 by default**; with no outline it covers the whole
  canvas; its opacity mixes blurred with sharp; a large blur is made on a halved canvas without a jump
  as it fades. **An inverted mask that has been moved covers outside its moved frame** on the
  projector, as it already did on the monitor.

What the work leaves out: a QLab text cue imported; the old OpenGL renderer; font files carried in
the show's media; a fade of a key, a text's style or its colours; a blur of one picture's own image.
*(The QLab text cue and the carried fonts became §62's on 2026-10-13, below.)*

Added 2026-10-13 *(proposed)*, with the carried fonts and QLab's text and video cues (§3.19, §3.20,
namespace draft §62). The implementer's calls from AKX in §62.2 are the author's to overrule:

- **`fonts/` beside `media/`**, found by a performance in its show as a sound is, copied whole by Save
  as, never swept, listed nowhere in show.xml. **Go.dot reads a font file's names itself**, so a file
  names the same family everywhere; the renderer draws with the carried file directly and emboldens or
  slants a family that lacks the face. **Three commands** carry, add and remove a family, none an undo
  step; a face whose licence restricts it is carried only after a question.
- **A text's size is the letters' em**, as QLab and layout programs size type; a width of nought is
  already QLab's own text box, as wide as the longest line.
- **QLab, mapped**: a stage is a canvas of its size, its outputs waiting for their projector; placement
  turned into a % of the canvas, an off-centre origin folded into the offsets, a tilt, a crop, an effect
  and an unknown blend reported; a picture at its own size given the `scale` that draws it so; a movie's
  sound the locked sound its conversion to HAP makes, QLab's level for it reported; a text's font found carried, then installed, then by the name QLab saw;
  its stroke the outline; relative fades added to the target's imported values; every font listed in
  the report, none copied.

Added 2026-10-15 *(proposed)*, with MQTT (§3.21, namespace draft §67). The implementer's calls from
AND in §67.2 are the author's to overrule:

- **Go.dot's own broker is this machine's service**, like its OSC port: on by a row of the show
  (`network/broker`), at a port of the show (1883), `--mqtt-port` overriding it here; a device with an
  empty host is on it, in-process, and is refused at the load on a machine whose broker is off.
- **The client rides the links table**: a connection with the table's backoff, state words and hold;
  one session per device on the tick thread, keepalive counted in ticks; the client id carries the
  machine's name so a main and a backup on one broker never evict each other.
- **QoS 0, not retained, on the way out; QoS 0 granted to every subscriber of Go.dot's broker**; a
  client's QoS 1 and 2 publishes acknowledged as the protocol asks. MQTT 5 refused at CONNECT.
- **A topic that cannot be an address is dropped and counted** - a space, or any of `# * , ? [ ] { }`.
- **A backup hears and publishes nothing**; with Go.dot's own broker a sensor aimed at the main does
  not move at a failover, and the guides say which to choose.

What the work leaves out: TLS and MQTT over WebSocket; MQTT 5; persistent sessions; retained or a QoS
per cue; a described MQTT device; the broker's `$SYS` topics; a bridge to another broker.

Added 2026-10-16 *(proposed)*, with DeckLink cards (§3.19, namespace draft §71). The implementer's
calls from AOZ in §71.2 are the author's to overrule:

- **Everything DeckLink in the renderer**, picture, key, sound and capture, so a driver's fault takes
  the renderer and never the sound or GO.
- **The card paces its output**: a frame drawn whenever fewer than two wait, each for the sound's sample
  at the moment the card sends it; the card's latency shown, not compensated - a projector's delay is
  the cue's (§3.19c).
- **10-bit YUV when nothing is keyed**, 8-bit BGRA otherwise; interlaced formats drawn as whole frames.
- **Fill and key** keep transparency on a keyed card output alone, the fill premultiplied; external or
  internal, refused by a card without that keyer.
- **A card's sound is a list of buses** laid onto its channels, taken after trim, DCA and LTC; the
  audio thread only copies into a ring of its own.
- **A card carrying sound sends picture and sound 60 ms behind Go.dot's count**, together: a sample
  exists only once the audio thread has made it (APQ).
- **A capture's format found by the card**; no signal draws black with a warning; one input per
  connector.
- **A card that fails is tried again** every two seconds; the problems said in words.
- **A test card** (`WFG_DECKLINK_FAKE=1`) and **a probe for testers** (`wfg decklink-probe`).

What the work leaves out: sound coming in on a card; field-by-field interlace; the SDI link choices;
HDR; timecode on the cable; deck control; a card's profile.

Added 2026-10-16 *(proposed)*, with video capture (§3.19, namespace draft §72). The implementer's calls
from APV in §72.2 are the author's to overrule:

- **The stored words renamed before shipping**: an output's kind `card`, an input's `device`, a device's
  identifier carrying its source (`dl-`, `aja-`, `cam:`).
- **A camera listed by name without lighting it**; its formats known once opened.
- **A camera's `auto`**: its largest picture at 25 frames a second or more, else its largest.
- **Colour turned off the render thread**, by the system's own conversion where it has one.
- **A camera that stops is opened again**; one input per camera; no signal draws black.
- **Permission in words**: macOS's question, Windows's privacy switch, Linux's video group.
- **AJA in the card interface**, its library compiled in with plugin loading off.

What the work leaves out: a camera's sound; a camera's controls; a virtual camera; two inputs on a
camera.

Added 2026-10-16 *(proposed)*, with the cart, key triggers and bindings (§3.5, §3.7, §3.10, namespace
draft §74). The implementer's calls from AQR in §74.2 are the author's to overrule:

- **`list/kind`**, show or cart; GO focus and the standby refuse a cart.
- **A client shows a list apart from the GO focus**; a cart's tab moves nothing.
- **A cart's sampler groups armed all show**, as persistent cues are asserted; its other cues never.
- **`cue.press` and `cue.release`** for every hand that is not a strip; a key's let-go is
  `trigger.release`.
- **A pad on a cue that is not a sound or a picture** fires it; `hold` stops what it started.
- **A key spelled as the page spells one**, and the clients' shared shortcuts refused.
- **A binding's shape**: endpoint, target and scaling; pickup on by default; under the lock it rides
  live; a double Esc stops what a binding is doing and never the binding; feedback off by default.

What the work leaves out: a key or a note running a command; touch and write; update-cue; MIDI curves
and clips; 2D paths; the Stream Deck.

Added 2026-10-24 *(proposed)*, with the knob above a DCA strip reaching outputs and canvases (§3.28,
namespace draft §109). The implementer's calls BBK-BBP in §109.2 are the author's to overrule:

- **`canvas/dcaCurve`** (%, -100 to 100) by the cue mark's curve law, before the canvas's level.
- **Outputs and canvases reached whether or not anything plays**, after the cues' marks, in the Outputs
  and Video tabs' order; the value shown a cue's first.
- **A cue's mark set, an output or a canvas moved** by the detents from its own, each in its row's range -
  a trim down to -120 dB.
- **Both riding live under the lock**, a trim typed under the lock too.
- **A DCA strip's opacity through the first canvas's curve** when no picture cue plays.
- **A Curve cell on the Video tab.**

### 6.10 Protocol implementation order (§3.16)

Mackie vs HUI first — first week with the D700.

### 6.11 Measurements the 2026-09-07 additions need

- **One playing slot per track?** Whether the launcher stops a track's playing
  clip when another slot on the same track is launched. Decides the sampler
  claim shape (§3.25) and comes before Phase 4's allocator. **Answered** (M16,
  PR 4.1, 2026-09-08): no — both slots play and sum. The claim shape is now a
  decision and not a measurement (§3.25).
- **The bypassed stack at load** (§3.18): instantiation time and memory for a
  realistic stack per channel, in-process and through the proxy.
  *2026-09-23:* Phase 9a takes it as **M34** (`docs/godot-namespace-draft-0.1.md`
  §17.9) — the set on every voice, N × P instances of a real plugin through the
  proxy, from `buildEdit` to every child loaded, and the working set — beside
  **M30** (the EQ's block cost and the tree's node-count delta), **M31** (the
  proxy's round trip at 1, 8 and 16 voices by 1, 2 and 4 plugins), **M32** (a
  failed strip: misses before the threshold, blocks to `failed`, the cost
  before and after) and **M33** (a parameter write to its sound). *Taken
  2026-09-23, in §17.9:* the EQ costs 5.3 µs a voice with every section in and
  nothing when flat; a round trip through a real VST3 is 1.5 µs at p50 with no
  miss at sixteen voices; a dead child reads `failed` 9 ms after the kill, after
  three misses of 252 µs each, and costs nothing after; a parameter write
  reaches the sound in two ticks, 41 ms; a real plugin's child is 36 MB plus
  1.2 MB a voice and every entry of the set loads in about a second.
- **A cue's whole plugin state, loaded onto its voice** (§3.18, decision AI,
  2026-09-25): how long a load takes - a cue fired cold is late by that much -
  and whether it makes another voice miss. *Taken 2026-09-25 as **M35**
  (`docs/godot-namespace-draft-0.1.md` §17.9):* the author's own plugin loads a
  cue's state in about half a millisecond (0.32-1.16 ms over three runs of
  twenty), and no other voice missed a block while it loaded. A plugin with a
  large state (a sampler, a convolution reverb) is still to measure.
- **What LV2 costs a session's start** (§3.18, 2026-09-26, **M36**): JUCE's LV2
  format reads every bundle on the default folders the moment it is made, and
  Tracktion makes one when the engine starts. The engine's start, before and
  after, on the author's machine and on one with many LV2 bundles.
- **A scan during a rehearsal** (§3.18, 2026-09-26, **M37**): the tick's lateness
  (p95) and the proxies' misses while the app scans a full plugin folder with a
  show open and playing - whether "never while locked" is enough or a scan should
  also wait for nothing to be playing.
- **Pause and resume at an offset** (§3.29): whether a relaunch at a remembered
  position is clean when the offset is set in prepare, and when a playing clip
  is nudged instead — the same question load-to-time asks. *Half answered*
  (M17, PR 4.1, 2026-09-08): an offset set at arm lands exactly on the sample.
  The nudge half cannot be measured from here, because nothing Go.dot exposes
  reaches `LaunchHandle::nudge`.
- **The analysis cost** (§3.30, added 2026-09-09): seconds of work per minute
  of audio at the chosen window and hop, and the cache's size on disk, on the
  Windows box and the Mac mini — which decides whether import can afford it
  silently.
- **The colour write rate the D700 tolerates** (§3.30), now over MIDI —
  *corrected 2026-09-10*; the HID interval no longer matters. Seventeen
  elements repainted ten times a second is 510 messages a second, and nothing
  measured says whether that is fine: a full-surface chase needed no
  throttling, but the hue rotation that confirmed the route did not record its
  rate.
  *2026-09-23:* Phase 6 takes it as M27 (`docs/godot-namespace-draft-0.1.md`
  §16.9) — all seventeen elements repainted at 10, 20 and 50 a second on the
  unit, the operator saying which rate first stutters — and holds to ten a
  second until then. The instrument is `tests/blackbox/m27_d700_colour_rate.py`
  (it needs `python-rtmidi` and the unit); not yet taken.
- **How soon the D700's idle animation resumes** (§3.16), which sets the
  interval a profile repaints an idle colour at — unless the switch that
  disables it is found in the configuration block first.
  *2026-09-23:* Phase 6 takes it as M28 (`docs/godot-namespace-draft-0.1.md`
  §16.9) — paint, stop, and time the animation's return on the unit — and
  re-asserts an idle colour every two seconds until then. The instrument is
  `tests/blackbox/m28_d700_idle_resume.py`; not yet taken.

- **The live rack's cost and its delay** (§3.18, 2026-09-26): **M38** — the audio callback's cost
  with 0, 4 and 8 rack channels open: the input copy, the input stages and the chains; **M39** —
  microphone to output on the author's MADIface through a loopback cable, against the words: the
  rack must add nothing beyond the interface and what the plugins declare; **M40** — the cores the
  rack's children spin with 1, 2 and 4 channels, each with a plugin switched in. *Taken
  2026-09-26 on a Debug build:* M38 at 0, 8 and 32 channels open beside eight idle voices, 48 kHz
  and 128 samples - about 40 µs a channel a block, thirty-two channels 62 % of real time, the same
  per-track cost as a media voice (M11); Release at the bench. M40 as eight channels carrying ten
  slots of two plugins - two children, so at most two cores, whatever the number of channels
  (decision CL). M39 waits for the bench.
- **A sampling channel** (§3.31, 2026-09-26): **M41** — a take's memory and the time to set it aside
  and touch it at open (sixty seconds and four layers, at 48 and 96 kHz); **M42** — a block's cost by
  layers, 1 to 16; **M43** — the largest step at a wrap on a sine, against the sine unbroken; **M44**
  — where a take starts against where Rec was pressed. *Taken 2026-09-27 on a Debug build:* M41 -
  115.7 MB touched in 33 ms at 48 kHz, 231.3 MB in 65 ms at 96 kHz; M42 - 5.7 µs a block of 128 with
  no layer, 22.4 with four, 55.9 with sixteen, against the block's 2667 µs; M43 - a step of 0.02886
  against the sine's own 0.02886, where a hard join steps 0.382; M44 - out by 0 samples through the
  host, the interface's own delay the bench's to measure.
- **A level lane** (§3.10, 2026-09-27): **M45** — how closely the rendered level follows the lane
  drawn: the largest error away from its corners, and how late a step lands. *Taken 2026-09-27 on a
  Debug build:* within 0.014-0.022 dB of the lane away from its corners, and a step's midpoint -8.0
  to -5.3 ms from where it was drawn - inside a tick, read one slew ahead. A runner that stalls the
  tick thread holds the level still, as it holds a fade; the driver voids what a stall moved.
- **A cue's speed** (§3.24, 2026-09-28, namespace draft §22.8): **M14**, reopened from Phase 3 - a
  file's duration at 0.5× and 2× in both modes, its pitch moved under varispeed and held under
  timestretch; **M46** - a voice's cost a block by mode at 1, 2, 8 and 20×, at 48 and 96 kHz, in
  blocks of 64 to 1024, what a block that re-primes the stretcher costs, and no allocation at 20×;
  **M47** - the resampler's aliasing above one, the largest step through varispeed's gate near
  nought, the level of a freeze, and the damage at a stretched loop's wrap. *Taken 2026-09-29:*
  M14 exact to a millisecond in varispeed and to the stretcher's few-millisecond tail in timestretch,
  pitch within a hertz - once patch 0002 had mended two faults it found in Tracktion's stretcher (a
  150 ms silent start, and a place in the file off by up to 95 ms at half the speed). M46: a voice
  costs at most 0.9% of real time resampled and 3.1% stretched, allocating nothing; a stretched
  launch costs 1 to 5 ms on the audio thread, a dropout at blocks of 64, and so does a stretched
  loop's every wrap. M47: Lagrange's images are 68 to 78 dB down while a sound stays under Nyquist,
  but above one everything over Nyquist folds back at full level - since filtered, 83 dB down at
  twenty (§22.11); the gate makes no step; a freeze holds its pitch 4 to 7 dB down; a stretched loop
  had a gap and a click at every pass - since its loop sits below the stretcher, none (§22.12).
  Namespace draft §22.10.
- **A send lane** (§3.10, 2026-10-05, namespace draft §28): **M48** - how closely a rendered send
  follows its lane: the largest error away from its corners, and where a step's middle lands, the
  lane being read one coefficient glide ahead. *Taken 2026-10-05 on a Debug build:* within 0.052 to
  0.058 dB of the lane away from its corners, and a step's middle -26 to -31 ms from where it was
  drawn - a step on a send is the coefficient's 50 ms ramp, straight in gain, begun at the tick
  whose read-ahead first reaches it, and a ramp straight in gain passes its middle in decibels a
  quarter of the way along: 18 to 38 ms early by that arithmetic. Judged within one glide.
- **An OSC cue's curves** (§3.10, 2026-10-08, namespace draft §45): **M51** - a curve on the wire
  against its drawing, and the datagrams a second; **M52** - from a value a device pushes to its
  sample in the written curve, and how many of WFS-DIY's 30 ms pushes a 50 Hz tick takes; **M53** -
  from a push of the SpaceMouse to its datagram, and a constant push integrated against the
  arithmetic. *Measured 2026-10-08* (namespace draft §45.6): M51, 101 datagrams over two seconds, each
  within 0.029 m of the drawing on a 5 m/s ramp; M52, 75 to 85 ms from a push to the curve's ride read
  back over HTTP; M53's arithmetic checked, its time owed to the bench.
- **Pictures read ahead** (§3.19, 2026-10-09, namespace draft §48): **M54** - from GO to the first
  picture, read ahead against cold. *Measured 2026-10-09* on a Debug build (§48.6): a 1920x1080 still
  read ahead is seen on the renderer's first pass after the sample it is shown at (1 to 8 ms), one
  never named about a second later, its decode; a short HAP movie is seen on the first pass either way,
  so its gain is for long movies and files not in the system's cache - owed to the bench. On the
  graphics card, GO on a 3840x2160 still only decoded took 58 ms against 35 ms for one put on the card a
  frame before: its upload, a frame or two at sixty, is now spent before GO.
- **Pictures in a sampler group** (§3.27, 2026-10-09, namespace draft §49): **M55** - from a press to
  the first picture. *Measured 2026-10-09* (§49.4): from the tick a pad's press is applied, a tick and
  a launch horizon - 60 ms at 48 kHz on a 128-sample block - the sample a sound pressed with it starts
  on; a fader's touch, and a movie waiting for its sound, a tick more. A still read ahead with its bank
  is seen on the renderer's first pass after that sample (10 ms on a Debug build), one never read about
  a second later. The light on a projector from a D700 fader is owed to the bench.
- **Process cues** (§3.21, 2026-10-09, namespace draft §51): **M56** - what a tick of a patch costs;
  **M57** - from a device's report to what a patch sent on the wire; **M58** - how many patches of
  fifty objects fit in the budget; **M59** - the canvas's redraw for two hundred boxes. *Measured
  2026-10-09* (§51.6), on the spike that settled the design: two small patches at once, on two
  threads, about 1.6 µs a tick each on a Debug build; and with one patch stuck, a patch already running
  ran on while a patch asked to open waited for ever and, from then, stopped every patch - which is
  why Pd is changed only at a quiet point. Then, all on a Debug build on Windows: a fifty-object patch
  42 µs a tick; a device's report doubled and back at the device in two to three ticks, 33 to 67 ms;
  ten fifty-object patches at once 0.33 ms a tick on average and 0.81 at worst, none late; two hundred
  boxes drawn on the canvas in 15 ms.
- **Timecode generated** (§3.14, 2026-10-12, namespace draft §59): **M63** - how late each MTC message
  leaves against its moment, over ten minutes (the median, the 99th percentile, the worst), alone on
  its port and then sharing it with a SysEx cue; and LTC decoded clean over a ten-minute render, every
  frame where it should be. A real reader - a desk chasing, a timecode display - is owed to the bench.
  *Measured 2026-10-12* (namespace draft §59.6), on a Debug build on Windows at 29.97 drop-frame: MTC
  alone on its port left a median of 0.018 ms after its moment, 1.19 ms at the 99th percentile and
  1.82 ms at worst over 71,933 messages, none dropped; beside a SysEx cue a second on the same port,
  3.36 ms at worst, two messages past 2 ms. LTC decoded every one of 17,983 frames with no error, its
  frames within 0.145 samples of where they belong after ten minutes. A render file cannot show the
  32 ms a 100-byte SysEx holds a real cable for; that, a reader and the hour are the bench's.
- **Timecode chased** (§3.14, 2026-10-12, namespace draft §60): **M64** - how close to the incoming
  frame a member of a time group starts (the median, the 99th percentile and the worst over two
  hundred fires, from LTC and from MTC); and for each chase method over ten minutes against a code
  running 50 ppm fast, with a 0.1 % step, a two-second stop and a thirty-second locate back: the
  steady error, the time to catch up, the jumps and the worst error.
  *Measured 2026-10-14* (namespace draft §60.6, "M64 again"), on a Debug build on Windows at 25 fps,
  after the three faults the first measurement found were mended: an LTC member starts a median of
  0.042 ms after its frame, 0.45 ms at worst among the 181 of 200 fires on time; the 19 others were
  launched as soon as the tick could, under 5.2 ms late, by the publish's cost on a tick that applies a
  command. MTC: +0.32 ms from the port's moment, 1.03 ms at worst on time, 23 late by under 7.5 ms.
  Every chaser held its tolerance for ten minutes: the varispeed chaser 0.06 ms out at +50 ppm and
  1.2 ms at +0.1 %, the timestretch chaser 0.05 and 1.5 ms, the jump chaser jumping when 10 ms out; a
  return caught in 15.4 s by varispeed and 10.5 s by timestretch, a locate in a jump. A real source -
  a DAW, a VTR, a desk - and the hour are owed to the bench.
- **A text field shown** (§3.19, 2026-10-13, namespace draft §61): **M65** - how long a field takes
  from its datagram to the frame that shows it (the median, the 99th percentile and the worst over two
  hundred changes of a forty-character title with an outline and its blur at 1080p), split into the
  tick, the restate, the drawing, the upload and the frame.
- **A blur's cost** (§3.19, 2026-10-13, namespace draft §61): **M66** - what a blur cue costs the
  renderer on a 1080p and a 4K canvas, at radii of 5, 20, 100 and 400 pixels, one blur cue and three,
  on the author's graphics card and on WARP; and what the monitor's tiles cost with a blur in them.
  *Measured 2026-10-13* (namespace draft §61.7, VFX.11), Release, Windows. M65's renderer share - the
  words written to the frame that shows them - 20.4 ms median, 22.8 ms at worst over forty changes; a tick
  (20 ms at most) before it and a projector's frame after it. M66 on the laptop's NVIDIA card: one blur cue
  adds 0.04-0.38 ms a frame at 1080p and 0.14-1.72 ms at 4K, three up to 1.2 and 5.6 ms, the 20 px radius
  the dearest; the monitor's previews 3-9 ms and its tile 12-23 ms on the processor, a tenth of a second
  apart. The Intel Arc the projectors run on, and the whole road from a datagram to light, are the bench's.
- **A QLab picture, imported** (§3.20, 2026-10-13, namespace draft §62): **M67** - a text and a picture
  from the probe workspace (62.6), imported and drawn by the renderer with no window, against QLab's own
  output in the probe's pictures: how far apart their edges are, in canvas pixels, for each placement,
  size, alignment and turn.
- **Script cues** (§3.21, 2026-10-15, namespace draft §66): **M69** - what a tick of a script costs,
  JavaScript and Lua, beside M56's patch; **M70** - ten scripts at once in the budget, beside M58;
  **M71** - from an endless loop to its run failed and its instance freed. *Measured 2026-10-15*
  (§66.6), Debug, Windows: a script doing a fifty-object patch's work 104 to 129 µs a tick in
  JavaScript and 32 to 38 in Lua, against a patch's 42; ten at once 1.1 ms a tick in JavaScript and
  0.4 in Lua, none late; an endless loop failed 1.0 s after it began, the threshold, and its instance
  freed a tick later, in either language; a device's report doubled by a script and back at the
  device in 33 to 66 ms, as a patch's.
- **MQTT** (§3.21, 2026-10-15, namespace draft §67): **M72** - a publish from a client, through
  Go.dot's broker, heard by a script and answered back to the client, end to end; **M73** - fifty
  clients publishing twenty a second each to Go.dot's broker with a script hearing them all, the
  tick's cost and nothing dropped. *Measured 2026-10-15* (§67.6), Debug, Windows: a publish heard
  by a script and its answer back at the client in 61 to 82 ms; 3 000 publishes from fifty clients
  in three seconds every one heard, the script's run late on a few Debug ticks of the 150; Release
  on a machine of its own still owed.
- **DeckLink cards** (§3.19, 2026-10-16, namespace draft §71): **M77** - the testers' probe's flash
  against its embedded beep off a card's cable, frames late over ten minutes, the card's latency and
  skew as its report says them; and in Go.dot a bus on a card against the same bus on the interface.
  Owed to the testers, there being no card on the bench.
- **Video capture** (§3.19, 2026-10-16, namespace draft §72): **M78** - a camera through a capture cue
  to a projector, from a flash before the lens to the flash on the wall, Release; **M79** - an AJA
  card by the testers, as M77.

---

## 7. Vocabulary

Convention at the surface, novelty below the waterline. The stage manager should
notice nothing; the designer should notice everything.

| Term | Meaning |
|---|---|
| **Go.dot** | product name |
| `wfg` | binary / package |
| **Didi** | cue list pane (the one that remembers) |
| **Gogo** | running cues pane (pure present tense, no history) |
| **Doh!** | early-trigger recovery: taking back the last GO (§3.32) — Godot's GO, and Homer Simpson's; *Go Doh!* until 2026-10-02 |
| *Rien à faire.* | empty cue list / idle state |
| *They do not move.* | show complete, all silent |
| *Répétition* | shipped demo/tutorial show |
| **Ubu** | reserved: a future assistant director's helper application |
| **strip** | a fader or a pad on a surface (§3.16); as a resource, a slot of the layout (§3.9e) |
| **slot** | one position in a fixed, typed, exclusive pool declared at load (§3.9e) |
| **sampler group** | a group the hand plays from strips; GO arms it (§3.27) |
| **takeover** | how an arming sampler group treats what is already on its strips: group exclusive or strip exclusive (§3.27) |
| **refresh** | GO on a running sampler group: strips lost to eviction are re-claimed (§3.27) |
| **DCA** | a trim object that cues and groups are assigned to; nestable (§3.28) |
| **persistent cue** | a cue asserted at every trigger and relaunched if it is not running (§3.29) |
| **timbre** | a run's spectral colour at its current position — hue from the centroid, saturation from flatness (§3.30) |
| **mic cue** | a cue whose sound is a live input, through a rack channel (§3.18) |
| **named input** | an input of the show, by name, packed onto the logical inputs (§3.18, §6.2) |
| **rack channel** | a track of the live rack with a name, a width class and its own plugins; a slot (§3.9e, §3.18) |
| **sampling channel** | a rack channel with a recorder between its plugins (§3.31) |
| **take** | what a sampling channel recorded tonight, in memory for the session until kept (§3.31) |
| **layer** | a pass laid on a take while it loops, undone one at a time (§3.31) |

---

## 8. Platforms and licence

**Licence:** GPL-3.0, consistent with WFS-DIY and compatible with Tracktion
Engine's GPL-3 option. Decide the per-file header notice string and whether the
copyright holder is the author personally or **Pix et Bel** — much easier at
commit one than with contributors in the history.

**Platforms:** Linux, macOS, Windows for engine and desktop UI. Tablet client
platform-agnostic. The Linux requirement is what makes Mackie-first
non-negotiable (§3.16).

---

## 9. Immediate next actions

*Status 2026-09-10:* 2–5 are done; 1 is partly done (the extension bytes were
answered on the unit, §6.4); 6 is Phase 10's. The current next actions are the
devplan's.

1. Read `Multi DAW [en].pdf`, `Mackie [en].pdf`; open the CSI `.mst` and the
   Bitwig script for the D700's extension vocabulary. Request the byte-level
   extension list from Asparion.
2. Run the seven TE validation spikes (§6.1). The polyphony model stands unless
   #2 or #4 fails.
3. Draft the parameter-tree namespace and node metadata schema.
4. Draft the RELAX NG schema for the document bundle.
5. Write `CLAUDE.md` from §4 verbatim.
6. Settle the timecode-chase tick derivation (§3.14). *Settled 2026-10-12 (namespace draft §60,
   AII): the tick never follows the code.*

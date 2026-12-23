# Go.dot's patches to Tracktion Engine

Changes Go.dot makes to Tracktion Engine, applied by the build to the submodule's
working tree at `ThirdParty/tracktion_engine`. Decision DQ (2026-09-28): a patch the
build applies, not a fork. The engineering record is namespace draft §22.3.

- `series` lists the patches in the order they apply. A line starting with `#` is a
  comment.
- Each patch is a `git diff` of files inside the submodule, under a header saying what
  it does and why. `git apply` skips the header.
- Each file a patch touches is in no other patch, so `refresh` can split the tree's
  diff back into them.
- Every hunk that changes Tracktion carries a comment saying Go.dot modified it, when,
  and in which patch. That is GPL-3's section 5(a) for a modified work; keep it when
  editing.

**Who applies them.** `cmake/WfgTracktionPatches.cmake`, on every configure, before a
Tracktion source is read. When the series is already on, it touches nothing. A tree
carrying anything else stops the configure, with the commands to look at it and clean
it. `scripts/check-pins.py` check (g) asks the same question before any toolchain
exists.

**By hand**, `python3 scripts/te-patches.py`:

| Command | Does |
|---|---|
| `status` | which state the tree is in |
| `apply [--3way]` | put the series on; `--3way` after a pin move |
| `revert` | take it off, before pulling or making a pin move |
| `refresh` | rewrite each patch from the tree after editing the submodule |
| `new <name> <file>...` | start a patch over files no other patch touches |

Moving the Tracktion pin is in the root `README.md`, under *Bumping a pin*.

| Patch | Since | What |
|---|---|---|
| `0001-auto-tempo-clips-may-resample.patch` | 2026-09-28 | `EngineBehaviour::autoTempoClipsUseDefaultTimeStretcher()`: an auto-tempo clip left at `disabled` may be resampled instead of stretched. Upstreamable. |
| `0002-launched-clip-speed.patch` | 2026-09-28 | `LaunchHandle::SpeedSource`: a launched clip's speed, which can move while it plays, read by `WaveNodeRealTime` and `SlotControlNode`; the varispeed gate and the stretched freeze at nought; the stretcher primed at one and aimed for the speed it will play at (its output latency reported on its own, in `TimeStretcher`), and primed again at its first read when its file was not there to prime it at the build; the Lagrange reader tracking the interpolator exactly (no click at a ratio that is not a whole number of frames a block, nor at a rebuild mid-play), and low-passing the file above one so a speed does not alias; a launched clip's loop below its resampler and its stretcher (`UnrolledLoopReader`), so a stretched loop does not start its stretcher again at every pass; and `LaunchHandle::LoopSource`, loop points that move while the clip plays, read by that reader (2026-10-06); and (2026-10-13, TG.11's faults) a segment with no loop read as the file going forwards as well as backwards, and Signalsmith's input carried to the part of a frame from chunk to chunk, so a stretched speed is not rounded to a whole number of frames in 256 - with Signalsmith (vendored in Tracktion) analysing its previous input again whenever it is not exactly one interval back, so a stretch near one keeps its pitch; and (2026-10-14, TG.12's CI run) a slot rebuilt while its clip plays carries the offset the clip was launched at, so arming another cue no longer makes every cue playing fade its next block in from its last sample (both slot carries gone on 2026-11-02: Tracktion's own `e42d82f` shares that state with the node it replaces); and (2026-11-29, namespace draft 156) the file cache's reader carries 64 of a file's channels where it cleared every one past the thirty-second, in this patch because it holds that file; and `WaveNodeRealTime` takes the replaced node's per-channel state only when it is large enough, where a clip given a wider file than the one it was built on played its first channels and silence in the rest (found by the mixdown stage, upstreamable). |
| `0003-clang-libstdcxx15-playhead.patch` | 2026-11-19 | `AudioClipPlayhead::state` initialised (`{ State {} }`): Clang against GCC 15's libstdc++ (Ubuntu 26.04) refused `std::atomic<State>`'s default constructor for a nested class with member initialisers, so Tracktion did not compile there. Upstreamable; goes when Tracktion has it. |

## What Tracktion has been told

Tracktion's own bugs that these patches mend are issues in its repository,
`https://github.com/Tracktion/tracktion_engine/issues/<number>`. **Before moving the pin, look at
each: one closed by a fix retires its part of a patch, or meets it.** As read on 2026-12-23:

- Our pin is `a5e44996f5f` (`develop`, 2026-10-24). `develop` is at `f222a3b2` (2026-12-19) and
  still has not touched `tracktion_WaveNode.cpp` since 2026-09-15 nor `tracktion_TimeStretch.cpp`
  since 2026-09-07: of everything below, only #558 is mended on `develop`.
- The mending is on **`feature/v3.6`** (at `d17f07ae`, 2026-12-17), which reaches `develop` when
  Tracktion's pull request #504 "v3.6" merges. It is open and a draft.
- What is not yet mended there has a written plan, Tracktion's draft pull request **#565**
  (2026-12-22, against `feature/v3.6`): nothing built, four questions waiting on Tracktion's own
  answer. It says our patches were not opened to write it.

| Issue | Tracktion's fault | Mended here by | Where it stands at Tracktion |
|---|---|---|---|
| #554 | `LagrangeResamplerReader` resamples each block at a rounded ratio and moves the file every block | 0002: the reader tracks the interpolator exactly | **closed** 2026-12-22: mended on `feature/v3.6` by its #466 (merged there 2026-11-25). Not on `develop` |
| #555 | the stretcher is primed as if input and output frames were the same, so it is misplaced at speeds other than one | 0002: primed at one, aimed for its speed, `TimeStretcher::getOutputLatencySamples()` | open, in the plan #565: the same added call, the prime made at the read and at the clip's speed, by a count that "isn't quite the report's formula" |
| #556 | a stretcher built before its file is in the cache primes on silence | 0002: primed again at its first read | open, in the plan #565 |
| #557 | a cache miss during playback leaves a stretched clip behind for good | 0002: the place is kept across a miss | open, in the plan #565: silence fed for what was missed, as here |
| #558 | `SlotControlNode` does not carry `wasPlaying` across a rebuild, so a playing launched clip ticks | nothing any more: 0002's hunk went on 2026-11-02 | **closed** 2026-12-22: mended by Tracktion's own `e42d82f` (2026-10-08, its #458), which is in our pin |
| #559 | a beat-based clip's loop starts its stretcher again at every pass: a gap and a click | 0002: the loop below the stretcher, `UnrolledLoopReader` | **closed** 2026-12-22: mended on `feature/v3.6` by its #463, and #465 for a clip with a warp map (both merged there 2026-11-25). Not on `develop` |
| #560 | a request, not a bug: auto-tempo and launcher clips always get the default stretcher | 0001, whole | open: the plan #565 would add `EngineBehaviour::autoTempoClipsUseDefaultTimeStretcher()` under our name for it, in a pull request of its own, if Tracktion says yes |
| #561 | `LagrangeResamplerReader` can ask for more frames than the scratch buffer or the file cache allow at high ratios | 0002: such a read is split | open, in the plan #565 |
| #513 | `WaveNodeRealTime` takes the replaced node's per-channel state whatever its size: a clip given a wider file plays silence in the extra channels | 0002: the state is taken only when it is large enough | open, in the plan #565: the same guard. The file cache's 32 channels stay out of it, so that part of 0002 stays ours |
| #473 | `SignalsmithStretcher::getFramesNeeded` rounds every block, so the input drifts | 0002: the input carried from chunk to chunk (namespace draft §22.13) | open, in no plan, unanswered; `feature/v3.6` still rounds |

**What a move onto v3.6 will meet.** The Lagrange reader and the loop are mended there in
Tracktion's own way, on the very readers where 0002 also holds what is Go.dot's alone: the speed
source, the low-pass above one, the loop points that move, the file read backwards. So those hunks
do not simply go; they are written again over Tracktion's readers. And the plan #565 leaves out,
by name, **a speed moved while the clip plays** (its numbers: from 1 to 2 mid-play the source is
left 91 ms behind, from 1 to 0.5 49 ms ahead, until the next seek) - which is what a Go.dot speed
fade on a stretched cue is. 0002 is no further on there: it aims a prime for the speed the
stretcher has when it is primed, and nothing again when the speed moves (namespace draft §22.12).

Where they came from:

- **#554 to #561** were opened by Tracktion on 2026-12-19, one for each point of the author's forum
  report of 2026-09-29 (namespace draft §22.12), and answered there the same day:
  https://forum.juce.com/t/wavenoderealtime-readers-resampler-rounding-stretcher-priming-cache-misses-loop-wraps-and-slot-rebuilds/69617.
  Each links patch 0002 **as it stood at `41269338`** (2026-09-29, 1,322 lines). What the patch
  has gained since is not in that copy.
- **#513** was opened by Tracktion on 2026-11-30 from the author's second report (namespace draft
  §156, MC.3):
  https://forum.juce.com/t/wavenoderealtime-silences-a-clips-extra-channels-after-its-source-file-is-changed-for-a-wider-one/70045.
- **#473** is another user's report, 2026-10-16, of the fault §22.13 found three days earlier. It
  proposes the same carry.
- **#523** (2026-12-05, not ours and mended by nothing here) is a different fault in the function
  #513 is about. Tracktion's pull request for it is #535, open; the plan #565 says the two touch
  neighbouring lines, do not contradict each other, and that #535 "keeps #513's bug as it is".
- **#553** (2026-12-19, not ours): the sinc resampler starting from silence after a jump. In the
  plan #565, which also gives the Lagrange reader its interpolator's whole history after a jump.

Said back on the issues, 2026-12-19, from the author's account at his word ("You can add your
notes to the GH issues"):

- **#558**: that `e42d82f` already mends it and it can be closed; and, for anyone back-porting,
  that `wasPlaying` carried without `lastOffset` puts a ramp into every playing clip at each
  rebuild (what namespace draft §60 found on 2026-10-14). Tracktion closed it on that, with
  thanks, 2026-12-22.
- **#473**: that we mended the same rounding the same way, and what the carry uncovers -
  Signalsmith's sample of slack, a stretch near one 1.2 cents out of tune (§22.13) - with our
  one-line change to `signalsmith-stretch.h` and the measurements. No answer yet.

Nothing was added to the others: their descriptions are right.

Tracktion's reply of 2026-12-19 also says where reports go from now on: bugs and requests to
GitHub Issues, questions to GitHub Discussions (its `f222a3b2` says so in its own documents). The
forum is no longer the route. Still unreported: what 0003 mends.

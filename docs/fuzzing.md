# Fuzzing

The unit suite pins the malformed inputs someone thought of. Fuzzing looks for the
ones nobody did, in the modules that read bytes Go.dot did not write: a file from
another application, a datagram from the network. A crash or a hang there is a
bug on the path that must never block (PRD §4, law 1) or in a show file someone
trusts (law 3).

## What is fuzzed

| Target | Module | Contract it checks |
|---|---|---|
| `fuzz_osc` | `OscCodec` | never crashes, never reads outside the buffer; a refusal always carries `reason` and `error`; what decodes also encodes, and decodes again to the same packet (a packet holding a NaN or infinity is exempt - the decoder delivers it, the entry points downstream refuse it) |
| `fuzz_bplist` | `Bplist` (`parse`, `Archive`) | never reads outside the file; a refusal always says why; every reference in a parsed table points inside it; a parsed archive is walked as the QLab import walks it, including archives held as data |

| `fuzz_qlab` | `QlabReader`, `QlabWalk` | a workspace's bytes never read past the file; a refusal always says why; what reads is walked three ways - every list; every cue given a channel count, a picture size and a font; and with zero and negative sizes; only an item's last range runs to the end (§99); every sysex a MIDI cue is given runs from F0 to F7, in a manual's spelling (§100) - its seeds hold MIDI cues of each type, a hotkey, a MIDI trigger, a devamp, a camera, an Eos and two QLab machines, and a cart |
| `fuzz_als` | `AlsReader`, `AlsWalk` | the set's XML never read past its text; a refusal always says why; a third-party plugin's state is never longer than the text it came from; what reads is walked whole, scene by scene, with scenes out of range, and every clip's warp asked for hostile beats and a tempo of nought; every send the walk makes - a sound's, and an aux's own (namespace draft §93) - is aimed at a mix it made, at a level that is a number, along a lane whose levels are numbers |

The first two are standard-library only. The QLab and Ableton targets need
`juce_core` (they take a `juce::File` or an `XmlElement`), which the build compiles
as one translation unit, uninstrumented, from `ThirdParty/JUCE` - checked out
shallow, it is the only submodule needed. They are skipped with a message when it
is absent, and are built on Linux and on macOS (through `juce_core.mm` and the
frameworks the module names); the CI job is Linux. They link a copy of one two-line function
from `ImportCommon.cpp` (`tests/fuzz/FuzzImportShim.cpp`), which cannot be linked
whole: change the two together. The importers above them (`QlabImport`,
`AlsImport`) reach the document model and are not fuzzed. Not fuzzed, on purpose: the engine, the cues and the GO logic (ordering
and state, which the suite covers), the audio thread (rtsan), and hardware paths.

## Running

```
cmake -S tests/fuzz -B build/fuzz && cmake --build build/fuzz
ctest --test-dir build/fuzz                          # 20000 mutations per target
git submodule update --init --depth 1 ThirdParty/JUCE   # first, for fuzz_qlab and fuzz_als
build/fuzz/fuzz_osc --mutate 1000000 42              # longer, seed 42
build/fuzz/fuzz_bplist crash-input                   # replay a failing input
```

Or `-DWFG_BUILD_FUZZ=ON` on the main configure. GCC or Clang; ASan and UBSan are
always on. The default build uses the built-in mutator (`FuzzDriver.cpp`), which is
deterministic: the same seed number is the same run. For coverage-guided runs with
Clang and libFuzzer:

```
cmake -S tests/fuzz -B build/fuzz-lf -DCMAKE_CXX_COMPILER=clang++ -DWFG_FUZZ_ENGINE=libfuzzer
build/fuzz/fuzz_osc --write-seeds corpus     # the driver build writes the valid seeds
build/fuzz-lf/fuzz_osc corpus -max_total_time=600
```

## Which seeds CI runs

Two passes for each target. The first is `ctest`'s, 20000 mutations on seed 1: the same
every run, so what was found stays found. The second is 100000 mutations on **the run's
own id** as the seed - a number no run has had, and the same one when that run is run
again, so a red there is not a flake. Its log prints the line that repeats it:

```
build/fuzz/fuzz_qlab --mutate 100000 51688095026
```

Until 2026-12-25 CI ran seed 1 alone, and so the same 20000 mutations each time (audit
2026-12-24, A71). A red on the run's own seed is a fault in a reader as it stands, and
seldom the pushed commit's.

## When one fails

The failing input is left as `crash-input` in the working directory. Reproduce it,
fix the module, and add the case to that module's own tests (`BplistTests.cpp`,
`OscCodecTests.cpp`) - the fuzz target finds it, the unit test keeps it found.

## Found so far

Each is pinned by a case in the module's own tests.

- `Archive::className` indexed the object table with `none` when a class's
  `$classname` was itself a UID resolving to `$null` or past the archive: an
  out-of-bounds read on a malformed QLab workspace. Fixed; pinned in
  `BplistTests.cpp`.
- The Ableton set reader and walker, on their first run:
  - **A loop end of 1e308 beats made `AlsWalk`'s curve grid run until memory did** (and a
    zero step would have run for ever). The grid is bounded at 100000 points and skipped
    for a span or step that is not a number. `AlsWalkTests.cpp`.
  - **Signed overflow in `AlsReader`**: an attribute past an int's range was added to
    (`channel + 1`). `integer()` now saturates and reads a NaN as its fallback, and a
    MIDI channel past 15 - Live counts 0 to 15 - is no mapping. `AlsReaderTests.cpp`.
  - **A read past the end of the text inside JUCE's `XmlDocument`** when a set stops in
    the middle of an `&#x` entity: its `readEntity` steps over the end it just found.
    What it then reads is the allocation's leftover bytes, which is why the input fails
    only after other inputs have run. `readSetXml` refuses a text that does not end at a
    tag, in words ("it ends before its last tag"), which is also what a cut-short file is.
    `AlsReaderTests.cpp`.
  - **`flagResting` read a slot that was not there** when a return carries a track's Id
    (the lookup by Id finds the return, which has no slots). `AlsWalkTests.cpp`.
- The Ableton set reader and walker again, once its seeds reached the plugin readers
  and the auxes (2026-10-19, namespace draft §93, on the Mac mini):
  - **An output routed to `External/S1e20`** was converted to an int past its range
    (undefined). A channel no interface could have is no channel. `AlsReaderTests.cpp`.
  - **A warp marker at 1e308 seconds** made the warp's slope an infinity, and a
    send's lane came out through a level that was not a number. A marker more than a
    year either way is no marker, `sampleSecondsAt` answers a number of seconds
    whatever it is asked, and a lane point at no second or no level is dropped.
    `AlsWalkTests.cpp`.
  - In the same shape, and found by reading rather than running: the QLab reader
    converted a picture's bounds and a surface's size from doubles to ints; they
    are saturated now.
- The QLab walk, on a longer run (400000 mutations, seed 7): **an unnamed fade
  aimed at itself**, or a fade and a stop aimed at each other, took its name from its
  target's for ever - a stack overflow. A target's name is followed four deep, then
  its type is said. `QlabWalkTests.cpp`.
- The QLab walk again, on seeds CI had never run (2026-12-25, seeds 906 to 965 on the
  Mac mini; thirty-eight of the sixty, and not seed 1): **a level for cue output 2147483647**.
  Pairing an output with "the one after it" - the pairing of namespace draft §113, newer
  than the long runs of October - was a signed overflow, and its bus was put on that
  channel of the interface. An output numbered past 1024 is not one: its levels are left
  out, and the import says so. `QlabWalkTests.cpp`.

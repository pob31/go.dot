# Go.dot's own changes to JUCE

Changes Go.dot makes to JUCE itself, for what JUCE does not do yet, carried on the
JUCE Go.dot pins and applied by the build to the submodule's working tree at
`ThirdParty/JUCE`, beside JUCE's own fixes in `patches/JUCE/`.

**Why a second series.** `patches/JUCE/` holds only fixes JUCE has already made,
taken as JUCE wrote them; its README says a change of Go.dot's own is not made
there. Some changes are Go.dot's own and still have to be in JUCE: the author's
decision BFD of 2026-10-31 (namespace draft §125) gives them this folder, so the
two kinds are never mixed and each goes for its own reason - a fix when the pin
reaches the JUCE release that has it, a change of Go.dot's own when JUCE does the
same or Go.dot stops needing it.

- `0001-macos-touch-sources.patch` (2026-10-31): `canUseTouch()` answers true on
  macOS, so the USB touch panel reader (spatcore's `MacHidTouchManager`) can hand
  JUCE each finger as a touch source of its own. spatcore's own patch, which
  WFS-DIY carries too, with Go.dot's notice. Goes when JUCE lets a touch source
  exist on the Mac, or when the panel reader no longer injects.
- `0002-coreaudio-aggregate-no-clock.patch` (2026-11-20): an aggregate device with
  neither a clock device nor a main sub-device answers `getClockingDeviceUid()`
  with no string, and JUCE took its length - a crash in any scan of the audio
  devices that meets one (GitHub's macOS runner did, at every push for two days).
  No string is no name. Reported as juce-framework/JUCE issue 1813; JUCE tests
  the string itself from develop commit `eb0faf5b` (2026-12-11), in no release
  yet. Goes when the pin moves to the first JUCE release that has it.
- `0003-threadpool-never-kills-idle.patch` (2026-12-25): a thread pool that goes
  gave each of its threads half a second to end and killed it then. On a loaded
  Windows machine a thread can still be starting by that time, holding the lock
  every thread start takes, and no thread of the process ever started again. One
  that carries no job is now waited for (namespace draft §196). Reported as
  juce-framework/JUCE issue 1857. Goes when JUCE no longer kills one.
- `0004-javascript-runs-promises.patch` (2026-12-26): JUCE's `JavascriptEngine` never
  ran the queue a promise leaves its continuation on, so nothing after an `await`
  or in a `.then` ran in a script cue. Run at the end of every call into the
  engine now (namespace draft §198, audit B141), and a promise rejected with nobody
  to hear it told to the script's `onunhandledrejection` (§200). Reported as
  juce-framework/JUCE issue 1858. Goes when JUCE runs it.
- `0005-javascript-regexp-interrupted.patch` (2026-12-26): QuickJS ran one regular
  expression as one instruction, so one that backtracks badly outlived
  `JavascriptEngine::stop()` for hours. It asks whether it has been interrupted
  every 65,536 steps now (namespace draft §198, audit B89). Reported as
  juce-framework/JUCE issue 1859: QuickJS itself has done the same since 2025, and JUCE
  carries it as it was in 2021. Goes when QuickJS in JUCE does.

The rules are `patches/JUCE/`'s, and so is the machinery:

- `series` lists the patches in the order they apply.
- Each file a patch touches is in no other patch **of either series**, so
  `refresh` can split the tree's diff back into them; `scripts/check-pins.py`
  check (g) says so if two patches meet on one file.
- Every hunk carries a notice saying Go.dot modified the file, when, and in which
  patch - section 5(a) of the AGPL-3 JUCE is used under.
- JUCE stores its sources in CRLF, so a patch to one carries CR on every hunk line;
  `.gitattributes` keeps these files byte for byte (`-text`).
- Applied on every platform, whatever file a patch touches, so every build tree has
  one state.

**Who applies them.** `cmake/WfgJucePatches.cmake`, on every configure, after
JUCE's own fixes, with its own stamp (`wfg-applied-JUCE-local` in the submodule's
git directory). **By hand**, `python3 scripts/patches.py JUCE-local` with
`status`, `apply [--3way]`, `revert`, `refresh` or `new <name> <files>`.

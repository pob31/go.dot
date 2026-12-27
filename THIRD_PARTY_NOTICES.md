# Third-Party Notices

Go.dot incorporates the third-party libraries below. Their licences and
copyright notices are recorded here, once, as fact.

This file records notice obligations, per dependency. Go.dot's own licence, and
how it relates to its dependencies', is discussed once in
[`README.md`](README.md#a-note-on-juce) and nowhere else in this tree.

**In a download**, the paths below that begin with `ThirdParty/` are the source
tree's; the texts themselves are in the `licences` folder beside this file, one a
library.

Twelve submodules supply nearly everything below, plus one nested inside another
(`asio`, under `juce_simpleweb`). Three folders hold headers or sources vendored by
Go.dot itself - `ThirdParty/spout`, `ThirdParty/ndi` and `ThirdParty/decklink` - and
no dependency here is fetched at configure time — the pins are in `.gitmodules`
and enforced by `scripts/check-pins.py`.

---

## JUCE Framework

- **Website**: https://juce.com
- **Version**: 9.0.4+26 (`develop`; it reports itself 9.0.5), commit
  `7ff644f65d7daa1428c34b9738ebb5c449dc9172`, **modified by Go.dot** (below)
- **Licence**: AGPLv3 or commercial JUCE Licence
- **Copyright**: Raw Material Software Limited

The JUCE modules are dual-licensed under the
[AGPLv3](https://www.gnu.org/licenses/agpl-3.0.en.html) and the commercial
[JUCE 8 End User Licence Agreement](https://juce.com/legal/juce-8-licence/).
Go.dot uses JUCE under the AGPLv3 path. Full text:
`ThirdParty/JUCE/LICENSE.md`.

Go.dot links `juce_core`, `juce_events`, `juce_data_structures`,
`juce_audio_basics`, `juce_audio_formats`, `juce_audio_devices`,
`juce_audio_processors`, `juce_audio_utils`, `juce_dsp` and `juce_osc`.
`juce_graphics`, `juce_gui_basics` and `juce_gui_extra` arrive transitively
through `juce_audio_processors` — an unbreakable chain in JUCE, which is why
this headless Phase 0 binary is nevertheless GUI-linked and why the Linux
package list carries X11, freetype and fontconfig.

**Modified.** Since 2026-10-14 Go.dot builds JUCE with fixes JUCE has already
made in later releases, carried on the commit above because Tracktion Engine
pins it. (The first, `0001-string-malformed-utf8.patch`, went when the pin moved
to JUCE 9 on 2026-11-02: the commit above has it.) They are kept in `patches/JUCE/` and applied by the build to the
submodule's working tree (`cmake/WfgJucePatches.cmake`). The corresponding
source of the JUCE in a Go.dot binary is therefore the commit above **plus** the
patches that `patches/JUCE/series` lists, in its order. Every file a patch
touches carries a notice saying Go.dot modified it, when, and in which patch -
AGPL-3, section 5(a):

- `0002-wav-aiff-malformed.patch` (2026-11-02): JUCE's commits `8c0c0d9b25ca`
  and `8493b2c3caae` (in 8.0.17 and 9.0.5), so a WAV or AIFF with a malformed
  channel count or frame is refused where it is read.
- `0003-xml-entities-depth.patch` (2026-11-02): JUCE's `f8a5c5d80f3b` and
  `3342d409111e` (8.0.17, 9.0.5), so a parsed document reads no other file as
  its DTD, and nesting and entity expansion have an end.
- `0004-zip-links-sizes.patch` (2026-11-02): JUCE's `31b3b680639c` and
  `2303b551cf51` (8.0.17, 9.0.5), so unzipping follows no link out of its
  folder and trusts no entry's size.
- `0005-png-gif-loaders.patch` (2026-11-02): JUCE's `ab9047fb26f2` and
  `b90de9702124` (8.0.17, 9.0.5), so a PNG's dimensions and a GIF's codes are
  checked before decoding.

**And Go.dot's own changes** (since 2026-10-31), a second series kept in
`patches/JUCE-local/` and applied by the same file after the fixes above, each
file it touches carrying the same notice. The corresponding source is the commit
above plus both series:

- `0001-macos-touch-sources.patch` (2026-10-31): `canUseTouch()` answers true on
  macOS, so a USB touch panel's fingers reach JUCE as touch sources (namespace
  draft §125).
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
- `0004-javascript-runs-promises.patch` (2026-12-26, 2026-12-27): JUCE's
  `JavascriptEngine` never ran what a promise leaves to be run, so nothing after an
  `await` ran in a script cue. Run at the end of every call into the engine now
  (namespace draft §198), and a promise rejected with nobody to hear it is told to
  the script's `onunhandledrejection` (§200). Reported as juce-framework/JUCE issue 1858. Goes when JUCE runs it.
- `0005-javascript-regexp-interrupted.patch` (2026-12-26): a regular expression in
  QuickJS asks, every 65,536 steps, whether its script has been stopped. Reported
  as juce-framework/JUCE issue 1859. Goes when QuickJS in JUCE does.

JUCE bundles further dependencies with their own licences. HarfBuzz, SheenBidi,
QuickJS and the LV2 SDK have entries of their own below; these are compiled in too,
from JUCE's own modules and unmodified:

| Library | What of Go.dot uses it | Licence |
|---|---|---|
| **FLAC** (Josh Coalson, Xiph.Org Foundation) | reading a FLAC sound | BSD 3-Clause |
| **Ogg** and **Vorbis** (Xiph.Org Foundation) | reading an Ogg sound | BSD 3-Clause |
| **zlib** (Jean-loup Gailly, Mark Adler) | archives, PNG, an Ableton set | zlib |
| **libpng** (the PNG Reference Library Authors) | a PNG picture | PNG Reference Library Licence 2.0 |
| **The Independent JPEG Group's library** (Thomas G. Lane and others) | a JPEG picture | the IJG licence: *this software is based in part on the work of the Independent JPEG Group* |
| **libwebp** (Google) | compiled with the picture readers | BSD 3-Clause |
| **LunaSVG** and **PlutoVG** (Samuel Ugochukwu) | drawings in the window | MIT |
| **The VST3 SDK** (Steinberg Media Technologies) | hosting VST3 plugins | MIT |
| **The ASIO SDK** (Steinberg Media Technologies), Windows only | an ASIO interface | GPL-3.0 path of Steinberg's dual licence |

VST and ASIO are trademarks of Steinberg Media Technologies GmbH. See
`ThirdParty/JUCE/LICENSE.md` for the complete list of what JUCE carries.

---

## Tracktion Engine

- **Website**: https://github.com/Tracktion/tracktion_engine
- **Version**: develop (3.5.0), commit `a5e44996f5f08dfa6af5f5d02d900fb3cfa37422`,
  **modified by Go.dot** (below)
- **Licence**: GPLv3 or commercial Tracktion licence
- **Copyright**: Tracktion Corporation

Go.dot uses Tracktion Engine under the GPLv3 path, and links the
`tracktion_core`, `tracktion_engine` and `tracktion_graph` modules.

**Modified.** Since 2026-09-28 Go.dot builds Tracktion Engine with a series of
changes of its own, kept in `patches/tracktion_engine/` and applied by the build
to the submodule's working tree (`cmake/WfgTracktionPatches.cmake`; namespace
draft §22.3). The corresponding source of the Tracktion Engine in a Go.dot binary
is therefore the commit above **plus** the patches that
`patches/tracktion_engine/series` lists, in its order. Every file a patch touches
carries a notice saying Go.dot modified it, when, and in which patch - GPL-3,
section 5(a):

- `0001-auto-tempo-clips-may-resample.patch` (2026-09-28): an engine behaviour
  that lets an auto-tempo clip left at `disabled` be resampled rather than handed
  the default time-stretcher.
- `0002-launched-clip-speed.patch` (2026-09-28): a speed source a launched
  clip's handle can carry, read by its wave node and its slot so the clip plays
  at a speed that moves; a freeze at nought for a stretched clip; and the Lagrange
  reader made to track the interpolator exactly, so a ratio that is not a whole
  number of frames a block no longer clicks, and made to low-pass the file above
  one, so a speed does not alias; a stretcher primed for the speed
  it will play at, which its output latency, now reported on its own, says how
  to aim; and a stretcher primed before its file was read primed again when it
  is first read, so a stretched clip no longer opens on a latency of silence;
  and a launched clip's loop moved below its resampler and its stretcher, so a
  stretched loop no longer starts its stretcher again at every pass.
- `0003-clang-libstdcxx15-playhead.patch` (2026-11-19): a clip playhead's state
  given its first value where it is declared, which Clang needs with GCC 15's C++
  library.

Tracktion Engine vendors several libraries of its own inside
`modules/3rd_party/` and `modules/tracktion_engine/3rd_party/`. The ones that
actually compile into a Go.dot binary, or that Go.dot uses directly, are listed
below. The rest — airwindows, crill, expected, magic_enum, nanorange, rigtorp —
are permissively licensed and reach us only as headers Tracktion Engine
includes; see the files in those directories for their notices.

---

## doctest

- **Website**: https://github.com/doctest/doctest
- **Version**: 2.4.11 (vendored by Tracktion Engine at
  `modules/3rd_party/doctest/`)
- **Licence**: MIT
- **Copyright**: (c) 2016-2023 Viktor Kirilov

Go.dot's unit-test suite (`wfg_tests`) uses doctest through Tracktion Engine's
own wrapper header, `<3rd_party/doctest/tracktion_doctest.hpp>` — never
`doctest.h` directly, so TE's warning suppression comes with it. Using the
vendored copy means Go.dot needs no additional test-framework submodule.

---

## libsamplerate

- **Website**: https://github.com/libsndfile/libsamplerate
- **Licence**: BSD-2-Clause
- **Copyright**: (c) 2002-2016 Erik de Castro Lopo <erikd@mega-nerd.com>

Vendored by Tracktion Engine at `modules/3rd_party/libsamplerate/` and compiled
**unconditionally** into `tracktion_engine_playback.cpp`. That is the fact
behind a build-system decision worth recording: varispeed works in Go.dot with
no build flag at all. Only one `TRACKTION_ENABLE_TIMESTRETCH_*` option is set,
Signalsmith's, and that is for time-stretch.

Full licence text:
https://github.com/libsndfile/libsamplerate/blob/master/COPYING

---

## SoundTouch

- **Website**: https://www.surina.net/soundtouch
- **Licence**: LGPL-2.1-or-later
- **Copyright**: (c) Olli Parviainen

Vendored by Tracktion Engine at
`modules/tracktion_engine/3rd_party/soundtouch/`.

Measured, and the reason this entry exists at all: three SoundTouch translation
units — `BPMDetect.cpp`, `PeakFinder.cpp` and `FIFOSampleBuffer.cpp` — are
included **outside** the `#if TRACKTION_ENABLE_TIMESTRETCH_SOUNDTOUCH` guard in
`tracktion_engine_timestretch.cpp`, and therefore compile into every binary
regardless of the time-stretch flags. Go.dot sets none of those flags; SoundTouch
code is in the binary anyway.

LGPL-2.1-**or-later** upgrades to LGPL-3, which is compatible with GPL-3.0, so
this is a notice obligation and not a conflict.

---

## Signalsmith Stretch, and Signalsmith Linear

- **Website**: https://github.com/Signalsmith-Audio/signalsmith-stretch
- **Licence**: MIT (both)
- **Copyright**: (c) 2022 Geraint Luff / Signalsmith Audio Ltd. (Stretch);
  (c) 2025 Signalsmith Audio (Linear)

Vendored by Tracktion Engine at
`modules/tracktion_engine/3rd_party/signalsmith-stretch/`, with the Linear
library it uses for its FFT beside it in `signalsmith-linear/`. Header-only, and
compiled in since 2026-09-28 by `TRACKTION_ENABLE_TIMESTRETCH_SIGNALSMITH=1`: it
is the time-stretcher behind a media cue's `timestretch` mode (namespace draft
§22). The licence texts are `LICENSE.txt` in each of the two directories.

---

## rpmalloc

- **Website**: https://github.com/mjansson/rpmalloc
- **Licence**: Public Domain (also available under MIT)
- **Copyright**: (c) 2016 Mattias Jansson

Vendored by Tracktion Engine at `modules/3rd_party/rpmalloc/`, which uses it for
its real-time allocator.

---

## magic_enum, MPMCQueue, expected, crill and farbot

- **Websites**: https://github.com/Neargye/magic_enum, https://github.com/rigtorp/MPMCQueue,
  https://github.com/TartanLlama/expected, https://github.com/crill-dev/crill,
  https://github.com/hogliux/farbot
- **Licences**: MIT (magic_enum, MPMCQueue, farbot), CC0 1.0 (expected), Boost Software License 1.0 (crill)
- **Copyright**: (c) 2019-2023 Daniil Goncharov (magic_enum); (c) 2020 Erik Rigtorp
  (MPMCQueue); (c) 2019 Fabian Renn (farbot); (c) 2022 Timur Doumler and Fabian
  Renn-Giles (crill); Sy Brand, who has put it in the public domain (expected)

Header-only, vendored by Tracktion Engine under `modules/3rd_party/` and, for farbot,
`modules/tracktion_graph/3rd_party/`, and compiled into it.

---

## choc

- **Website**: https://github.com/Tracktion/choc
- **Version**: 1.0.0 (vendored by Tracktion Engine at `modules/3rd_party/choc/`)
- **Licence**: ISC
- **Copyright**: (c) Julian Storer / Tracktion

Header-only. Reaches Go.dot through Tracktion Engine, including via the doctest
wrapper header the test suite uses.

---

## QuickJS (in JUCE's juce_javascript)

- **Website**: https://bellard.org/quickjs/, https://github.com/bellard/quickjs
- **Version**: as JUCE's pin carries it, at `modules/juce_javascript/choc/javascript/choc_javascript_QuickJS.h`
- **Licence**: MIT; wrapped by choc (ISC) and JUCE's `juce_javascript` module (AGPLv3 or commercial, as JUCE)
- **Copyright**: (c) 2017-2021 Fabrice Bellard, (c) 2017-2021 Charlie Gordon

What runs a script cue's JavaScript (namespace draft §66): JUCE's `JavascriptEngine`,
one per running script, on the script's own thread, never the audio thread. Linked
through JUCE's `juce_javascript` module (`cmake/WfgThirdParty.cmake`). **Modified**: a
regular expression asks every 65,536 steps whether its script has been stopped
(`patches/JUCE-local/0005-javascript-regexp-interrupted.patch`, 2026-12-26). Full text:
in the header named above, where QuickJS's licence is reproduced, and in a download
`licences/QuickJS.txt`.

---

## Lua

- **Website**: https://www.lua.org, https://github.com/lua/lua
- **Version**: tag `v5.4.9`, commit `312b9efaa1061c2c4cad08554dbc1351c3270eef`
- **Licence**: MIT
- **Copyright**: (C) 1994-2026 Lua.org, PUC-Rio

What runs a script cue's Lua (namespace draft §66). A pinned submodule at
`ThirdParty/lua`, of which the core and the base, string, table, math, utf8 and
coroutine libraries are compiled into a static library, `wfg_lua`
(`cmake/WfgThirdParty.cmake`) - not its io, os, package or debug libraries, nor
its programs. Nothing of it is modified. Full text: the notice at the end of
`ThirdParty/lua/lua.h`.

---

## HarfBuzz

- **Website**: https://harfbuzz.github.io
- **Licence**: MIT (the "Old MIT" HarfBuzz licence)
- **Copyright**: (c) HarfBuzz authors and contributors

Bundled with JUCE and compiled into `juce_graphics`
(`juce_graphics_Harfbuzz.cpp`). It is in every Go.dot binary because
`juce_graphics` is, even though Phase 0 draws nothing. Full text in
`ThirdParty/JUCE/LICENSE.md`.

---

## SheenBidi

- **Website**: https://github.com/Tehreer/SheenBidi
- **Licence**: Apache-2.0
- **Copyright**: (c) Muhammad Tayyab Akram

Bundled with JUCE and compiled into `juce_graphics`
(`juce_graphics_Sheenbidi.c`), on the same terms as HarfBuzz above. Apache-2.0
is compatible with GPL-3.0. Full text in `ThirdParty/JUCE/LICENSE.md`.

---

## juce_simpleweb

- **Website**: https://github.com/benkuper/juce_simpleweb
  (Go.dot pins the fork https://github.com/pob31/juce_simpleweb)
- **Version**: commit `5cbd735fd710a1bccf1c063404fa7132fb57ff53`
- **Licence**: GPLv3
- **Copyright**: Ben Kuper

A JUCE module wrapping Simple-Web-Server, serving HTTP and WebSocket on a single
port. That is not a convenience: the OSCQuery specification requires both on the
same port, and it is the reason this dependency exists rather than
`juce::StreamingSocket`.

Go.dot compiles it with `SIMPLEWEB_SECURE_SUPPORTED=0` — plain HTTP and WS, no
TLS — and clears the module's declared OpenSSL link libraries outright. The
`deps.no-openssl` test asserts that on the shipped binary, so this paragraph is
checked rather than merely asserted. See `cmake/WfgThirdParty.cmake` section 2b.

The pinned fork is upstream master plus three changes: a build-time TLS-off
guard, a Windows fix, and a fix for a start callback that could not report an
ephemeral bound port. Full text: `ThirdParty/juce_simpleweb/LICENSE`.

---

## Simple-Web-Server

- **Website**: https://gitlab.com/eidheim/Simple-Web-Server
- **Version**: vendored inside `ThirdParty/juce_simpleweb/` (`webserver/`, `websocket/`,
  `common/`)
- **Licence**: MIT
- **Copyright**: Ole Christian Eidheim

The HTTP and WebSocket server implementation that juce_simpleweb wraps. Reaches
a Go.dot binary as compiled code — `SimpleWeb::Server<HTTP>` is what answers
every OSCQuery request.

**The vendored copy carries no licence header or notice file of its own.** The
attribution above is from the upstream project, which the code is otherwise
identifiable as (the `SimpleWeb` namespace, the `SIMPLE_WEB_SERVER_*_HPP`
include guards). That is a notice-obligation gap in the module rather than in
Go.dot, and it is recorded here rather than quietly papered over: the fork is
`pob31/juce_simpleweb`, so it is fixable at the source by adding upstream's
LICENSE file to the vendored directory.

`common/crypto.hpp` is part of this copy and calls OpenSSL's `SHA1()` directly.
It is unreachable in a Go.dot build — the WebSocket handshake goes through
`WSCrypto::calcSha1` instead (`websocket/server_ws.hpp:565`), which is the
self-contained implementation listed below — and `deps.no-openssl` is what keeps
that true rather than assumed.

---

## asio (standalone)

- **Website**: https://think-async.com/Asio/
- **Version**: commit `6caa38aa03246140d745f36207892713895d245e`, as
  `ThirdParty/juce_simpleweb/asio` (the fork `benkuper/asio`)
- **Licence**: Boost Software License 1.0
- **Copyright**: Christopher M. Kohlhoff

The networking layer under Simple-Web-Server, used **standalone** — without
Boost. This is the one nested submodule Go.dot deliberately populates: it is
required to compile juce_simpleweb at all, its URL is HTTPS (unlike Tracktion
Engine's vendored JUCE), and `scripts/check-pins.py` check (f) asserts it is
present.

The licence is stated in the banner of every header — e.g.
`ThirdParty/juce_simpleweb/asio/basic_socket.hpp:1-9` — which points at an
accompanying `LICENSE_1_0.txt`. **That file is not in this checkout**: the fork
vendors asio's headers without its repository root. The canonical text is at
https://www.boost.org/LICENSE_1_0.txt and the banners themselves satisfy BSL-1.0
clause 1, which requires the notice to travel with the source.

---

## SHA-1 implementation (in juce_simpleweb's WSCrypto)

- **Licence**: BSD 3-Clause
- **Copyright**: Micael Hildenborg

`ThirdParty/juce_simpleweb/common/WSCrypto.h` and `.cpp`, whose notice is
reproduced in full at the top of the header.

The WebSocket handshake hashes the client key with SHA-1, because RFC 6455
requires exactly that: it is a protocol constant, not a security choice, and no
part of Go.dot uses SHA-1 for anything else. This is the implementation the
handshake actually calls (`WSCrypto::calcSha1`), which is how the build manages
to need no OpenSSL.

---

## spatcore

- **Website**: https://github.com/pob31/spatcore
- **Version**: commit `46afe81e6ca9c8a1efbedf94e3c079b4876d9f92` (main, after PR #45)
- **Licence**: GPLv3
- **Copyright**: Pierre-Olivier Boulant

The author's shared control-plane and real-time support code, also used by
WFS-DIY, XOA and Tight-WFS. Consumed at **source level** — there is no
`add_subdirectory`, because spatcore's own CMake targets call
`juce_add_modules()` and would compile JUCE a second time in this build tree.

What is compiled here: `io/DeviceHost.h`, `io/TestSignalGenerator.h`,
`rt/RtThreadPriority.h`, `ui/patch/PatchMatrixComponent.{h,cpp}` with
`PatchMatrixConfig.h`, `ui/TypedValue.h` (how a typed value is read, in the
foot's number boxes), `rt/AudioWorkgroupCoordinator.h`, the dynamics of
`effects/modules/DynamicsModule.h` with the filters and followers it includes,
the MCP server under `control/mcp/`, the touch panels under `controllers/touch/`
and, on Linux, its GNOME Shell extension. Go.dot's OSC codec is its own because
spatcore's drops bundle time tags and cannot write `T`/`F`. Full text:
`ThirdParty/spatcore/LICENSE`.

---

## sokol_gfx

- **Website**: https://github.com/floooh/sokol
- **Version**: commit `401f21f8b7039258c35fef75c11d9a8a0e616771` (master, 2026-10-06)
- **Licence**: zlib
- **Copyright**: Andre Weissflog

The graphics layer of the video renderer (namespace draft §44, XZ): one API over
Direct3D 11 on Windows, Metal on macOS and OpenGL on Linux, through which
`wfg video-render` draws every canvas once a frame. Only `sokol_gfx.h` is
compiled, once, in `src/wfg/engine/video/render/SokolGfx.cpp`. Full text:
`ThirdParty/sokol/LICENSE`.

The renderer's shaders are written once (`src/wfg/engine/video/render/shaders/video.glsl`)
and translated for the three systems by **sokol-shdc** (sokol-tools, MIT,
Andre Weissflog), fetched at a pinned commit by `scripts/generate-shaders.py`
only when a shader changes. The tool is not shipped; what it writes,
`video.glsl.h`, is Go.dot's own shaders in three languages.

---

## Spout (SpoutDX)

- **Website**: https://github.com/leadedge/Spout2
- **Version**: commit `c2bcc12147711d12ace7d5f08e869d774d840f8a` (master)
- **Licence**: BSD 2-Clause
- **Copyright**: Lynn Jarvis

Windows only: an output sent to other programs on the machine (namespace draft
§44, YA). **Vendored, not a submodule**: the eight source files SpoutDX is built
from (`SpoutDX`, and from `SpoutGL` `SpoutCommon`, `SpoutCopy`, `SpoutDirectX`,
`SpoutFrameCount`, `SpoutSenderNames`, `SpoutSharedMemory`, `SpoutUtils`) are
copied unchanged into `ThirdParty/spout`, because the repository they come from
is 655 MB of binaries and examples every CI job would clone. Fetched from the
commit above by `scripts/fetch-spout.py`, which says so if a file differs. Full
text: `ThirdParty/spout/LICENSE`.

---

## Syphon

- **Website**: https://github.com/Syphon/Syphon-Framework
- **Version**: commit `f4761677a45b8034a3c2069ec0f3d2553da81fba` (main, 2026-09-21)
- **Licence**: BSD 3-Clause style (the Syphon Framework License)
- **Copyright**: bangnoise (Tom Butterworth) & vade (Anton Marini)

macOS only: an output sent to other programs on the machine (namespace draft
§44, YA), and later a picture taken from one. A pinned submodule at
`ThirdParty/Syphon`, of which only the Metal server and client and what they
need are compiled - never the OpenGL half - into a static library of its own,
`wfg_syphon` (`cmake/WfgThirdParty.cmake`), as Objective-C with ARC and Syphon's
own prefix header. Full text: `ThirdParty/Syphon/License.txt`.

---

## hidapi

- **Website**: https://github.com/libusb/hidapi
- **Version**: tag `hidapi-0.15.0`, commit `d6b2a974608dec3b76fb1e36c189f22b9cf3650c`
- **Licence**: BSD 3-Clause style (hidapi offers three; Go.dot takes the BSD one, `LICENSE-bsd.txt`)
- **Copyright**: Alan Ott, Signal 11 Software, and the hidapi contributors

The SpaceMouse the engine reads itself (namespace draft 45, O.11). A pinned
submodule at `ThirdParty/hidapi`, of which only the one platform file is
compiled - `windows/hid.c` with its descriptor reconstruction, `mac/hid.c`, or
`linux/hid.c` (hidraw, over libudev) - into a static library of its own,
`wfg_hidapi` (`cmake/WfgThirdParty.cmake`). Full text:
`ThirdParty/hidapi/LICENSE-bsd.txt`.

---

## Mbed TLS

- **Website**: https://www.trustedfirmware.org/projects/mbed-tls/, https://github.com/Mbed-TLS/mbedtls
- **Version**: tag `mbedtls-3.6.7` (3.6.7 LTS), commit `068ff080b369adfac81509f9b57b2afabaf82dc5`
- **Licence**: Apache-2.0 OR GPL-2.0-or-later (Mbed TLS offers both; Go.dot takes Apache-2.0)
- **Copyright**: The Mbed TLS Contributors

TLS for the one place Go.dot speaks HTTPS: a radio-mic base station's own interface (namespace draft
§124). A pinned submodule at `ThirdParty/mbedtls`, of which the files of `library/` are compiled, with
its stock configuration, into a static library of Go.dot's own, `wfg_mbedtls`
(`cmake/WfgThirdParty.cmake`); its `framework` submodule is not fetched. Nothing of it is modified.
In Go.dot's binaries since 0.1.20, and missing from this file until 2026-12-24. Full text:
`ThirdParty/mbedtls/LICENSE`.

---

## Pure Data

- **Website**: https://puredata.info, https://github.com/pure-data/pure-data
- **Version**: tag `0.56-5`, commit `f009fd8d7b537e209e09898d487fdf1bf547da2b`
- **Licence**: BSD 3-Clause ("Standard Improved BSD License"); the expression objects
  (`expr`, `expr~`, `fexpr~`, copyright IRCAM) under the same, by their own headers
- **Copyright**: Miller Puckette and others

What runs a process cue's patch (namespace draft §51). A pinned submodule at
`ThirdParty/pure-data`, of which the sources libpd builds are compiled - no
`extra` externals, no audio or MIDI back end but libpd's dummy - into a static
library, `wfg_pd` (`cmake/WfgThirdParty.cmake`). **Modified at build time**: two
files are compiled from copies made at configure time - `s_loader.c`, whose loader
of compiled externals refuses, and `s_inter.c`, whose `quit` and `exit` messages
are refused - and the submodule itself is left as pinned. On MSVC its POSIX
threads come from Go.dot's own `src/wfg/engine/process/pthread-win32`. Full text:
`ThirdParty/pure-data/LICENSE.txt`.

The Pure Data application, which Go.dot can download on first use as a patch's
editor, is not in Go.dot's binaries. It is fetched as its author publishes it
for Windows and macOS - from a copy of the two archives, unchanged, kept with
Pure Data's licence as the release `pd-0.56-5` of Go.dot's repository, or from
https://msp.ucsd.edu/Software/ - and held to the archive's SHA-256 before it is
unpacked (namespace draft §187).

---

## libpd

- **Website**: https://github.com/libpd/libpd
- **Version**: tag `0.16.1`, commit `ba0dc63262901d658af8bbda5e619a60fa975e78`
- **Licence**: BSD 3-Clause ("Standard Improved BSD License")
- **Copyright**: Peter Brinkmann and the libpd team; its `LICENSE.txt` is Pure Data's text

Pure Data as a library: the wrapper (`libpd_wrapper/`) is compiled into `wfg_pd`
beside Pd, one instance per patch (`PDINSTANCE`, `PDTHREADS`). A pinned submodule
at `ThirdParty/libpd`; its own nested `pure-data` is left empty, and
`scripts/check-pins.py` (h) holds its gitlink equal to Go.dot's Pure Data pin.
Full text: `ThirdParty/libpd/LICENSE.txt`.

---

## NDI's headers

- **Website**: https://ndi.video/
- **Version**: the NDI 6.3 SDK's headers, as carried by DistroAV at commit
  `d34b4cc4c590426464bff4d59f88f68829010b4b` (`lib/ndi`)
- **Licence**: MIT, file by file, as each header says: *"The following MIT license applies to this file
  ONLY and not to the SDK as a whole."*
- **Copyright**: Vizrt NDI AB

Only the headers, in `ThirdParty/ndi`, so Go.dot can load NDI's library at run
time (namespace draft §44, N.2). **NDI's library is not shipped**: the user
installs NDI Tools or the NDI runtime, under NDI's own licence
(http://ndi.link/ndisdk_license), and Go.dot finds it where the installers put
it. NDI® is a registered trademark of Vizrt NDI AB.

---

## The DeckLink SDK's headers

- **Website**: https://www.blackmagicdesign.com/developer/products/capture-and-playback/sdk-and-software
- **Version**: Desktop Video SDK 16.0 (API `0x10000000`), its `Win/include`, `Mac/include` and
  `Linux/include` folders
- **Licence**: the grant at the head of every header - use, reproduce, distribute, sub-license and
  prepare derivative works, the notice kept in every copy - under the SDK's End User License
  Agreement, whose clause 0.1 lifts its clauses 1, 4.3, 4.4, 5, 7 and 8 for these three folders
- **Copyright**: Blackmagic Design

Only the headers, in `ThirdParty/decklink`, copied and checked by `scripts/vendor-decklink.py`
against `ThirdParty/decklink/MANIFEST.txt`, so Go.dot can reach a DeckLink card (namespace draft §71,
APA; PRD §6.3). On Windows the header and identifiers MIDL makes from `DeckLinkAPI.idl` are carried in
`win/generated`, each headed by the `.idl`'s notice; on macOS and Linux the SDK's
`DeckLinkAPIDispatch.cpp`, from the same folders, is compiled in. **The DeckLink library is not
shipped**: it comes with Blackmagic's Desktop Video, which the user installs, and is loaded when first
wanted. The SDK's examples and documentation are not carried. DeckLink® is a trademark of Blackmagic
Design Pty. Ltd.

---

## libajantv2 (AJA's NTV2 SDK)

- **Website**: https://github.com/aja-video/libajantv2
- **Version**: tag `ntv2_18_0_0` (NTV2 SDK 18.0.0), commit `4add45239a03960aa36de6fef326ee1b753e8ec9`
- **Licence**: MIT
- **Copyright**: (c) 2023 AJA Video Systems

What reaches an AJA card (namespace draft §72, AQB, AQC). A pinned submodule at
`ThirdParty/libajantv2`, built by its own CMake as a static library with its demos, tools, tests and
Linux driver off and third-party plugin loading off, so no mbedtls is fetched or linked
(`cmake/WfgThirdParty.cmake`). Nothing of it is modified. **AJA's driver is not shipped**: it is the
user's, from AJA's installer or kernel module. Full text: `ThirdParty/libajantv2/LICENSE`. AJA® is a
trademark of AJA Video Systems, Inc.

---

## The LV2 SDK: lilv, serd, sord, sratom, zix and the LV2 headers

Compiled in since 2026-09-26, when LV2 hosting was switched on
(`JUCE_PLUGINHOST_LV2=1` in `cmake/WfgThirdParty.cmake`). The copies are the ones
JUCE vendors under
`ThirdParty/JUCE/modules/juce_audio_processors_headless/format_types/LV2_SDK/`,
compiled into JUCE's own module (`juce_LV2SupportLibs.cpp`); no system package is
needed on any platform. The in-tree test plugin (`tests/fixtures/lv2/`) uses the
LV2 headers only.

All five are under the ISC licence:

- **lilv** — Copyright 2011-2021 David Robillard. Full text:
  `LV2_SDK/lilv/COPYING`.
- **serd** — Copyright 2011-2021 David Robillard. Full text: `LV2_SDK/serd/COPYING`.
- **sord** (with **zix**, in `sord/src/zix`) — Copyright 2011-2021 David Robillard.
  Full text: `LV2_SDK/sord/COPYING`.
- **sratom** — Copyright 2012-2021 David Robillard. Full text:
  `LV2_SDK/sratom/COPYING`.
- **LV2** (the specification's headers) — Copyright 2006-2012 Steve Harris, David
  Robillard; based on LADSPA, Copyright 2000-2002 Richard W.E. Furse and others.
  Full text: `LV2_SDK/lv2/COPYING`.

> Permission to use, copy, modify, and/or distribute this software for any
> purpose with or without fee is hereby granted, provided that the above
> copyright notice and this permission notice appear in all copies.
>
> THIS SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
> WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
> MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
> ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
> WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
> ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
> OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.

---

## Not present, and why it is worth saying

- **RubberBand** is *not* a dependency. Enabling it would mean a licence decision
  (PRD §3.25's "licence permitting") plus a fourth submodule that hard-`#error`s
  on a clean clone. Of the four `TRACKTION_ENABLE_TIMESTRETCH_*` flags only
  Signalsmith's is set (above); Elastique, RubberBand and SoundTouch's stay at 0,
  and Tracktion Engine degrades cleanly with them off.
- **libcurl**, **WebKitGTK** and the **LADSPA SDK** are kept out of the
  build by `JUCE_USE_CURL=0`, `JUCE_WEB_BROWSER=0` and `JUCE_PLUGINHOST_LADSPA=0`.
  **JACK** is offered on Linux since 2026-09-30 and is not in the download: JUCE
  looks for the machine's own `libjack` as it starts, and does without where there
  is none. Each is a package the Linux dependency list does
  not have to carry; `scripts/install-linux-deps.sh` records the pairing.
- **OpenSSL** is *not* a dependency, and keeping it that way took deliberate
  work. `juce_simpleweb` declares `libssl` and `libcrypto` as link libraries on
  all three platforms — and in two different spellings, bare on Linux and
  `lib`-prefixed elsewhere — even though Go.dot compiles it with TLS off and
  calls no TLS code. `cmake/WfgThirdParty.cmake` clears that property outright
  rather than filtering it by name, and the `deps.no-openssl` ctest inspects the
  built binary's actual dynamic dependencies on every platform. A Go.dot that
  linked OpenSSL would refuse to start on a machine without the runtime, in
  service of a feature it does not have.

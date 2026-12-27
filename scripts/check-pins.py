#!/usr/bin/env python3
# This file is part of Go.dot — https://github.com/pob31/go.dot
#
# Copyright (C) 2026 Pierre-Olivier Boulant
#
# Go.dot is free software: you can redistribute it and/or modify it under the
# terms of the GNU General Public License as published by the Free Software
# Foundation, either version 3 of the License, or (at your option) any later
# version. Go.dot is distributed in the hope that it will be useful, but
# WITHOUT ANY WARRANTY; without even the implied warranty of MERCHANTABILITY
# or FITNESS FOR A PARTICULAR PURPOSE. See the GNU General Public License
# (LICENSE, at the repository root) for more details.
#
# SPDX-License-Identifier: GPL-3.0-or-later
"""Submodule pin gate for Go.dot.

Produces: nothing. Exits 0 when the checkout is coherent, 1 with a message
         naming the offending SHAs or paths when it is not.
Usage:   python3 scripts/check-pins.py [--allow-skew]
         (also honours WFG_ALLOW_PIN_SKEW=1 in the environment)
Build requirements: python3 and `git` on PATH. Nothing else — no pip packages,
         because this is the first thing CI runs and the first thing
         scripts/bootstrap.sh runs, both before any toolchain exists.

WHY THIS EXISTS

Go.dot pins JUCE itself, at ThirdParty/JUCE, instead of taking the copy
Tracktion Engine vendors at its own modules/juce. That buys us an HTTPS URL
that works on a keyless CI runner (TE's .gitmodules uses
git@github.com:juce-framework/JUCE.git) and a build that never enters TE's root
CMakeLists. It costs us one obligation: OUR JUCE pin has to stay the SHA TE was
tested against, or we are running a combination nobody has ever built.

Nothing in git enforces that. This script does — as the first CI job, so a
skewed pair costs fifteen seconds instead of three platforms' worth of compile
minutes on a repo that is private, and therefore billed, until alpha.

THE CHECKS

 (a) every submodule is checked out at the SHA its gitlink names
 (b) TE's own modules/juce gitlink == our ThirdParty/JUCE gitlink
 (c) ThirdParty/tracktion_engine/modules/juce/ is EMPTY on disk
 (d) no CMake file of ours does add_subdirectory() of TE's ROOT
 (e) no workflow uses `submodules: recursive`
 (f) ThirdParty/juce_simpleweb/asio/ is POPULATED on disk
 (g) Go.dot's patches to Tracktion and to JUCE (patches/tracktion_engine/series,
     patches/JUCE/series) are on each tree, or fit it cleanly - so a pin moved
     without reworking them fails here, in seconds, rather than at every job's
     configure
 (h) libpd's own pure-data gitlink == our ThirdParty/pure-data gitlink: the Pd
     Go.dot compiles is the one this libpd was released with (namespace draft
     §51). libpd's nested pure-data stays EMPTY, as TE's JUCE does - Go.dot
     builds Pd from ThirdParty/pure-data and libpd's wrapper from ThirdParty/libpd
 (i) README.md and THIRD_PARTY_NOTICES.md name every pin's commit
 (j) each entry of THIRD_PARTY_NOTICES.md has its licence text in the list
     cmake/WfgInstall.cmake puts in a download, or a reason it needs none

(c) and (f) are the same question with opposite answers, and the pair is the
whole submodule policy in two lines. There are two nested submodules in this
tree. TE's vendored JUCE must stay EMPTY, because its URL is SSH and recursing
into it breaks every keyless clone. juce_simpleweb's asio must be POPULATED,
because the module does not compile without it and its URL is HTTPS. So the
rule is not "never recurse" but "recurse into exactly one path, by name" — which
is why (e) still forbids the blanket `submodules: recursive` while every job
runs a scoped `git submodule update --init --recursive ThirdParty/juce_simpleweb`.

(b) is the one with an escape hatch: --allow-skew (or WFG_ALLOW_PIN_SKEW=1)
downgrades it to a warning, for the deliberate case of moving JUCE ahead of TE.
The flag exists so that the person doing it has to say so out loud, in the
commit or in the CI invocation, rather than silently.
"""

import argparse
import os
import re
import subprocess
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[1]

JUCE = "ThirdParty/JUCE"
TE = "ThirdParty/tracktion_engine"
SIMPLEWEB = "ThirdParty/juce_simpleweb"
SPATCORE = "ThirdParty/spatcore"
HIDAPI = "ThirdParty/hidapi"
MBEDTLS = "ThirdParty/mbedtls"
LIBPD = "ThirdParty/libpd"
PUREDATA = "ThirdParty/pure-data"
LIBAJANTV2 = "ThirdParty/libajantv2"
SOKOL = "ThirdParty/sokol"
SYPHON = "ThirdParty/Syphon"
LUA = "ThirdParty/lua"
TE_VENDORED_JUCE = "ThirdParty/tracktion_engine/modules/juce"
SIMPLEWEB_ASIO = "ThirdParty/juce_simpleweb/asio"
# The series Go.dot patches each submodule with - the tree, the folder under
# patches/, and what check (g) calls it. JUCE has two (namespace draft §125, BFD).
PATCHED = ((TE, "tracktion_engine", "Tracktion"), (JUCE, "JUCE", "JUCE"),
           (JUCE, "JUCE-local", "JUCE (Go.dot's own changes)"))

# How to repair each submodule, which is NOT the same command for all of them:
# juce_simpleweb has a nested asio and needs a scoped --recursive, and the other
# three must never be given one. The wrong advice in a failure message is worse
# than none, because it is the advice that gets pasted.
FIX_HINT = {
    JUCE: "git submodule update --init " + JUCE,
    TE: "git submodule update --init " + TE,
    SPATCORE: "git submodule update --init " + SPATCORE,
    HIDAPI: "git submodule update --init " + HIDAPI,
    MBEDTLS: "git submodule update --init " + MBEDTLS
             + "   (NOT --recursive: its test framework is never built here)",
    LIBPD: "git submodule update --init " + LIBPD,
    PUREDATA: "git submodule update --init " + PUREDATA,
    LIBAJANTV2: "git submodule update --init " + LIBAJANTV2,
    SOKOL: "git submodule update --init " + SOKOL,
    SYPHON: "git submodule update --init " + SYPHON,
    LUA: "git submodule update --init " + LUA,
    SIMPLEWEB: "git submodule update --init --recursive " + SIMPLEWEB
               + "   (the --recursive is SCOPED to this path, and required: asio)",
}

# Directories we never scan for checks (d) and (e): vendor trees and build
# output. A match inside ThirdParty/ is TE's or JUCE's own CMake, which is
# exactly the code these checks exist to keep us OUT of.
PRUNE_DIRS = {".git", "build", "out", "ThirdParty", "__pycache__", ".ccache"}


def git(*args, cwd=REPO_ROOT):
    """Run git, never raising. Callers decide what a non-zero status means."""
    return subprocess.run(
        ["git", *args], cwd=str(cwd), capture_output=True, text=True
    )


def recorded_gitlink(path: str):
    """The SHA the superproject records for `path`, or None.

    HEAD first, then the index. The index fallback is not paranoia: on the very
    first commit of a repo the gitlinks are staged but not yet in HEAD, and this
    script has to be runnable at that moment — bootstrap.sh calls it.
    """
    # Mind the two output shapes, they differ by one field:
    #   git ls-tree  -> "160000 commit <sha>\t<path>"   (sha is field 2)
    #   git ls-files -> "160000 <sha> 0\t<path>"        (sha is field 1)
    for args, sha_field, where in (
        (("ls-tree", "HEAD", "--", path), 2, "HEAD"),
        (("ls-files", "-s", "--", path), 1, "the index"),
    ):
        r = git(*args)
        if r.returncode != 0 or not r.stdout.strip():
            continue
        fields = r.stdout.split()
        if fields[0] != "160000":
            return None, f"{path} is recorded in {where} as mode {fields[0]}, not a submodule"
        return fields[sha_field], None
    return None, f"{path} has no gitlink in HEAD or in the index"


def checked_out_head(path: str):
    """The SHA the submodule working tree is actually sitting on, or None."""
    # AN EMPTY FOLDER IS NOT A CHECKOUT (audit 2026-12-26, B181): asked there, git
    # answers for Go.dot's own tree, which read as the wrong commit.
    if not (REPO_ROOT / path / ".git").exists():
        return None

    r = git("rev-parse", "HEAD", cwd=REPO_ROOT / path)
    if r.returncode != 0:
        return None
    return r.stdout.strip()


def check_a(failures):
    """Every submodule is checked out at the SHA its gitlink names."""
    for path in (JUCE, TE, SIMPLEWEB, SPATCORE, HIDAPI, MBEDTLS, LIBPD, PUREDATA, LIBAJANTV2,
                 SOKOL, SYPHON, LUA):
        recorded, err = recorded_gitlink(path)
        if err:
            failures.append(err)
            continue
        actual = checked_out_head(path)
        if actual is None:
            failures.append(
                f"{path} is not checked out (gitlink says {recorded}).\n"
                f"    Fix: scripts/bootstrap.sh   (or: {FIX_HINT[path]})\n"
                f"    Do NOT add a BLANKET --recursive and do NOT add --depth 1 —\n"
                f"    see the README."
            )
            continue
        if actual != recorded:
            failures.append(
                f"{path} is at the wrong commit.\n"
                f"    gitlink says : {recorded}\n"
                f"    working tree : {actual}\n"
                f"    Fix: {FIX_HINT[path]}   (or commit the move deliberately)"
            )
        else:
            print(f"  ok  (a) {path} @ {recorded[:12]}")


def check_b(failures, allow_skew: bool):
    """TE's own modules/juce gitlink == our ThirdParty/JUCE gitlink.

    This is the whole reason we can take TE's "tested against" guarantee while
    pinning JUCE ourselves.
    """
    ours, err = recorded_gitlink(JUCE)
    if err:
        failures.append(err)
        return

    r = git("ls-tree", "HEAD", "modules/juce", cwd=REPO_ROOT / TE)
    if r.returncode != 0 or not r.stdout.strip():
        failures.append(
            f"could not read tracktion_engine's own modules/juce gitlink "
            f"({TE} not checked out?)"
        )
        return
    theirs = r.stdout.split()[2]     # "160000 commit <sha>\tmodules/juce"

    if ours == theirs:
        print(f"  ok  (b) TE's modules/juce gitlink matches our JUCE pin @ {ours[:12]}")
        return

    message = (
        "JUCE pin skew: our ThirdParty/JUCE is NOT the JUCE that this Tracktion\n"
        "    Engine was tested against.\n"
        f"    ThirdParty/JUCE (ours)                        : {ours}\n"
        f"    tracktion_engine's own modules/juce gitlink   : {theirs}\n"
        "    Fix: move ThirdParty/JUCE to TE's SHA and commit BOTH gitlinks in one\n"
        "    commit, so a bisect can never land on a skewed pair:\n"
        f"        git -C ThirdParty/JUCE fetch origin && git -C ThirdParty/JUCE checkout {theirs}\n"
        "        git add ThirdParty/JUCE ThirdParty/tracktion_engine\n"
        "    If the skew is deliberate (a JUCE bump ahead of TE), re-run with\n"
        "    --allow-skew, or set WFG_ALLOW_PIN_SKEW=1."
    )
    if allow_skew:
        print(f"  WARN (b) {message}")
    else:
        failures.append(message)


def check_c(failures):
    """TE's vendored JUCE directory is empty on disk."""
    d = REPO_ROOT / TE_VENDORED_JUCE
    entries = sorted(p.name for p in d.iterdir()) if d.is_dir() else []
    if entries:
        failures.append(
            f"{TE_VENDORED_JUCE}/ is populated ({len(entries)} entries, e.g. "
            f"{', '.join(entries[:3])}).\n"
            "    Something ran `git submodule update --recursive`, or a checkout with\n"
            "    submodules: recursive. This build never enters that directory, but a\n"
            "    second JUCE checkout on disk means the same command WILL fail on any\n"
            "    machine or runner without an SSH key for git@github.com.\n"
            f"    Fix: rm -rf {TE_VENDORED_JUCE}/*   then run scripts/bootstrap.sh,\n"
            "    which sets submodule.modules/juce.update=none so it stays empty."
        )
    else:
        print(f"  ok  (c) {TE_VENDORED_JUCE}/ is empty")


def check_f(failures):
    """juce_simpleweb's nested asio IS populated — the inverse of check (c).

    The one nested submodule this build actually needs. juce_simpleweb.h
    includes asio.hpp unconditionally, so an unpopulated asio/ is not a
    degraded build, it is a compile error some way into the module — and on a
    fresh clone the cause looks like a broken module rather than a missing
    checkout step.

    Its URL is HTTPS (benkuper/asio), which is exactly why recursing into THIS
    path is safe when recursing into TE's vendored JUCE is not.
    """
    d = REPO_ROOT / SIMPLEWEB_ASIO
    entries = sorted(p.name for p in d.iterdir()) if d.is_dir() else []
    if not entries:
        failures.append(
            f"{SIMPLEWEB_ASIO}/ is empty.\n"
            "    juce_simpleweb includes asio.hpp unconditionally and will not\n"
            "    compile without it. `submodules: true` and a plain\n"
            "    `git submodule update --init` do NOT populate it, because it is\n"
            "    nested one level down.\n"
            f"    Fix: {FIX_HINT[SIMPLEWEB]}"
        )
    else:
        print(f"  ok  (f) {SIMPLEWEB_ASIO}/ is populated ({len(entries)} entries)")


def check_h(failures):
    """libpd's own pure-data gitlink == our ThirdParty/pure-data gitlink.

    The (b) of Pure Data: libpd is released against one Pd, and Go.dot pins
    that Pd itself rather than recursing into libpd, whose nested submodules
    also hold an Android audio library nothing here builds.
    """
    ours, err = recorded_gitlink(PUREDATA)
    if err:
        failures.append(err)
        return

    r = git("ls-tree", "HEAD", "pure-data", cwd=REPO_ROOT / LIBPD)
    if r.returncode != 0 or not r.stdout.strip():
        failures.append(
            f"could not read libpd's own pure-data gitlink ({LIBPD} not checked out?)"
        )
        return
    theirs = r.stdout.split()[2]     # "160000 commit <sha>\tpure-data"

    if ours == theirs:
        print(f"  ok  (h) libpd's pure-data gitlink matches our Pure Data pin @ {ours[:12]}")
        return

    failures.append(
        "Pure Data pin skew: our ThirdParty/pure-data is NOT the Pd this libpd\n"
        "    was released with.\n"
        f"    ThirdParty/pure-data (ours)        : {ours}\n"
        f"    libpd's own pure-data gitlink      : {theirs}\n"
        "    Fix: move ThirdParty/pure-data to libpd's SHA and commit BOTH gitlinks\n"
        "    in one commit:\n"
        f"        git -C {PUREDATA} fetch origin && git -C {PUREDATA} checkout {theirs}\n"
        f"        git add {PUREDATA} {LIBPD}"
    )


def our_files(suffixes=None, names=None, under=None):
    """Walk the repo, pruning vendor and build trees."""
    root = REPO_ROOT if under is None else REPO_ROOT / under
    for dirpath, dirnames, filenames in os.walk(root):
        dirnames[:] = [d for d in dirnames if d not in PRUNE_DIRS]
        for f in filenames:
            if names and f in names:
                yield Path(dirpath) / f
            elif suffixes and any(f.endswith(s) for s in suffixes):
                yield Path(dirpath) / f


ADD_SUBDIR = re.compile(r"add_subdirectory\s*\(([^)]*)\)", re.IGNORECASE | re.DOTALL)


def check_d(failures):
    """No add_subdirectory() of tracktion_engine's ROOT anywhere in our CMake.

    TE's root CMakeLists does add_subdirectory(modules/juce) + enable_testing() +
    add_subdirectory(examples): a second JUCE over SSH, our test registry taken
    over, and DemoRunner / Benchmarks / TestRunner / EngineInPluginDemo added to
    `all`. Only .../tracktion_engine/modules is ever correct.
    """
    checked = 0
    for path in our_files(suffixes=(".cmake",), names={"CMakeLists.txt"}):
        checked += 1
        text = path.read_text(encoding="utf-8", errors="replace")
        for m in ADD_SUBDIR.finditer(text):
            args = m.group(1)
            if "tracktion_engine" in args and "tracktion_engine/modules" not in args:
                rel = path.relative_to(REPO_ROOT).as_posix()
                line = text[: m.start()].count("\n") + 1
                failures.append(
                    f"{rel}:{line} adds tracktion_engine's ROOT:\n"
                    f"        add_subdirectory({args.strip()})\n"
                    "    Only ThirdParty/tracktion_engine/modules may be added. TE's root\n"
                    "    pulls a second JUCE over SSH, calls enable_testing() in our tree,\n"
                    "    and adds its examples to `all`."
                )
    print(f"  ok  (d) {checked} CMake file(s) scanned, none adds TE's root")


def check_e(failures):
    """No workflow uses `submodules: recursive`."""
    wf = REPO_ROOT / ".github" / "workflows"
    if not wf.is_dir():
        print("  ok  (e) no .github/workflows/ yet")
        return
    hits = 0
    for path in sorted(wf.rglob("*.y*ml")):
        text = path.read_text(encoding="utf-8", errors="replace")
        for n, line in enumerate(text.splitlines(), start=1):
            # Strip YAML comments before matching. ci.yml carries a long comment
            # explaining why `submodules: recursive` is wrong here, and a gate
            # that trips on its own explanation is a gate people delete.
            if re.search(r"submodules\s*:\s*recursive", line.split("#", 1)[0]):
                hits += 1
                failures.append(
                    f"{path.relative_to(REPO_ROOT).as_posix()}:{n} uses "
                    "`submodules: recursive`.\n"
                    "    That is WFS-DIY's setting and it breaks THIS repo: recursion\n"
                    "    descends into tracktion_engine's modules/juce, whose URL is\n"
                    "    git@github.com:juce-framework/JUCE.git, and no runner has an SSH\n"
                    "    key for it. Use `submodules: true`."
                )
    if not hits:
        print("  ok  (e) no workflow uses submodules: recursive")


def check_g(failures):
    """Go.dot's patches to Tracktion and to JUCE are on each tree, or fit it cleanly.

    The build applies patches/<submodule>/series at every configure
    (cmake/WfgSubmodulePatches.cmake), so this asks the same two questions it
    does, in the same order, without changing anything: does the series reverse
    cleanly (it is on), or apply cleanly (a fresh checkout, which is what CI
    has at this point). A pin moved without the patches reworked against it
    fails here, before any toolchain exists.
    """
    owner = {}

    for tree, submodule, name in PATCHED:
        patch_dir = f"patches/{submodule}"
        series = REPO_ROOT / patch_dir / "series"
        if not series.is_file():
            failures.append(f"{patch_dir}/series is missing; the build cannot apply Go.dot's "
                            f"patches to {name} without it")
            continue
        names = [line.strip() for line in series.read_text(encoding="utf-8").splitlines()
                 if line.strip() and not line.strip().startswith("#")]
        patches = [REPO_ROOT / patch_dir / n for n in names]
        missing = [p.name for p in patches if not p.is_file()]
        if missing:
            failures.append(f"{patch_dir}/series names {', '.join(missing)}, which is not there")
            continue
        if not patches:
            print(f"  ok  (g) no {name} patches in the series")
            continue

        #  AND EACH NAMED IN THE NOTICES that go with a download (audit
        #  2026-12-26, B174): one of Tracktion's never was.
        notices = (REPO_ROOT / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")
        for patch in patches:
            if patch.name not in notices:
                failures.append(f"THIRD_PARTY_NOTICES.md does not name {patch_dir}/{patch.name}")

        #  ONE FILE, ONE PATCH, across every series on a tree: refresh splits the
        #  tree's diff back by file, and two series on one file could not be told apart.
        clashed = False
        for patch in patches:
            for line in patch.read_bytes().split(b"\n"):
                if line.startswith(b"diff --git a/"):
                    path = line[len(b"diff --git a/"):].split(b" b/", 1)[0].decode("utf-8")
                    key = (tree, path)
                    if key in owner and owner[key] != patch.name:
                        failures.append(f"{tree}/{path} is changed by both {owner[key]} and {patch.name};"
                                        " a file belongs to one patch of one series")
                        clashed = True
                    owner[key] = patch.name
        if clashed:
            continue
        reversed_args = [str(p) for p in reversed(patches)]
        if git("apply", "--check", "--reverse", *reversed_args, cwd=REPO_ROOT / tree).returncode == 0:
            print(f"  ok  (g) {name} carries the {len(patches)} patch(es) of the series")
            continue
        fits = git("apply", "--check", *[str(p) for p in patches], cwd=REPO_ROOT / tree)
        if fits.returncode == 0:
            print(f"  ok  (g) the {len(patches)} {name} patch(es) fit the pin cleanly")
            continue
        why = fits.stderr.strip().replace("\n", "\n        ")
        failures.append(
            f"Go.dot's {name} patches ({patch_dir}/series) neither are on {tree} nor\n"
            f"    apply to it cleanly:\n        {why}\n"
            "    If the pin has just moved, rework them against it:\n"
            f"        python3 scripts/patches.py {submodule} apply --3way   (resolve), then refresh\n"
            f"    If the tree carries other changes: git -C {tree} status"
        )


def check_i(failures):
    """Every pin is the one README.md and THIRD_PARTY_NOTICES.md say it is.

    Both files name each submodule's commit - the README for whoever builds,
    the notices for whoever is handed a binary, where the commit IS the
    corresponding source the licences ask to be named. They were kept by
    hand and read by nothing: on 2026-12-24 the notices named a JUCE two
    major versions old, a Tracktion Engine and a spatcore long moved on from,
    and a patch that no longer existed, and the README a spatcore three pull
    requests behind (audit 2026-12-24, A70, A79). A pin moved without both
    files is now a red check.
    """
    r = git("ls-files", "-s")
    pins = [line.split() for line in r.stdout.splitlines() if line.startswith("160000 ")]
    documents = {name: (REPO_ROOT / name).read_text(encoding="utf-8")
                 for name in ("README.md", "THIRD_PARTY_NOTICES.md")}
    missing = []

    for fields in pins:
        sha, path = fields[1], fields[3]
        for name, text in documents.items():
            if sha not in text:
                missing.append(f"{path} is pinned at {sha}, which {name} does not name")

    if missing:
        failures.append(
            "a submodule's pin is not the commit the documents name.\n    "
            + "\n    ".join(missing)
            + "\n    Fix: write the pin's commit where each file names that dependency."
        )
    else:
        print(f"  ok  (i) README.md and THIRD_PARTY_NOTICES.md name all {len(pins)} pins")


#  WHAT EACH ENTRY OF THE NOTICES HAS IN A DOWNLOAD'S licences/ FOLDER, by the
#  names cmake/WfgInstall.cmake gives them; and the ones that need none, and why.
LICENCE_TEXTS = {
    "JUCE Framework": ["JUCE", "FLAC", "Ogg", "Vorbis", "zlib", "libpng", "libjpeg", "libwebp",
                       "LunaSVG", "PlutoVG", "VST3 SDK", "ASIO SDK"],
    "Tracktion Engine": ["Tracktion Engine"],
    "libsamplerate": ["libsamplerate"],
    "SoundTouch": ["SoundTouch"],
    "Signalsmith Stretch, and Signalsmith Linear": ["Signalsmith Stretch", "Signalsmith Linear"],
    "magic_enum, MPMCQueue, expected, crill and farbot": ["magic_enum", "MPMCQueue", "crill", "farbot"],
    "choc": ["choc"],
    "QuickJS (in JUCE's juce_javascript)": ["QuickJS"],
    "Lua": ["Lua"],
    "HarfBuzz": ["HarfBuzz"],
    "SheenBidi": ["SheenBidi"],
    "juce_simpleweb": ["juce_simpleweb"],
    "Simple-Web-Server": ["Simple-Web-Server"],
    "asio (standalone)": ["asio"],
    "SHA-1 implementation (in juce_simpleweb's WSCrypto)": ["SHA-1"],
    "spatcore": ["spatcore"],
    "sokol_gfx": ["sokol"],
    "Spout (SpoutDX)": ["Spout"],
    "Syphon": ["Syphon"],
    "hidapi": ["hidapi"],
    "Mbed TLS": ["Mbed TLS"],
    "Pure Data": ["Pure Data"],
    "libpd": ["libpd"],
    "libajantv2 (AJA's NTV2 SDK)": ["libajantv2"],
    "The LV2 SDK: lilv, serd, sord, sratom, zix and the LV2 headers": ["lilv", "serd", "sord", "sratom", "LV2"],
}
NO_LICENCE_TEXT = {
    "doctest": "in the test programs, which no download carries",
    "rpmalloc": "public domain",
    "NDI's headers": "each header's own notice; nothing of NDI's is in the program",
    "The DeckLink SDK's headers": "each header's own notice; nothing of Blackmagic's library is in the program",
    "Not present, and why it is worth saying": "no library",
}


def check_j(failures):
    """Each entry of the notices has its licence text in a download, or a reason.

    THIRD_PARTY_NOTICES.md says the texts are in the licences folder beside it,
    and SoundTouch's, QuickJS's and five others were not (audit
    2026-12-27, process-9): the list in cmake/WfgInstall.cmake was kept by hand
    and set against nothing.
    """
    notices = (REPO_ROOT / "THIRD_PARTY_NOTICES.md").read_text(encoding="utf-8")
    recipe = (REPO_ROOT / "cmake" / "WfgInstall.cmake").read_text(encoding="utf-8")
    headings = re.findall(r"^## (.+?)\s*$", notices, re.MULTILINE)
    folders = dict(re.findall(r'^set\((_wfg_\w+) "([^"]+)"\)', recipe, re.MULTILINE))
    installed = {}

    for name, path in re.findall(r'^        "([^"=]+)=([^"]+)"', recipe, re.MULTILINE):
        while "${" in path:
            before = path
            for folder, value in folders.items():
                path = path.replace("${" + folder + "}", value)
            if path == before:
                break
        installed[name] = path

    wrong = []

    for heading in headings:
        if heading not in LICENCE_TEXTS and heading not in NO_LICENCE_TEXT:
            wrong.append(f'"{heading}" is in the notices and check-pins.py does not know which text it has')

    for heading, names in LICENCE_TEXTS.items():
        if heading not in headings:
            wrong.append(f'"{heading}" is in check-pins.py and in no heading of the notices')
        wrong += [f'"{heading}" has no text "{name}" in cmake/WfgInstall.cmake' for name in names if name not in installed]

    known = {name for names in LICENCE_TEXTS.values() for name in names}
    wrong += [f'the text "{name}" answers to no entry of the notices' for name in installed if name not in known]

    #  A submodule not checked out is check (c)'s to say.
    for name, path in installed.items():
        root = REPO_ROOT.joinpath(*path.split("/")[:2])
        if root.is_dir() and any(root.iterdir()) and not (REPO_ROOT / path).is_file():
            wrong.append(f'the text "{name}" is not at {path}')

    if wrong:
        failures.append("the licence texts a download carries are not those the notices name.\n    " + "\n    ".join(wrong))
    else:
        print(f"  ok  (j) {len(headings)} entries of the notices, {len(installed)} licence texts in a download")


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument(
        "--allow-skew",
        action="store_true",
        help="downgrade check (b), the JUCE/TE pin-parity check, to a warning",
    )
    args = ap.parse_args()
    allow_skew = args.allow_skew or os.environ.get("WFG_ALLOW_PIN_SKEW") == "1"

    if git("rev-parse", "--git-dir").returncode != 0:
        sys.exit(f"error: {REPO_ROOT} is not a git checkout")

    print(f"check-pins: {REPO_ROOT}")
    failures: list[str] = []
    check_a(failures)
    check_b(failures, allow_skew)
    check_c(failures)
    check_d(failures)
    check_e(failures)
    check_f(failures)
    check_g(failures)
    check_h(failures)
    check_i(failures)
    check_j(failures)

    if failures:
        print("\ncheck-pins: FAILED\n")
        for i, f in enumerate(failures, start=1):
            print(f"  {i}. {f}\n")
        return 1

    print("\ncheck-pins: ok")
    return 0


if __name__ == "__main__":
    sys.exit(main())

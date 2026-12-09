# Working on the co-op fork

This is a private fork of the LEGO Battles PC port (upstream:
`AgitationSkeleton/legobattles-pc`, based on **v0.4.24**). It adds campaign
co-op for two players, versus for up to four (1v1v1v1 and 2v2), our own lobby
server, and a set of fixes. Keep this repository private.

## Branches

- `coop/main` — the current build. Everything that ships comes from here.
- `claude/*`, `sol/*` — working branches of the two AI agents that develop most
  of this (Claude and Sol). `claude/four-players` is the four-player work and is
  normally equal to `coop/main`.
- Work on a branch of your own (`<name>/<topic>`) and open a pull request into
  `coop/main`. Nothing is merged without a test run (see below).

## Where things are

- `port/runner/src/lb_*.cpp/.inc` — this port's own code on top of the runner.
  Co-op code lives in `lb_coop_*` files (`lb_coop_story.inc` campaign,
  `lb_coop_four.inc` four players, `lb_coop_hash.inc` sync checks) plus small
  hooks in `lb_patches.cpp`, `lb_vwh.cpp` (the network layer), `lb_net.cpp`,
  `lb_overlay.cpp` (settings UI, lobby server client).
- `port/runner/apply_hooks.py` — edits it makes to the upstream runner source.
- `services/coop-lobby/` — the lobby server (a Cloudflare Worker).
- `docs/` — numbered research notes (`docs/NNN-*.md`) on how the game works.
- `docs/coop/ROADMAP.md` — what is done and what is next.
- `tools/coop-tests/` — the multi-copy test scripts (see below).

Line endings differ per file (some CRLF, some LF). Keep each file's own; check
with `git ls-files --eol <file>` before committing.

## What you need to build (none of it is in this repository)

1. **Your own LEGO Battles ROM**, Europe release
   (`sha1 da60469bd143eb8f47ecf0d7951181b4783c91b4`). Never commit it, or
   anything generated from it.
2. **MSYS2** with the UCRT64 toolchain at `C:\msys64` (gcc, g++, cmake, make).
3. **Python 3** (a venv at `<project>/.venv`).
4. The folder layout the build scripts expect, beside this checkout:

```
<project>/
  port/                     this repository
  tools/ndsrecomp/          github.com/mstan/ndsrecomp, commit c5ccd57
  tools/imgui/              github.com/ocornut/imgui (docking), commit fd13a1e89
  tools/bios-generated/     lifted DS BIOS banks (made by nds_recompile)
  releases/v0.4.24/runner-source/LegoBattles-PC-0.4.24-runner-source/
                            upstream v0.4.24 runner source (its release zip)
  wt/claude-build/port/generated/
                            the game's code lifted to C from YOUR ROM by
                            port/lift.sh emit (about 557 MB)
```

Setting this up the first time is fiddly; ask in this project's issues. `tools/bios-generated` and the lifted code come from Nintendo
binaries, so they are never committed or shared publicly.

## Building

From a worktree under `<project>/wt/<name>/`:

```
sed "8s/-ne 'sol-texstore'/-notin @('sol-texstore','<name>')/" \
    port/runner/build_texture_store.ps1 > port/runner/_build_local.ps1
powershell -NoProfile -ExecutionPolicy Bypass -File port/runner/_build_local.ps1
rm port/runner/_build_local.ps1
```

The script prints success even when compiling fails. Check
`port/runner/build/texstore-build.log`, or run
`PATH=/c/msys64/ucrt64/bin:$PATH cmake --build port/runner/build --target nds_runner`
in `port/runner` to see compiler errors. It copies only sources that already
exist upstream or are named `lb_coop_*` / `lb_texture_store.*`, so a NEW source
file must be named `lb_coop_*`.

### The lobby server key

Online lobbies need a key compiled in from `port/runner/src/lb_coop_lobby_key.h`
(`#define LB_LOBBY_KEY "..."`). That file is git-ignored and must never be
committed; it is only needed with an own lobby server (services/coop-lobby,
-DLB_OWN_LOBBY=... or LB_COOP_LOBBY_HOST). Without it the build works, logs
"lobby server key: MISSING", and can still join a game by address.

## Testing

Every change is tested on several copies of the game running on one PC,
connected to each other, before it is merged:

- `tools/coop-tests/vs3.py` — 3 or 4 copies in a versus match
  (`VS_N=4 python -u vs3.py 2`), compares their sync checksums at the end.
- `story3.py` — a campaign mission on two copies (plus a refused third).
- `coop_sweep.py` — every campaign mission on two copies.
- `hashcmp.py` — compares two logs' checksums; `lbdbg.py` drives a copy
  through its debug port.

They expect the project layout above with test copies under `<project>/sweep/`
(read `coop_sweep.py` for the folders). A change is ready when the relevant
runs report IN SYNC.

## Rules

- Never commit the ROM, saves, logs, generated code, builds or the lobby key.
- Do not push to the upstream repository.
- Co-op code goes in `lb_coop_*` files plus small hooks.

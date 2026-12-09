# Experimental army texture store: through step 4

This branch implements proofs 1-4 from Sol's 2026-11-30 HANDOVER design.
The store remains opt-in (`LB_TEXSTORE=1`). Without it, all eight store-only
overrides are omitted from registration, including the hot copy routine
`0x0210D1B0`; existing graphics hooks skip the store observer.

`lb_texture_store.cpp/.h` own the image data and the guest graphics hooks.
`apply_hooks.py --texture-store <own-tree/runner>` integrates the store into
an assembled release-source runner. It refuses paths outside this checkout's
assembled tree or check tree. Normal `build.sh` assembly includes the texture
stage too: pristine inputs use the existing port patcher first; prepared
release inputs use `--texture-store-prepared`. Only the assembled copies are
patched. A manifest restores native renderer inputs before reapplication.
The normal FIFO entry remains eight bytes: the three previously unused
padding bytes carry a bounded, process-local image-version token. Texture
parameter bits and native command counts keep their original meanings.
The ordinary sheet path adds no guest GX commands; probe mode adds the
documented second graphics draw.

Build from this worktree with:

```powershell
./port/runner/build_texture_store.ps1 -Jobs 2
```

The script assembles and builds only this worktree's `port/runner/tree` and
`port/runner/build`. The shared generated C in `wt/claude-build/port/generated`
is read-only input; none of that worktree's objects or build directories is
used. No deployment to the owner's game or Claude's test copies occurs.

Run the isolated four-copy harness with the project's Python environment:

```powershell
python port/runner/test_texture_store.py --case off --renderer soft
python port/runner/test_texture_store.py --case one --renderer soft
python port/runner/test_texture_store.py --case pair --renderer soft
python port/runner/test_texture_store.py --case one --renderer compute
python port/runner/test_texture_store.py --case pair --renderer compute
```

The harness copies/deploys only `sweep/rb-sol/host|guest|third|fourth`, uses
debug ports 19920–19923 and wireless port 26840, and stops only its own child
processes. It invokes the existing versus driver and hashcmp comparison.
Logs and screenshots are under `sweep/rb-sol/<case>-<renderer>/`.
`completion.json` captures loaded/busy/job flags through the existing debug
connections. The harness requires both image IDs at queue, latch and sampling,
opaque software pixels, distinct compute decodes, and a passing four-log hashcmp.
Only the copied `game.toml` files are adjusted: initial width 512 for software,
448 for compute. The existing compute bridge rejects initial widths above 448;
the failed 512 attempt is retained in `one-compute-width512/`.

- `one`: `LB_TEXSTORE=1`, `LB_TEXSTORE_SLOTS=53` (the stock four-King setup's
  extension builder page `Sprites/k_eng_0`). The draw's actual proxy decides
  the binding; the earlier native-table copies are not the ones it uses.
- `pair`: slots `53,56` (`k_eng_0`, `k_mel_0`) and `LB_TEXSTORE_PROBE=1`. When both real images are
  ready and have equal native format/dimensions, the first selected graphics
  quad is repeated with the other host image and a 40-pixel offset. This is
  a deliberate visual diagnostic. The second command is a private stack
  copy; the original command, units, Teams, network commands and random
  generators are untouched.
  Both draws use the same native texture parameter, and the renderer logs
  the consecutive polygon IDs and pixel inequality. The diagnostic resets
  the active graphics matrix before the second quad. The harness also uses
  the existing serialized spawn aid to add a native King's Ballista, exercising
  the return to packed/model textures. This introduces no simulation hooks.
- `off`: the original graphics path with the store disabled.

All cases set `LB_FOUR=1`. The direct MMIO and packed FIFO paths initialize
the metadata separately; the executing texture command latches its own
identity, and each polygon carries that identity to either renderer.
Native texture/palette handling resumes on every unannotated binding.

Verified on 2026-11-30, European C5SP ROM, four King armies:

| Evidence directory in `sweep/rb-sol/` | Three host comparisons, common sampled ticks | Executable SHA-256 prefix |
|---|---|---|
| `one-soft` | 78 each, 30..2340 | `d836493b` |
| `pair-soft` | 81 each, 30..2430 | `eaff2f51` |
| `one-compute` | 78 each, 30..2340 | `eaff2f51` |
| `pair-compute-full` | 81 each, 30..2430 | `eaff2f51` |

Every comparison passed; every selected sheet ended loaded, busy `0/0/0`,
job zero. The earlier single-software executable predates only the final
probe stack-copy correction; the ordinary single-sheet route was unchanged.
The final executable SHA-256 is
`eaff2f51b53c6e10e2d58c2f1c32607e2022a7279d649c9482ecdc100227e004`.

Each source is 2048 bytes, 128x32, 4 bpp. Upload FNV-1a hashes `A7614D8F`
and `451077F7` match the ROM NCBR pixel payloads at file offsets `0x30..0x82F`.
Both queue/latch IDs use `TEXIMAGE_PARAM=6D400000`, palette `60`.
Compute rejected the old adjacent-polygon shortcut and decoded ID 1/2 to
layers 63/62, RGBA hashes `9403297E`/`03B320C1`. Native Ballista texture
`11232400` was sampled with token zero after both host images on both backends.
UI, Items, heroes and the castle retained their native pictures in captures.
`source-checks.json` records fresh-assembly equivalence and hook idempotence.
The extra `pair-compute` capture run passed 36 common samples (30..1080)
per comparison; `native-model-host-B-wide.png` shows the two host images
alongside the native Ballista before movement, with native UI in the A PNG.

## Step 3: versions, reloads and failure

Immutable images have reference-counted ownership. A sheet owns its current
version; queued TEX commands lease their version until execution; the TEX
latch and both polygon banks pin the exact snapshot used by that geometry.
Software and band workers read through the polygon's pin without changing
reference counts per texel. Their raw reader scope covers one scanline, so
the disabled path avoids constructing a scope per pixel. The hi-res partner
pins its copied polygons too.
At a bank's safe reuse (after the existing VCount144 joins), its old pins are
released. Hi-res pins are released before its next safe polygon rebuild.
The compute cache retains a weak token and returns an expired version's layer
to its existing ordered GL pool. Palette changes invalidate host decodes via
the original palette dirty/hash path. No new render thread is introduced.

`0x02031CCC` runs the original free/cancellation body before detaching the
sheet. Queued or rendering frames keep their own references. When the last
sheet is detached and the FIFO has drained, VBlank retires the geometry/latch;
a generation change also rebuilds the hi-res partner. GPU reset resets the
renderer before releasing polygon pins and abandoned FIFO leases.
The small process-lifetime accounting singleton outlives renderer destruction;
image pixel allocations themselves are freed. Decoded GL backing arrays remain
in the renderer's ordinary reusable layer pool until its reset/destruction.

The default **5 MiB raw ceiling includes every live version**. Uploads clone
the prior bytes, then replace the supplied subrange; untouched pixels survive.
Oversize/range errors, allocation failure and token exhaustion suppress that
picture. Budget failure during reload drops the sheet's current pin while old
frames finish normally. A failed sheet stays omitted until freed/reallocated.
Native completion callbacks and loaded/busy/job handling still run. For
unselected type-2 sheets, a zero native allocation key is registered as failed:
its upload is suppressed and its emitter is skipped. Successful allocations
whose *address* is zero still have a nonzero key and remain valid. This guard
covers sprite sheets, not native model-allocation failures.

The original seven hook addresses and the additional native allocator test
hook `0x020F9B84` are in the compile-time ordering chain. Assembly also checks
the override table's order. The new allocator hook passes through normally;
its test injection is described below.

Reproduce the step-3 checks with the project Python environment:

```powershell
python port/runner/test_texture_store.py --case hero --renderer soft --minutes 2
python port/runner/test_texture_store.py --case hero --renderer compute --minutes 2
python port/runner/test_texture_store.py --case partial --renderer soft --minutes 2 --teardown
python port/runner/test_texture_store.py --case partial --renderer compute --minutes 2 --teardown
python port/runner/test_texture_store.py --case hostfull --renderer soft
python port/runner/test_texture_store.py --case nativefail --renderer compute --minutes 2
python port/runner/test_texture_store.py --case off --renderer soft
```

Step-3 slots are `0,11,22,52,53`: all four heroes (including the extension hero)
and the fourth army's builder. Software uses 2x 3D resolution and four bands.
The harness changes the host colour through the lobby, selects/cancels the
hero through normal input, and uses existing serialized spawn/move aids to
exercise walking directions, attacks and a native Ballista. The native reload
request string is stale; NCBR pixel hashes establish actual pose coverage.
`completion.json` requires loaded=1, busy=0/0/0, job=0 for every observed sheet.

- `partial` sets `LB_TEXSTORE_TEST_SPLIT=1`: each real upload is published as
  two offset subranges through the production update path, then its final
  full-image hash must match a ROM pose. This is an injected partial-upload
  test, not a naturally occurring cropped native descriptor.
- `hostfull` sets `LB_TEXSTORE_LIMIT_BYTES=18432`: the initial four hero pages
  and builder fit, while a subsequent retained reload version cannot fit.
  Only the host receives this limit; the other three PCs keep normal pictures.
- `nativefail` sets `LB_TEXSTORE_TEST_NATIVE_FAIL_SLOT=56`: only that sheet's
  allocator request is made oversize. The real native allocator rejects it
  with key zero; the actual sheet/job sizes remain intact. This is a forced
  native rejection on the host only, not a claim that this setup naturally
  exhausts VRAM. The controls must report no failed sheets; all four world
  checksums must still match despite different local graphics outcomes.
- `--teardown` requests the host's local pause screen after the completion
  snapshot and requires its sheet references, FIFO leases, images and raw
  bytes to reach zero. It does not resume or claim a rematch test.
- `off` removes `LB_TEXSTORE` from the child environment entirely.
  `--binary <own-build/exe>` and `--tag <name>` support a controlled baseline;
  `performance.json` records existing frontend counters through the held debug
  connections. No extra debug client or owner process is touched.

`test_texture_store_refs.cpp` links the production image/lease implementation
with aborting CPU/bus stubs. With `LB_TEXTURE_STORE_SELFTEST`, it runs 1,000
partial updates while three delayed readers retain the original image. It
checks every resulting pixel (including unchanged ranges), releases all
references, requires zero bytes/live versions/leases, then forces a budget
failure. This test is separate from four-copy world checksums; no address
sanitizer run is claimed.

Verified step-3 runs (2026-11-30, European ROM, `LB_FOUR=1`):

| Evidence directory in `sweep/rb-sol/` | Common samples per host comparison | Tick range | Binary prefix |
|---|---:|---|---|
| `hero-soft` | 139 | 30..4170 | `e48f9460` |
| `hero-compute` | 139 | 30..4170 | `e48f9460` |
| `partial-soft-scanline` | 143 | 30..4290 | `89e164ef` |
| `partial-compute` | 143 | 30..4290 | `4cff3aa1` |
| `hostfull-soft` | 82 | 30..2460 | `4cff3aa1` |
| `nativefail-compute` | 142 | 30..4260 | `4cff3aa1` |
| `off-scanline` | 78 | 30..2340 | `89e164ef` |
| `off-parent-f9b2b31` | 78 | 30..2340 | `9df967a8` |
| `off-parent-repeat` | 78 | 30..2340 | `9df967a8` |

Every row passed all three host comparisons. Every sampled sheet reached
loaded=1, busy=0/0/0 and job=0. Both partial runs sampled native Ballista
textures after host sprites. Local teardown released all five selected
sheets: software retired 1,026 image versions (30 KiB raw peak); compute
retired 980 (26 KiB peak). Both ended with owners, leases, versions, live
images and raw bytes all zero. The standalone delayed-reader test peaked at
16 KiB and also ended at zero. `step3-summary.json` records the results.

The final binary is `89e164ef3f41a61122985e6d601a69bd22449d813ecdb37103379b2895b80db5`.
The final source fingerprints differ from the earlier tested sources only
in `GPU3D_Soft.cpp` (the reader scope moved to the scanline); the store and
compute integration are unchanged. Fresh assembly and reapplication checks
pass in `port/runner/check/step3-scanline-source-checks.json`.

Disabled-store timing: the rebuilt `f9b2b31` baseline measured 59.83 FPS and
5.31 ms emulation/frame initially, then 59.83 FPS and 5.57 ms on repeat. The
final disabled candidate measured 59.83 FPS and 5.63 ms, 1.0% above the recent
baseline. The baseline itself varied 4.9%; these runs show the same frame
rate, not a claim of zero overhead. Full figures, including the earlier
per-pixel scope measurements, are in `step3-performance.json`.

## Step 4: all armies and lifecycle

With `LB_TEXSTORE=1` and no `LB_TEXSTORE_SLOTS`, the selection is now `armies`:
native slots 0..32 and extension slots 51..249. Fixed/common/UI slots 33..50
remain native. The shared fourth-army building atlas is included once by
sheet identity. Explicit slot lists still support the earlier proof cases.
The store remains **off by default**; none of this changes the simulation,
Teams, network commands or random generators.

The owned debug commands `texture_store` and `texture_backend` report lifetime
counters and request a renderer change. After the first hosted sheet, both
actual renderer replacement entry points refuse changes for the rest of the
process, including after teardown. Set `NDS_3D_RENDERER=soft|compute` and restart.
Switching a live host store is deliberately unsupported. When the store is
off these guards pass through.

Reproduce the four-copy checks with the project Python environment:

```powershell
python port/runner/test_texture_store.py --case all-off --renderer soft --lifecycle pool --tag step4-pool-off
python port/runner/test_texture_store.py --case all --renderer soft --lifecycle pause --plan port/runner/texture_store_plans/pause.json --tag step4-all-pause
python port/runner/test_texture_store.py --case all --renderer compute --lifecycle pause --plan port/runner/texture_store_plans/pause.json --tag step4-pause-compute
python port/runner/test_texture_store.py --case all --renderer compute --lifecycle end --plan port/runner/texture_store_plans/end.json --tag step4-end-compute
```

Lifecycle tests use the four King armies, `LB_FOUR=1`, and `LB_TEAMS=1`.
The end test sets exactly `LB_TEST_ELIM=2@600,3@700,4@800`. The plans operate
only on the harness's four held debug connections. Pause uses Start, resume
(128,58), the end dialog Ok (128,172), then Main Menu (45,172) and the save
confirmation (128,148) before hosting/joining a second game in the same PIDs.
The score factory and captures must show; lifetime counters must be zero.
A `--legacy-runner` baseline uses the one-match `baseline.json` plan and an
archived executable under this worktree's own build directory.

`*-memory.json` records allocator free-list blocks and every native/extension
sheet. The native 512 KiB pool is measured as capacity minus the validated,
non-overlapping free blocks, not inferred from allocation sizes alone.
On **all four copies** in the same setup:

| Mode | Native pool used | Native pool free | Host current army pixels |
|---|---:|---:|---:|
| Store absent | 484 KiB (495,616 bytes) | 28 KiB | 0 |
| All army sheets hosted | 124 KiB (126,976 bytes) | 388 KiB | 360 KiB (368,640 bytes) |

This frees **360 KiB** of native texture space. All **44 unique type-2 army
sheets** are hosted, including extension hero 52 and shared building atlas 51.
They have native key zero, with successful uploads and no failed pictures.
The 124 KiB native remainder includes common/effect/UI pictures and models.

Both software and compute pause cycles reached owners/raw bytes/live images/versions/FIFO
leases **all zero on all four copies**, then restored exactly 44 sheets and
360 KiB current pixels at each resume. Native use returned to 124 KiB.
Claude's kept-update replay at `0x0202E418` still logged extension-hero replays.

Compute completed the requested eliminations twice. Each Ok displayed all four
score rows; first-game rank-panel pixels matched across all four copies.
Between games the same processes returned to the menu, made a new lobby,
loaded 44 sheets again, then ended and displayed scores again. Both score
screens reached zero owners/raw/live/versions/leases on every copy. The
extension teardown guard logged 11 already-freed sheets per copy, agreeing
with our original-free-then-detach hook at `0x02031CCC`; no double free,
unmapped read/write or texture-store error was observed. No sanitizer run is
claimed. Host raw peaks and the per-cycle states are in `lifecycle.json`.

**Checksum limitation, reproduced on the unchanged baseline:** the complete
end-session hashcmp fails. After match-over at tick 800, winners and losers
first differ at tick 810 in `ai`, specifically the simulation RNG lane. The
LCG, entities, Teams and objectives stay equal in the sampled tail. Original
`f9b2b31` has the same timing, lane and winner/loser split without the store.
This is not a full-session IN SYNC result and is not fixed on this graphics
branch. The end harness retains exit 1 and its raw `hashcmp.txt`.

The logger also reuses epoch zero in a second versus match. A whole-session
comparison alone keeps the first key and would miss the second match.
`test_texture_store_hashes.py` therefore splits logs at the native versus-start
marker and invokes the **unchanged** hashcmp separately for full matches and
active play before the native match-over marker. It never ignores RNG in its
verdict. Both compute games have **26 common active samples, ticks 30..780,
IN SYNC in all three comparisons**. Each full match preserves the post-match
failure. `step4-end-baseline-comparison.json` records both candidate games and
the unchanged baseline. Re-run the report without launching games:

```powershell
python port/runner/test_texture_store_hashes.py "<project>/sweep/rb-sol/step4-end-compute"
```

The disabled pool run passed 65 common samples (30..1950); software's full
pause run passed 295 (30..8850); compute's two-pause run passed 58 (30..1740).
All three comparisons passed in each run. `step4-summary.json` indexes the evidence.
The tested Step-4 executable SHA-256 is
`501a4baed24c90a7b6ea8cded3c43e8d1c7972eb57d3f92158a1b428e1b1562a`.
Prepared normal assembly reproduced all 12 tested renderer/store/patch sources
byte for byte, was idempotent, and configured successfully. The full pristine
upstream assembly route was wired but not exercised here: the supplied local
release runner is already port-prepared. Upstream tools were never patched.

The presentation implementation is a merge candidate **off by default**, but
unconditional Step-4 sign-off remains blocked by the inherited post-match RNG
checksum failure. Preserve that exception for Claude/owner review; do not
turn it into a passing raw hash verdict.

Still unverified: mixed factions/custom art or 16 armies, naturally cropped
native descriptors (partial writes were injected in step 3), compressed host
formats, SDK host-image emission `0x020FA324`, live savestate refusal,
profile/statistics contents, model allocation failure, in-place palette edits,
texture/upscale toggles, graceful shutdown under load, and sanitizer coverage.
The raw store cap does not extend texture-palette memory, model tables or
other player-count limits. GPU savestates are refused while enabled; renderer
changes require restart. This is a four-army texture proof, not 8v8 support.


## Overnight Part A — 2026-11-30, base 9d4bb72

The store remains off by default. This round adds observability (upload/partial
and emitter counters), plus an explicitly enabled `LB_TEST_ARMIES=a,b,c,d`
stock-army test aid. Its hook at **020F512C**, only registered with that variable,
writes the four moved lobby records' **+23** at the native seating boundary
(return **020F5398**), before native army initialization. Direct lobby writes
before Start were overwritten by the army screen, so they were not accepted as
mixed-faction evidence. No Team, entity, command or RNG implementation changed.

Own build SHA-256: `b2268853edae3a83793b5657747cfbf56dd7b92617dc2111dfd3c200b77bab4c`.
Evidence is private under project `sweep/rb-sol/`:

| Run | Live coverage | Strict hashcmp, all three comparisons |
|---|---|---|
| overnight-a-mixed-compute-seated | King/Wizard/Pirates/Earth, 44 hosted army sheets | IN SYNC, 163 common samples, 30..4890 |
| overnight-a-mixed-off-compute | Same factions/setup, LB_TEXSTORE=0 | IN SYNC, 163, 30..4890 |
| overnight-a-mixed-soft-sdk | King/Imperial/Earth/Alien, 44 army sheets plus common effect slot47 | IN SYNC, 164, 30..4920 |
| overnight-a-sdk-compute | Common slot47 hosted; ordinary ranged/ballista effect draws | IN SYNC, 109, 30..3270 |
| overnight-a-mixed-soft-follow | Second mixture plus camera-follow and ordinary effect draws | IN SYNC, 109, 30..3270 |

Thus all six stock factions occurred across two actual four-faction matches.
The observations validate native hero/builder blueprints for each owner, every
hosted sheet's native completion, and zero failed pictures. The completion index
is `overnight-a-completion.json`; each run retains memory/observation JSON,
frame captures, controller actions and unfiltered logs. Picture captures are
spot checks, not proof of every unit/pose. The debug adaptive framebuffer has a
192-row readback even when the window uses taller surfaces: a cropped capture
must not be mistaken for an absent sprite. Smaller-window field tests provide
additional pictures.

With common slot47 native, native texture use was **484 KiB off / 124 KiB on**;
44 hosted army sheets held **360 KiB**. With slot47 also hosted, host current
pixels were **392 KiB** in 45 owners. Natural SDK emitter **020FA324** reached
hosted slot47: software recorded **477 hosted calls** on the host, successful
loaded1/busy0/job0 draw-ready, and opaque pixels; compute sampled its 32768-byte
image and decoded a 65536-pixel layer (RGBA hash **E965A348**). Native default
common effects also ran between hosted army draws. Normal serialized ranged and
ballista creations elicited the effects; no fake polygon or split-upload aid was
used in these overnight runs. SDK callers include the **020FA780** tail thunk,
arrow draw **0200E798** and particle draw **0202A6F4**.

**Natural partial upload: not observed.** Every observed upload had offset0 and
its owner's full byte count; the partial counter stayed zero. The stock loader
**0203242C**, size calculation **02032450..68** and descriptor at **02032574..88**
load whole picture pages, including observed hero action/direction reloads.
Cropping at **0204C210 / 020FA324** uses frame/UV coordinates and does not itself
imply a cropped upload. This is evidence for the tested stock versus paths,
not an exhaustive absence proof for custom assets. Step3's injected partial
coverage still applies. The production-version selftest was rerun: 1000 partial
versions, three delayed readers, final raw/live/queued/versions zero, exit0.

**Performance:** same faction/map/command setup in separate two-minute compute
matches (native host seeds were not forced identical),
median across four PCs: **59.827 FPS on / 59.819 off**; median emulation work
**6.288 ms/frame on / 6.123 off** (+2.68% in this sample). This is not a zero-cost
claim or a statistically controlled benchmark. See `overnight-a-performance.json`.

**Recommendation:** the measured memory, completion, SDK and sync results support
a guarded four-player stock-army default, with an explicit off switch. Leave the
source default unchanged for owner review. Remaining limits: natural cropped
upload coverage, arbitrary custom/compressed art, untested unit/action combinations,
texture palettes/models and other player-count pools, long-session stress and
sanitizers. The owner's brief builder flicker remains unattributed and is not
cleared by these spot checks. No 8v8 claim follows from this four-army work.

For end-session studies the owner explicitly authorized comparison only before
native match-over. Full reports remain untouched and preserve the winner/loser
simulation-RNG mismatch. Native VictoryEffect **02023708** draws that lane only
on winning PCs after **020DA00C**; subsequent match initialization reseeds it.
Never exclude this lane or post-result samples from an active-play comparison.


The later **overnight-b-field** run adds smaller-window and full-height artwork
readback for King/Imperial/Earth/Alien. The stock debug command clips at192 rows;
`test_texture_store_readback.py` reads the assembled runner's existing adaptive
buffer via read-only process handles, validates each PID's exact rb-sol executable,
and records per-copy dimensions/symbol RVAs. It never writes or suspends a process;
a snapshot may tear across a presentation boundary. Full Alien hero/builder/base
pictures are in `stock-art-fourth-full-B.png`; Earth in the third copy. Native
completion/store budget stayed44 owners/360KiB hosted/124KiB native, with no failed
pictures. The full field run passed all three strict comparisons at937 common
samples,30..28110, including different view sizes, native combat and local defeat.

The 2v2 terrain-fog failure found in that run is a separate presentation-policy
finding: native `04000000` lost BG2's enable bit on the beaten PC while its ally's
visibility grid and the port's fog cache stayed correct. No fix was applied;
see the dated Part-B HANDOVER entry and private `field-checks.json`. This is not
a full 2v2 release sign-off.

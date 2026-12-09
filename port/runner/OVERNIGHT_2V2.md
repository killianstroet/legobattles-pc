# Overnight 2v2 validation — 2026-11-30

Base `claude/four-players` **9d4bb72**; own `sol/texture-store` / `wt/sol-texstore`.
No Claude game-logic changes, pushes or merges. Runtime executable SHA-256
`b2268853edae3a83793b5657747cfbf56dd7b92617dc2111dfd3c200b77bab4c`.
All games used only `sweep/rb-sol`, debug19920..19923, wireless26840,
`LB_FOUR=1`, store on. Per-run actions, screenshots, observations, save backups
and unfiltered logs are private under those run directories, not committed.

## Saved wins and same-session pairing — PASS

Evidence: `sweep/rb-sol/overnight-b-save-ui/`; the earlier
`overnight-b-save-rematch/` also proves the first saved win but its menu driver
advanced while a dialog remained. It is not a successful rematch run.

- Host `LB_TEAMS=1`; joiners explicitly `LB_TEAMS=0`. Every PC uses exactly
  `LB_TEST_ELIM=2@600,3@700,4@800`. First winner mask3, second mask5.
- Before launch the four original own saves were backed up under
  `backups/20261130-overnight-initial/`; each run also stores `saves-before/`.
- RAM counters **02156D44+20/+22** began0/0 on every PC. After the first match
  they were **[1,1,0,0]** by player for both counters, including P2 beaten first.
  `saves-first-saved/` contains those same persisted values. After match2:
  **[2,1,1,0]**, again matching `saves-second-saved/` on every copy.
- Native serializer **020A84A4..84B2 /020A84BE..84CC** writes the counters.
  This save's91 mission bits plus220 profile bits occupy39 **whole bytes**;
  stats are a separate stream. Counters are big-endian u16 at save+**62/64**.
  The initial decoder forgot that byte padding; its unaligned observations
  are retained, and `aligned-save-counter-check.json` supplies the correction.
  New observations decode the aligned fields directly. No save bytes were
  patched to create these wins.
- The same four processes returned to the menu and hosted/joined again. The
  existing host Teams combo was clicked to pairing2 through its SDL input API.
  Read-only symbol probes show host choice2 and received2 on all joiners;
  every copy logged `teams for this match: pairing 2`. Native allies changed
  from0<->1 /2<->3 to0<->2 /1<->3 at Team+50/+54, pool**0215540C**.
- Every copy showed four score rows. First game's row order was P1,P2,P4,P3,
  except local winning P2 first: P2,P1,P4,P3. Second: P1,P3,P4,P2, except local
  winning P3 first: P3,P1,P4,P2. Unique rank bytes at **0215720C+A4*p** agree.
  Native factories **020C5618 /020A6FE8**, `four_finalize_ranks`, implement the
  local-winner presentation ordering. P2's first win and P3's second win both
  have the mountain win art and Victory title; the new losers show Defeated.
- A score factory can exist underneath the connection-ended modal. In these
  tests the first Ok did not expose the score; a second at **128,172** did.
  This is recorded in `score1-fresh*`, `ok-second-tap*`, `score2-confirmed*`.
  Do not treat a factory log or zero texture owners as proof the modal closed.
  Exact reason for the extra Ok is **unverified**; no game fix is asserted.

Useful LF log lines: host504/1092/1199 (pairing1, mask3, final ranks),
1504/2042/2148 (pairing2, mask5, final ranks); guest946 (P2 first elimination),
1121 (P2 local winning rows),1355/1401 (received/frozen pairing2),2026 (losing
rows after pairing change). `overnight-b-log-index.json` indexes all copies.
Line numbers count LF bytes; lone CR progress output must not add fake lines.

## Allied targeting and beaten-player control — PASS in the tested case

Evidence: `sweep/rb-sol/overnight-b-field/`, `field-checks.json`.
King/Imperial/Earth/Alien were chosen with the recorded stock-army seating aid;
pairing1. Native serialized spawns put P1 King ranged BP4 at16,13 and P2
Imperial ranged BP64 at20,13. At before/after samples1146 ticks apart they
retained HP**300/200** and unchanged idle orders. Enemy Earth ranged BP84 at
18,13 then caused P2's HP to fall to**135** and was killed. All copies agree.
This tests automatic targeting, not every unit/spell/manual-friendly-fire case.

Native UI selected P2's builder and a ground click moved it while alive:
EC/F0 **5013504/3276800 ->5290918/3337765**, current-command changed. After
`LB_TEST_ELIM=2@9000`, the same native selection/click attempt left EC/F0/F4/F8
unchanged. The local guest object was **022E1D20**; other PCs' heaps differ,
so same-address reads on them are not used as that entity. Selection count1
can remain cached; that is not command acceptance. Native control gate
**020875F0..7630** still refuses decided Teams. No direct Team/entity writes
were used to issue orders; no defeated-player move aid bypass was used.

## Beaten-player fog — PARTIAL FAILURE

P2 result1, mutual ally P1 result0, reveal-rule flags all0. Native visibility
holder **[021569E4]**, explored+10/visible+14, has **897 explored/894 visible of
4096** on both allied PCs, identical bit-for-bit; opponents differ. The minimap
keeps the two allied corners and enemy entities remain hidden. The observer
predicate **020A223C** and mirrored widened wall check therefore do not by
themselves prove the whole field is masked.

**FAILED:** panning the beaten PC to the unexplored Earth camp exposes terrain.
Living Earth PC and beaten P2 have identical native camera bytes **0473/008F**,
but field DISPCNT **04000000** is **00012B08** on P2 versus **00012F08** on the
living PC: missing **BG2-enable bit0400**. The native BG2 map at **06000000**
still contains cloud tiles; the port's `g_fx_reveal=0` and cached fog states
match the live grids (Earth camp unseen0 on P2, seen2 on Earth). Thus this is
not a full-reveal grid or an inferred-reveal-cache explanation. Captures:
`beaten-enemy-view*`, `beaten-enemy-cancelled*`, `observer*-full-B.png`;
`fog-registers-{guest,third}-rpc.json`, `native-fog-tiles-rpc.json` and
`observer-cache-readback.json` preserve the values. The latter is a read-only
symbol probe of the exact owned executable; it never writes or suspends a PC.

**Traced native clear site:** local-defeat handler **02075970**, continuing
online branch **02075A10..20**, compares the defeated Team's player ID with
local result-record ID **[021571A4+14]** at **02075A34..40**. Local branch
**02075AA8..AC0** posts notification14, then **02075AC4..AE4** reads DISPCNT,
**02075ADC** clears plane bit4 in the shifted five-plane mask, and
**02075AE4** stores it: exactly register bit0400. This clear does not consult
allies or the new observer predicate. Disassembly evidence is private
`wt/sol-texstore/port/runner/check/overnight-fog-clear.txt`.

A separate Gold Rush control confirms the timing without input attempts:
`natural-loss-display-before-rpc.json` has12F08 on all four; after P2's tick600
elimination, only P2 is12B08. The other three remain12F08. No gameplay order
had yet been issued. Thus the failure does not require a stale selection,
build placement, manual reveal option or the camera test.

**Smallest proposed fix, UNVERIFIED, NOT APPLIED:** a resumable **post-hook at
02075970**: retain the pre-call BG2-enable bit, run the original body unchanged,
then restore that bit if the existing `coop_four_limited_observer()` condition
holds (local result1, living mutual ally). Preserve other DISPCNT bits and
normal pause/menu/reveal behaviour. This replaces the native full-observer
presentation step for this one case, without changing defeat/results, orders,
alliances or grids. Correct cloud tiles already exist; the missing enable bit
is the first thing to test. A post-wrapper also avoids relying on an in-body
instruction patch being honoured by a lifted override. Test pause/resume and
match-over after implementing it. No fix or live fix validation is claimed;
no Claude source was changed.

## GateH/GateV — NOT TESTABLE with the current setup

No live passage claim. The available faction-only spawn aid refused127/128:
guest.log2213/2237, `no loaded army has that blueprint`. They are absent from
the loaded26-slot stock rosters. Wall120 commands and native builder-list
attempts did not create a Gate. A prepared Gate scenario or a general native
unit-creation aid is needed; the existing faction command is not that aid.
Prior static evidence (batch32): Gate vtable**0214967C**, mask4, ground units
mask1, path query**02082BF0 ->0207EACC**, no ally-owner blocker on that route.
That remains a static prediction, not a live PASS.

## Checksum boundary

`overnight-b-save-ui`: both matches independently IN SYNC in all three active
comparisons,26 common samples30..780 each, before match-over800. Raw full
reports retain the native winner/loser fireworks simulation-RNG failure at810.
`overnight-b-field`: all three full comparisons IN SYNC at937 common samples,
30..28110; no match-over or exclusion. This includes combat, different viewport
sizes and the local terrain-fog failure. Entities/Teams/objectives/RNG were
never ignored in an active-play verdict.


## Gold Rush partner award — PASS at the shared test target

Evidence: `sweep/rb-sol/overnight-b-gold/`. Gold Rush was selected through the
native rules menu (top middle icon; captured text Collect10000 LEGO Bricks).
Existing host setting/test aid **LB_GOLD_TARGET=1000** was sent to joiners in
the normal rule page; joiners' local setting was0. All four applied1000. Native
menu text remains10000; this test does not claim a full stock10000 economy run.
Host/clients used pairing1; P2 was eliminated at600 before the collection win.

Only P1's hero was ordered to the four stock map pickups at32,21 /21,31 /
42,31 /32,43, through normal serialized move commands. Live banks on all PCs
were P1 **500 ->655 ->805 ->960**, others **500 ->505 ->510**; the setup also
adds its existing5-brick periodic income. The fourth150-brick pickup triggered
the win; the last partner/opponent samples were510, below1000. Exact final live bank was
not sampled before Team teardown; do not mistake a freed Team read for it.

Native check **02075BBC..75C04** compares individual Team+90 with the target at
**02075C0C**; the award reaches the existing **02075D40** pre-hook. Host log
**2613..14** and guest**2325..26** record player1 single-winner, partner2 wins,
mask3. Final rows: P1,P2,P4,P3; local P2 P2,P1,P4,P3 (host2711, guest2726).
Both winning PCs show Victory/mountain art and saved win counters1/1, losers
Defeated and0/0. `gold-score-confirmed*` and `gold-score-observation.json` verify
four rows/ranks and the persistent counter values. No direct brick/Team writes
or explicit-winner command was used to create the Gold Rush victory.

All three active comparisons IN SYNC: **148 common samples30..4440**, cut at
the actual native match-over marker. Full reports preserve the fireworks RNG
split from4470. Every store snapshot/completion had no failed picture. All own
games were stopped after evidence collection; no owner process was touched.

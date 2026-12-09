# LEGO Battles campaign co-op roadmap

**Goal.** Two players on Windows can start, play and finish the existing story
missions together through a private lobby, using the community PC port.

**Prototype assumption.** Both players give orders to the same campaign faction
from their own PCs. That lets us test co-op while keeping the mission's existing
faction and objective ownership.

**Campaign progress (owner's decision, 2026-11-19): both players get the win.**
A co-op victory is recorded in each player's own save, so one playthrough
advances both campaigns. Each save records only the mission's own completion
and rewards, never anything copied from the other player's save. Open: whether
the host may pick a mission the guest hasn't unlocked (simplest: yes, the win
counts for both); and loss/retry rollback must behave identically on both PCs.

**Scope (permission terms).** Non-commercial, private. Development stays in a
local repository with no public remote. Builds are shared only with people we
know personally. Each client loads its own ROM locally. No LEGO branding beyond
naming the game. WB's formal licensing agreement is still pending.

**Starting point.** `v0.4.24` and the European `C5SP` ROM, already verified
against the project's build hash. The port uses deterministic lockstep, and
upstream tested two-player battles under load. The experimental online AI gets
a slot on both clients, but its starting units and base never spawn
(`port/runner/src/lb_overlay.cpp:13592-13597`, `lb_patches.cpp:23820-23866`).

## 1. Get a repeatable Windows build

Run a private match on the published release. Then build the same tag from
source and repeat the match with separate test saves for each client. Record
the toolchain versions and the steps needed to repeat the run.
([Runner build](https://github.com/AgitationSkeleton/legobattles-pc/blob/v0.4.24/port/runner/README.md) ·
[Private lobby setup](https://github.com/AgitationSkeleton/legobattles-pc/blob/v0.4.24/services/master-server/README.md))

**Pass** when the local build boots and both clients complete a private match
with the same result.

## 2. Get two players fighting one computer opponent

Enable the experimental AI (`LB_CPU_ONLINE=army,colour[,side]`) on a map with
three valid starts. Find the missing base by comparing two runs:

1. Trace the code that inserts entities into the pool whose pointer is stored
   at `0x02155028`. Log the caller and owner of each player's first hero,
   builder and structure. Run this
   in an **offline** Free Play match with an extra opponent. That opponent is
   seated the same way (`aiopp_prepare_setup`) and does get a base.
2. Repeat in an **online** match. Find the caller that creates bases for the
   human players but never for the computer, and check what it loops over.
   Suspicion (unverified): it loops over network stations or lobby players
   instead of the setup's player slots.

Once the army spawns, test construction, combat and a rematch. If the clients
diverge, capture the first turn that differs and compare units, resources and
queued orders.
([Experimental AI implementation](https://github.com/AgitationSkeleton/legobattles-pc/blob/v0.4.24/port/runner/src/lb_patches.cpp#L23822-L23866))

**Pass** when both players can fight the same AI army, both clients agree on
the result, and a rematch starts with a fresh army.

## 3. Start a story mission inside the lockstep session (new)

Start tracing the story loader as soon as step 1 passes. Story missions may
initialize their AI through a different path from the skirmish in step 2.

Online play currently starts only through the game's multiplayer start
(`FUN_020F5168` case 2) on the 30 multiplayer maps, and `lb_net.cpp` has no
campaign or story path. Each story mission is its own overlay, loaded at
`0x0216A2E0`, with its own v06 script.

- Find how the single-player campaign selects and loads a mission overlay and
  its map, and what it sets up first (teams, diplomacy, starting bricks).
- Try the cheapest route first: keep the multiplayer start's session setup and
  swap in the story overlay and map. Check this is possible before building
  anything bigger.
- The host sends the chosen mission in the lobby. Every client must load the
  same overlay, map, difficulty and setup before the first turn. Record the
  mission id in the demo or recording so a run can be replayed.
- Decide what the second human slot is. The campaign expects one human team, so
  the guest's slot must not get its own base or count as a team in the
  objectives.
- Check the AI teams the mission script creates (`SetTeamEnemy`,
  `SetTeamFriendly` and so on). Step 2's fix may apply to them, or they may
  take a different path.

**Pass** when both clients load the same story mission from the private lobby
and reach the same first turn. With only the host issuing orders, sample both
clients at matching simulation ticks for at least two minutes and compare
entity IDs, owners, positions, resources and objective state.
([Upstream world-state comparison](https://github.com/AgitationSkeleton/legobattles-pc/blob/v0.4.24/docs/227-two-worlds-that-agree.md#under-load-measured))

## 4. Shared control of one faction

Online, each machine sends only its own player's command outbox
(`FUN_020F59B8`). Each turn's commands are applied per player handle through
`FUN_02082F38`. The computer player's turn hook provides a place to investigate
applying commands to a chosen handle. The submit routine also reads the command
owner to choose an outgoing queue, so first check how to keep the guest's
network seat distinct from the campaign faction that owns the order.
([Command submission](https://github.com/AgitationSkeleton/legobattles-pc/blob/v0.4.24/docs/138-the-submit-confirmed.md#L19-L37))

Open questions to answer first:

- What does a command contain? If units are referenced by an id that doesn't
  depend on the player, remapping works. If the game checks that a unit belongs
  to the sender, the commands are rejected.
- The guest's own screen: selection, fog of war, the camera and the bottom-screen
  UI assume "my units = my player id". The guest probably has to run as the
  host's player locally while still sending through its own network slot.
- Two players ordering the same unit in the same turn: the order of application
  is fixed by lockstep, but it needs testing.

**Pass** when both players can select and command the same faction's units
independently, and both clients stay in agreement.

## 5. Complete one campaign mission together

Start with ov19 *Something's Out There*: one Destroy, one Protect, one Retrieve
and one Trigger-area objective. Check that both clients see the same scripted
events and objectives. Test victory, defeat and retry with test saves.

**Pass** when both players can contribute independently, both clients agree on
the mission result, victory advances the host's save once, and retry starts the
mission cleanly.

## 6. Find out how much work the full campaign needs

Sample missions with distinct behaviors (objective data from `docs/32`):

| Mission | What it stresses |
|---|---|
| ov19 *Something's Out There* | A typical mission (already done in step 5) |
| ov31 *Monkey Business* | Escort: 10 Collect-units and 10 Protect objectives; shared control of marked units |
| ov54 *Stand Fast* | Survival with a Timer; timers staying identical on both clients |
| ov80 | Largest mission: 48 objectives, heavy scripted sequencing |
| A CreateUnits mission (10 use it) | Scripted reinforcements; units created mid-mission getting the same ids on both clients |
| A Repair mission (7 use it) | Builder actions under shared control |
| The UserUIPen mission (probably the tutorial) | Verify the only stylus-gesture objective and its progression under shared control |

Record which missions work with the shared changes and which need targeted
fixes.

**Owner's decision (2026-11-21): no full 90-mission playthrough.** The
playtest covers about 10 missions — at least one per campaign (King, Wizard,
Pirate, Earth, Imperial, Alien) — plus the ones above that stress something
new (timer, escort, the largest, CreateUnits, Repair, the tutorial) and the
four-team missions ov018/ov027/ov028 once they are supported. Before that, an
unattended check of all 90 on one PC (two instances, no input, the story's
own scripts and AIs running a few minutes, checksums compared) picks out the
missions that need attention, so the played sample goes where it matters.
([Mission scripting](https://github.com/AgitationSkeleton/legobattles-pc/blob/v0.4.24/docs/31-the-overlays-and-the-mission-api.md) ·
[Objective coverage](https://github.com/AgitationSkeleton/legobattles-pc/blob/v0.4.24/docs/32-the-objectives.md))

## 7. The campaign the way the game has it, plus versus (owner's goal, 2026-11-20)

**Goal.** It plays like the normal game, with co-op built in rather than added
by launchers: one game, one set of menus.

- **Versus** (you against each other) through the game's own Multiplayer menu,
  as today, with nothing to configure.
- **Campaign together** through the game's own **Story** screens: the host
  picks a campaign and a mission the way the single-player game allows, the
  friend joins and gets the same mission, and after it the score screen leads
  to **Next mission** or **Retry**, together.
- **Progress and unlocks follow the game's own rules.** Each player keeps
  their own save; the shop (studs, red bricks) stays per save, outside the
  match. Anything a save changes *inside* a mission (red-brick effects,
  upgrades) must be identical on both PCs, or the games drift.
- **Loss and quit** behave like the game: a loss rolls back on both PCs, a
  quit ends the mission for both without progress.
- **One package**, no special launchers: versus and co-op both from the menus.

**Owner's decisions (2026-11-21):**
- **Only missions both players have unlocked** can be played together (each
  game computes its native availability; the host offers the intersection
  and rechecks before Start — Sol, batch 11 §2).
- **The host's settings (red-brick effects/cheats) apply to both** for the
  whole co-op mission, enforced on both machines (Sol, batch 11 §3).
- **No launchers in the end:** start `LegoBattles.exe`, host or join from the
  menus.

**Builds on:** the lobby mission pick, retry/next and loss/quit research
(Sol, batch 9, HANDOVER.md) and the sample missions of step 6.

## 8. Privacy and our own lobby server (owner's decisions, 2026-11-21)

- **No public services:** the fork talks to none of the public port's
  servers, its GitHub or Discord (`lb_private_enforce` and the network guard
  `lb_private_net_allowed`, `port/runner/src/lb_overlay.cpp`).
- **Our own lobby server:** the public Worker code deployed unchanged to the
  a free Cloudflare account as `lb-coop-lobby` on its workers.dev
  address (`services/coop-lobby`), no custom domain, no fallback, no Discord
  or admin secrets. It brings back the lobby list, hole punching and the
  relay. Tutorial missions (ov047/050/061) are single player.
- **Done 2026-12-01: server locked down** (shared key, `bbe86a9`; see HANDOVER).
  Kept below for the record. Was: `/list` public: while
  someone hosts, anyone with the address sees the lobby, the host's profile
  name and public IP:port, and bots could post junk lobbies or community
  uploads. Plan: a shared key between the fork's build and the Worker (every
  endpoint but `/health` refuses requests without it; the client adds it to
  its HTTP requests and the relay's WebSocket upgrade), and the unused
  community routes (`/levels`, `/units`, `/scores`) removed from our copy.
  Optional: a workers.dev subdomain that does not show the account name.

## 9. More players in versus (owner's wish list, 2026-11-27)

Ordered from closest to furthest.

**Status (2026-12-04, v6k test build).** Branch `claude/four-players` `d1c7fb9`
(not merged, not pushed): four PCs no longer limited to one peer each (`adb61bd`;
tested on one PC with separate ports, real internet untested), story match-end log
lists only real teams. Story 87/87 in sync; four-player soak (long matches, joins,
eliminations, drops, rehost, three players) in sync. Open: player 4 minimap colour,
player 4 bridges by hand (River Crossing), heartbeat for a frozen window, four PCs
online.

**Status (2026-12-01, v6).** One build for story and versus: coop/main
`655b520` (four players on by default, `LB_FOUR=0` turns it off). Story: 87/87
missions in sync on test copies; a story lobby takes two players (a third is
refused). Versus: scripted 2v2 in sync to match over on four copies. A v6
player who sees a v5 lobby is told it's an older version. Package:
`friend-package/send/LegoBattles-Coop-v6.zip`. Next: the owner's hand tests
(2v2 on four copies, a story mission on two), then four PCs online. Small
open item: no "match ended" log line after a story win on ck1_4 (owner's
play session, 2026-12-01; log-only).

**Status (2026-11-29 evening).** 1v1v1 in sync on three test copies. 1v1v1v1
in sync on four test copies (branch `claude/four-players`, `f9b2b31`, test aid
`LB_FOUR=1`; not merged): distinct colours, pause/resume, the fourth army's
pictures within VRAM, player 4's lobby row, player 4's walls and bridges, the match end; 2v2 teams (host picks, alliances, the side wins together, both winners' Victory screen, a beaten player keeps team vision). Open: four different factions (needs
unlocked heroes), seeing player 4's walls in play, a memory-full
guard, Options/quit/rematch/full match, separating the build from v5, then
four PCs online.

- **1v1v1.** The game's own cap is three (`Play3PlayerMP` achievement; upstream
  `docs/235` measured three local copies in sync). Our lobby allows 3
  (`lb_net.cpp` `g_host_max`). Untested: three players over the internet on
  our build. Next step: a three-copy run on the test copies, then online.
- **1v1v1v1.** Beyond the game's versus cap, so new work in the menus, lobby
  and network layer. Hints only, not traced: the outgoing order queues are an
  array of 4 (`0x021585CC + 0x10*i`); the story already runs four-team missions
  (ov018/ov027/ov028); some modded maps have 4 starts (upstream `docs/391`).
  Research first (Sol): what fixes versus at three, and what a fourth seat needs.
- **2v2.** Needs four players plus teams. Unknown whether versus has teams at
  all; mission scripts can set sides friendly/neutral (`SetTeamFriendly`,
  `SetTeamNeutral` at `0x02049C18/34`), which may be reusable. Research first.
- **Custom maps with 10+ players (someday).** Not a tweak: a command carries
  its owner in 4 bits (`(serial<<4)|owner`), so 16 owners is a hard ceiling
  before anything else, and the per-player arrays, colours, UI, map format and
  lockstep traffic were all built for a handful of players. Treat it as a
  redesign; scope it only after 4 players work.

**Sol batch 21 (2026-11-29, spot-checked by Claude):** the simulation already
seats 4 and 12 stock maps have 4 starts (mp01 04 08 09 15 17 18 26 27 28 29 30).
The cap of 3 sits in the lobby and network layer: native lobby/dataset buffers
sized for 3 with other data right after them (must be moved, not just looped
further), the port's bridge (`kStations = 3`, wire format changes), the lobby
screens' 3 rows. Alliances exist (directed ally lists, already used by the
online-CPU alliance option); allies share vision and the win check already ends
a match when only mutual allies remain. Still missing for 2v2: picking sides,
the win for an ally beaten earlier, the score screen (ranks 1,2,..), and a
beaten player's view limited to their side.

## 10. Later: rejoin after a crash (owner, 2026-12-02; far future)

Today any player leaving ends an online match for everyone (the game's own rule).
Idea: a dropped player doesn't end the match; everyone pauses up to ~2 minutes
while the player restarts and rejoins, catching up by replaying the stored turns
(safer than copying the host's state). Steps: (1) a drop no longer ends the match,
the host sends "no orders" for the missing player; (2) the pause with a timer;
(3) rejoin with replay catch-up. Needs Sol research first. Not scheduled.

## Milestones that need the owner (2026-11-29)

Everything else runs on test copies on one PC. These need real people and PCs:

- **Now:** the v6 two-PC session (owner + friend), both logs sent back.
- **The played sample:** about 10 story missions together (step 6).
- **1v1v1 online:** three PCs (owner + two friends), once the three-copy test on
  one PC passes.
- **1v1v1v1 / 2v2 online:** four PCs, once the four-player build passes on test
  copies.
- **Decisions:** the upstream package for the port's author; committing the
  test scripts; the server lock-down's switch-over (needs a new package on
  every PC).

The owner said on 2026-11-29: not available today.

## Timing

- Release and LAN smoke test: 30–90 minutes. The source build is a separate
  checkpoint.
- Missing army (step 2): one or two focused sessions to reproduce and trace it.
- Story mission in the lockstep session (step 3): not estimated until the
  overlay-loading path is found. Estimate it after the first investigation
  session.
- Shared control (step 4): depends on the command contents and the local
  player-id questions. Estimate it after checking both.
- One playable mission: 1–3 weeks is a working estimate *if* steps 2–4 each turn
  out to be localized changes.
- Full campaign: estimate after the mission sample in step 6.

// lb_coop_cpu.inc -- co-op project: the online computer player's starting army.
//
// Included at the end of lb_patches.cpp (one line there), so it shares that
// file's unnamed namespace and can read g_cpuo, the online computer seat
// (SG-0115, docs/495 upstream).
//
// THE DEFECT. Online, the computer is seated on every machine, gets a team and
// an AI, and stays in sync -- but it starts with nothing (upstream's census:
// 0 things). Its starting base never existed.
//
// THE CAUSE (static, C5SP). A start base is a map event: map event 0 fires
// when the match starts (MultiplayerMissionBase's event handler 0x02045D90
// calls the map-event runner 0x02045898 for every script event), and its
// actions reach two spawn helpers through the action executor 0x020A4E44:
//
//     FUN_020A5D50 / FUN_020A5E2C (Thumb)
//       team = 0x020875C8(spec)
//       if (ctx->online /*+0x70*/ &&
//           0x020851F8(team) /*team->player, +0x10*/ != ctx->local /*+0x64*/)
//           skip;                                  // 0x020A5D92 / 0x020A5E90
//       cmd = 0x020053F4(team->player, ...)        // a create-unit command
//       0x020EB910(cmd)                             // submit: queue by owner
//
// (ctx = 0x02156A24, FUN_020A186C.) Online, every machine creates only its OWN
// team's units and the commands travel to the others as ordinary commands. A
// human's base therefore appears everywhere. The computer has no machine of
// its own, so no machine ever submits its base.
//
// THE FIX. At those two comparisons only, while the online computer seat is
// prepared or built, report the computer's team as the local player. Every
// machine then submits the computer's create commands. They are built with the
// computer's real player id (the second 0x020851F8 call is not touched), so
// 0x020EB910 queues them in the computer's own outbox, which
// cpuo_turn_prepare drains on every machine at the same turn release. Map event
// 0 runs at the same point on every machine (lockstep), so every machine
// queues the same commands in the same order.
//
// 0x020851F8 is a two-instruction ARM leaf (ldr r0,[r0,#0x10]; bx lr), so the
// override performs it in full and returns; it never calls the original.

constexpr uint32_t kCoopTeamPlayer = 0x020851F8u;        // ARM: team -> player id
constexpr uint32_t kCoopSpawnCmpLrA = 0x020A5D84u | 1u;  // after the blx at 0x020A5D80
constexpr uint32_t kCoopSpawnCmpLrB = 0x020A5E82u | 1u;  // after the blx at 0x020A5E7E
constexpr uint32_t kCoopCtx = 0x02156A24u;               // FUN_020A186C
// The collectable helper 0x020A46A8's comparison (Sol, batch 3): story only.
constexpr uint32_t kCoopSpawnCmpLrC = 0x020A46FEu | 1u;

namespace { bool coop_story_active(void); }   // lb_coop_story.inc

extern "C" void coop_team_player_override(void) {
    const uint32_t team = g_cpu.R[0];
    uint32_t player = bus_read_u32(team + 0x10u);
    const uint32_t lr = g_cpu.R[14];
    // Step 3, a co-op story: EVERY team is local at the three map-spawn
    // comparisons, on every machine, as offline. The guest's team 0 copies are
    // dropped at submit and the other teams' outboxes are drained locally
    // (lb_coop_story.inc).
    if ((lr == kCoopSpawnCmpLrA || lr == kCoopSpawnCmpLrB || lr == kCoopSpawnCmpLrC) &&
        coop_story_active()) {
        g_cpu.R[0] = bus_read_u32(kCoopCtx + 0x64u);
        lb_override_return();
        return;
    }
    if ((lr == kCoopSpawnCmpLrA || lr == kCoopSpawnCmpLrB) &&
        bus_read_u8(kCoopCtx + 0x70u) != 0u &&
        g_cpuo.gen == g_boot_gen && (g_cpuo.pending || g_cpuo.seated) &&
        g_cpuo.id >= 0 && player == (uint32_t)g_cpuo.id) {
        const uint32_t local = bus_read_u32(kCoopCtx + 0x64u);
        static unsigned logged = 0;
        if (logged < 64u) {
            ++logged;
            std::fprintf(stderr, "[lb_coop_cpu] start army: spawn helper %s treats computer "
                         "player %u as local (local %u), team %08X\n",
                         lr == kCoopSpawnCmpLrA ? "020A5D50" : "020A5E2C",
                         player, local, team);
            std::fflush(stderr);
        }
        player = local;
    }
    g_cpu.R[0] = player;
    lb_override_return();
}

// ---- The AI's random numbers ------------------------------------------------
//
// THE PROBLEM (static, C5SP; Sol's trace confirmed here). The AI module keeps
// its own 64-bit LCG at 0x021569A8 (0x02156974 + 0x34). It is seeded ONCE, at
// AI module start-up, from the clock:
//
//     0208AE34  blx 0x020F11EC        ; clock-derived value
//     0208AE3C  str r0, [0x02156974+0x38]   ; state low  (0x021569AC)
//     0208AE40  str 0, [0x02156974+0x3C]    ; state high (0x021569B0)
//     ...       multiplier 0x5D588B65_6C078965, increment 0x269EC3
//
// and advanced by FUN_0208AF10 -> FUN_020F11F8 whenever the AI decides
// something. Stock online play has no computer player, so this never had to
// agree between machines. With the online computer it must: both machines run
// the same AI. Real players start the game with --rtc-host (the PC's clock),
// so two PCs seed it differently. Test harness runs use a fixed clock, so they
// would hide the problem.
//
// THE FIX. When the computer's seat is built (stage 4 of CreateGameEvent: the
// same lockstep point on every machine), reseed the state from the match's
// shared seed, exactly as the cartridge seeds it (low word = seed, high word =
// 0). The seed is the host's: case 2 of FUN_020F5168 stores it from the start
// packet into the setup object (FUN_0204587C: setup+0x28, at 0x020F5368),
// before it calls FUN_0204586C at 0x020F54A8, where cpuo_prepare_setup gets the
// same setup object. So the seed is noted there (coop_cpu_note_setup).
// (Reading [0x0214FE48+0x18] at stage 4 instead was tried on 2026-11-19 and
// found 0x00005854, not a pointer: the setup object is gone by then.)
//
// Test aids: LB_COOP_AIRNG_SKEW=1 scrambles THIS machine's state first (as a
// different PC's clock would); LB_COOP_NO_RESEED=1 skips the reseed (control).

constexpr uint32_t kCoopAiRngLo = 0x021569ACu;
constexpr uint32_t kCoopAiRngHi = 0x021569B0u;
struct CoopSeed { unsigned gen = 0; bool have = false; uint32_t seed = 0; };
CoopSeed g_coop_seed;

extern "C" void coop_cpu_note_setup(uint32_t setup) {
    g_coop_seed.gen = g_boot_gen;
    g_coop_seed.have = guest_ptr(setup);
    g_coop_seed.seed = g_coop_seed.have ? bus_read_u32(setup + 0x28u) : 0u;
    std::fprintf(stderr, "[lb_coop_cpu] match seed noted at the seat: %08X (setup %08X)\n",
                 g_coop_seed.seed, setup);
    std::fflush(stderr);
}

// Sol batch 31 Q2: the AI module's LCG (0x021569A8, state +4/+8) is seeded at boot
// from the real-time clock (0x0208AE34 -> 0x020F11BC), so each PC starts versus with
// its own value; its draws feed AI orders and ov025's script branch. Every online
// versus start reseeds it from the host's match seed (setup+0x28, stored from the start
// packet before this hook), the same on every PC; a computer seat reseeds again below.
extern "C" void coop_ai_rng_match_seed(uint32_t setup) {
    if (!guest_ptr(setup)) return;
    const uint32_t seed = bus_read_u32(setup + 0x28u);
    const uint32_t lo0 = bus_read_u32(kCoopAiRngLo), hi0 = bus_read_u32(kCoopAiRngHi);
    bus_write_u32(kCoopAiRngLo, seed);
    bus_write_u32(kCoopAiRngHi, 0u);
    std::fprintf(stderr, "[lb_coop_cpu] versus start: AI random state from the match seed %08X "
                 "(was %08X %08X)\n", seed, lo0, hi0);
    std::fflush(stderr);
}

extern "C" void coop_cpu_seat_created(void) {
    const uint32_t lo0 = bus_read_u32(kCoopAiRngLo), hi0 = bus_read_u32(kCoopAiRngHi);
    if (std::getenv("LB_COOP_AIRNG_SKEW")) {
        bus_write_u32(kCoopAiRngLo, lo0 ^ 0x13579BDFu);
        bus_write_u32(kCoopAiRngHi, hi0 ^ 0x2468ACE0u);
        std::fprintf(stderr, "[lb_coop_cpu] test aid: AI random state skewed on this machine\n");
    }
    if (g_coop_seed.gen != g_boot_gen || !g_coop_seed.have) {
        std::fprintf(stderr, "[lb_coop_cpu] AI random state NOT reseeded: no match seed noted\n");
        std::fflush(stderr);
        return;
    }
    const uint32_t seed = g_coop_seed.seed;
    g_coop_seed.have = false;   // one reseed per seat
    if (std::getenv("LB_COOP_NO_RESEED")) {
        std::fprintf(stderr, "[lb_coop_cpu] test aid: AI random state left as it was "
                     "(%08X %08X); match seed %08X\n", bus_read_u32(kCoopAiRngLo),
                     bus_read_u32(kCoopAiRngHi), seed);
        std::fflush(stderr);
        return;
    }
    bus_write_u32(kCoopAiRngLo, seed);
    bus_write_u32(kCoopAiRngHi, 0u);
    std::fprintf(stderr, "[lb_coop_cpu] AI random state reseeded from the match seed %08X "
                 "(was %08X %08X)\n", seed, lo0, hi0);
    std::fflush(stderr);
}

// ---- Test aid: a deterministic entity dump ---------------------------------
//
// LB_COOP_ENTDUMP=1 prints every live entity at the first census (simulation
// tick 600) -- pool index, owner, category, position -- from the census, which
// runs at the same simulation tick on every machine. Two machines' lists can
// then be diffed line by line, which the harness's live sampler cannot do
// while the computer keeps the world moving (it reads the two instances at
// slightly different moments and discards every sample as skewed).
extern "C" void coop_cpu_census_dump(uint32_t tick) {
    static const bool on = std::getenv("LB_COOP_ENTDUMP") != nullptr;
    static bool done = false;          // once per boot generation
    static unsigned done_gen = 0;
    if (!on || (done && done_gen == g_boot_gen)) return;
    done = true;
    done_gen = g_boot_gen;
    const uint32_t pool = bus_read_u32(kEntityPoolPtr);
    const uint32_t arr = guest_ptr(pool) ? bus_read_u32(pool + 8u) : 0u;
    const int32_t cnt = guest_ptr(pool) ? (int32_t)bus_read_u32(pool + 0xCu) : 0;
    std::fprintf(stderr, "[lb_coop_dump] tick %u: pool count %d\n", tick, cnt);
    for (int32_t i = 0; guest_ptr(arr) && i < cnt && i < 4096; ++i) {
        const uint32_t e = bus_read_u32(arr + (uint32_t)i * 4u);
        if (!guest_ptr(e)) continue;
        std::fprintf(stderr, "[lb_coop_dump] %4d vt %08X live %u owner %u cat %u pos %08X %08X\n",
                     i, bus_read_u32(e), bus_read_u8(e + 0x227u), bus_read_u8(e + 0xE4u),
                     entity_category(e), bus_read_u32(e + 0xECu), bus_read_u32(e + 0xF0u));
    }
    std::fflush(stderr);
}

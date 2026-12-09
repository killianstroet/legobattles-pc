// lb_coop_story.inc -- co-op project, roadmap step 3: a story mission started
// inside the online (lockstep) session. PROTOTYPE: the guest only watches.
//
// Included at the end of lb_patches.cpp, after lb_coop_cpu.inc (whose
// kCoopCtx and coop_team_player_override it extends) and before
// lb_coop_hash.inc. Armed by the test aid LB_COOP_STORY=<overlay number> on
// BOTH machines (19 = mh1_2, "Something's Out There"). A lobby descriptor
// replaces the variable later.
//
// THE START. Both the story briefing (0x020B05E4) and the multiplayer start
// (FUN_020F5168 case 2) build the CreateGameEvent the same way (C5SP):
//
//     0200AB28(event)                 construct; event+0 = 0x0213B728
//     0200ADC0(event, mission+4)      copy the mission's parameter block
//     02045A30(mission)               set the active mission
//     020A19CC(ctx, event)            queue the event
//
// In case 2, mission = [0x0215B7A0+0x18], the multiplayer mission (map key,
// lobby armies, the host's seed at +0x28, the online byte at params+4). Two
// pre-hooks at case 2's own call sites swap in the campaign mission instead:
//
//   0x0200ADC0 (ARM), return 0x020F54D8: point r1 at the CAMPAIGN mission's
//     parameter block, after giving it the session's online byte (params+4)
//     and the host's seed (params+0x24) -- saved first, restored below.
//   0x02045A30 (Thumb), return 0x020F54E0: restore the campaign mission's own
//     two fields, make IT the active mission (r0), and reseed the AI
//     planner's LCG from the host's seed (as lb_coop_cpu.inc does for the
//     skirmish computer).
//
// Everything after that is the story's own path: stage 2 builds the story's
// teams, stage 3 its map, stage 4 its AI controllers (story mode 0 builds them
// even online, Sol's trace), stage 12 its overlay script. Both machines run
// with simulation player 0 (the story's human), whatever their network
// station.
//
// ORDERS, for the passive-guest prototype:
//   - team 0's commands are produced on BOTH machines (map spawns and script
//     orders: local player 0 on both). Only the host's may travel, so the
//     guest drops its own team 0 submissions (0x020EB910 pre-hook). Its
//     station then sends empty turns.
//   - every other team's commands are produced on BOTH machines too: the
//     spawn helpers treat EVERY team as local, as they do offline
//     (coop_team_player_override), and each AI submits into its own outbox.
//     No machine sends those. Each machine drains outboxes 1..3 itself at the
//     turn release, in order (coop_story_turn_prepare, through
//     cpuo_turn_override's chain), as the offline net task drains all four.
//
// Logged with [lb_coop_story]. Unverified until run; see HANDOVER.md.

constexpr uint32_t kCoopEventCopy = 0x0200ADC0u;        // ARM
constexpr uint32_t kCoopEventCopyFromCase2 = 0x020F54D8u;
constexpr uint32_t kCoopSetMission = 0x02045A30u;       // Thumb
constexpr uint32_t kCoopSetMissionFromCase2 = 0x020F54E0u;
constexpr uint32_t kCoopSubmit = 0x020EB910u;           // Thumb
constexpr uint32_t kCoopCampaignVec = 0x021539ECu;      // six campaigns: data +4, count +8
constexpr uint32_t kCoopAiList = 0x0215697Cu;           // -> the AI list: data +4, count +8

// EACH CO-OP MATCH ITS OWN GENERATION. g_boot_gen changes only on a game
// reset, so a second mission in the same session kept the first one's
// finished/latched state (Sol, batch 11 §4). g_coop_match goes up at every
// co-op story start; every per-match key in the co-op files is coop_gen().
unsigned g_coop_match = 0u;
inline unsigned coop_gen(void) { return (g_boot_gen << 16) ^ g_coop_match; }

namespace {

struct CoopStory {
    bool active = false;          // this boot generation's match is a co-op story
    unsigned gen = 0;
    uint32_t mission = 0;         // the campaign mission object
    bool saved = false;
    uint8_t save_online = 0;
    uint32_t save_seed = 0;
    uint32_t seed = 0;
    unsigned dropped = 0;
    bool listed = false;
    int overlay = -1;             // the story overlay this match plays
    bool host = false;            // the role, captured at the start (the live query is unreliable in teardown)
};
CoopStory g_story;

// The tutorial missions with tap-to-continue boxes (Sol, batch 14): single
// player only, in every route into co-op.
bool coop_overlay_solo_only(int overlay) { return overlay == 47 || overlay == 50 || overlay == 61; }

// The story overlay this machine would host, or -1: LB_COOP_STORY (a test
// aid) when set, else the mission armed by "Play together" on a briefing
// (coop_briefing_play_override below).
std::atomic<int> g_coop_armed{-1};
int coop_story_want(void) {
    static const int env = [] {
        const char* v = std::getenv("LB_COOP_STORY");
        return v ? std::atoi(v) : -1;
    }();
    return env >= 0 ? env : g_coop_armed.load();
}

// A mission's overlay number from its vtable slot 11, a two-instruction Thumb
// stub: "ldr r0,[pc,#k]; bx lr" (ov19: 0x02040970, literal 19) or
// "movs r0,#n; bx lr". -1 for any other shape.
int coop_mission_overlay(uint32_t m) {
    if (!guest_ptr(m)) return -1;
    const uint32_t vt = bus_read_u32(m);
    if (!guest_ptr(vt)) return -1;
    const uint32_t fn = bus_read_u32(vt + 11u * 4u) & ~1u;
    if (!guest_ptr(fn) || bus_read_u16(fn + 2u) != 0x4770u) return -1;
    const uint16_t i0 = bus_read_u16(fn);
    if ((i0 & 0xFF00u) == 0x4800u)                       // ldr r0, [pc, #imm8*4]
        return (int)bus_read_u32(((fn + 4u) & ~3u) + (uint32_t)(i0 & 0xFFu) * 4u);
    if ((i0 & 0xFF00u) == 0x2000u) return (int)(i0 & 0xFFu);   // movs r0, #imm8
    return -1;
}

uint32_t coop_find_story_mission(int overlay) {
    const uint32_t cd = bus_read_u32(kCoopCampaignVec + 4u);
    const uint32_t cn = bus_read_u32(kCoopCampaignVec + 8u);
    for (uint32_t i = 0; guest_ptr(cd) && i < cn && i < 16u; ++i) {
        const uint32_t c = bus_read_u32(cd + 4u * i);
        if (!guest_ptr(c)) continue;
        const uint32_t md = bus_read_u32(c + 0x10u);
        const uint32_t mn = bus_read_u32(c + 0x14u);
        for (uint32_t k = 0; guest_ptr(md) && k < mn && k < 64u; ++k) {
            const uint32_t m = bus_read_u32(md + 4u * k);
            if (coop_mission_overlay(m) == overlay) return m;
        }
    }
    return 0u;
}

bool coop_story_active(void) {
    return g_story.active && g_story.gen == coop_gen() && bus_read_u8(kCoopCtx + 0x70u) != 0u;
}

// Step 4, the first proof (Sol, CAMPAIGN_COOP_FOLLOWUP.md "Step 4 hook plan"):
// the guest gives orders to team 0 through its own network station, whose
// commands are decoded in bucket 3 on both machines -- where no story team
// uses player id 3. Where one does (ov018, ov027, ov028: four teams), bucket 3
// is that team's, and the guest's station decodes through its OWN fragment
// state swapped into bucket 0 (Sol, batch 13 Q2; coop_decode_override below),
// so its finished commands join the host's in queue 0. Both machines decide
// the route from the same team list.
// LB_COOP_NO_GUESTORDERS=1 restores step 3's passive guest;
// LB_COOP_NO_FOURTEAM=1 refuses the four-team missions as before.
int coop_guest_orders_route(void);
bool coop_guest_orders_mode(void) { return coop_guest_orders_route() > 0; }
int coop_guest_orders_route(void) {           // 0 none, 1 bucket 3, 2 the bucket-0 swap
    if (!coop_story_active() || std::getenv("LB_COOP_NO_GUESTORDERS")) return 0;
    static unsigned gen = 0;
    static int mode = -1;                       // -1 unknown, 0 refused, 1 bucket 3, 2 swap
    if (gen != coop_gen()) { gen = coop_gen(); mode = -1; }
    if (mode >= 0) return mode;
    const uint32_t tp = bus_read_u32(0x0215540Cu);
    const uint32_t ta = guest_ptr(tp) ? bus_read_u32(tp + 8u) : 0u;
    const int32_t tn = guest_ptr(tp) ? (int32_t)bus_read_u32(tp + 0xCu) : -1;
    if (!guest_ptr(ta) || tn <= 0) return 0;      // teams not built yet: ask again later
    bool id3 = false;
    for (int32_t i = 0; i < tn && i < 8; ++i) {
        const uint32_t t = bus_read_u32(ta + 4u * (uint32_t)i);
        if (guest_ptr(t) && bus_read_u32(t + 0x10u) == 3u) id3 = true;
    }
    mode = !id3 ? 1 : std::getenv("LB_COOP_NO_FOURTEAM") ? 0 : 2;
    std::fprintf(stderr, "[lb_coop_story] guest orders: %s (%d teams%s)\n",
                 mode == 1 ? "ON, the guest's station decodes in bucket 3" :
                 mode == 2 ? "ON, the guest's station decodes with its own state in bucket 0" : "REFUSED",
                 (int)tn, id3 ? ", one uses player id 3" : "");
    std::fflush(stderr);
    return mode;
}

// Every AI the story built, in handle order: drain its outbox and feed its
// decoder, on this machine, before the one native release. Called from
// cpuo_turn_override when the skirmish computer is not seated.
bool coop_story_turn_prepare(CpuoChain& c) {
    c.qn = 0;
    if (!coop_story_active()) return false;
    const uint32_t ail = bus_read_u32(kCoopAiList);      // a pointer to the list
    const uint32_t ad = guest_ptr(ail) ? bus_read_u32(ail + 4u) : 0u;
    const int an = guest_ptr(ail) ? (int)bus_read_u32(ail + 8u) : 0;
    struct Ai { uint32_t id, handle; };
    Ai ais[4];
    int n = 0;
    for (int i = 0; guest_ptr(ad) && i < an && i < 8 && n < 4; ++i) {
        const uint32_t a = bus_read_u32(ad + 4u * (uint32_t)i);
        if (!guest_ptr(a)) continue;
        const uint32_t id = bus_read_u32(a);
        if (id == 0u || id > 3u) continue;               // the human's team never comes here
        ais[n++] = {id, bus_read_u8(a + 0x36u)};
    }
    for (int i = 1; i < n; ++i)                          // handle order, as the dispatch walks
        for (int k = i; k > 0 && ais[k].handle < ais[k - 1].handle; --k) std::swap(ais[k], ais[k - 1]);
    static int last_n = -1;            // log whenever the list changes, not once
    static unsigned last_gen = 0;
    if (last_gen != coop_gen()) { last_gen = coop_gen(); last_n = -1; }
    g_story.listed = (n == last_n);
    last_n = n;
    if (!g_story.listed) {
        std::fprintf(stderr, "[lb_coop_story] %d story AI(s) drained each turn:", n);
        for (int i = 0; i < n; ++i)
            std::fprintf(stderr, " id %u handle %u%s", ais[i].id, ais[i].handle,
                         ais[i].id != ais[i].handle ? " (DIFFER)" : "");
        std::fprintf(stderr, "\n");
        std::fflush(stderr);
    }
    // Outboxes 1..3 in order, whether or not an AI owns them: offline, the net
    // task (FUN_020F4B00 case 0) drains all four, and a story team without a
    // controller (a neutral one) still gets map spawns and script orders.
    // Outbox 0 is the human's and travels through the network as usual.
    // With the bucket-3 route (step 4) decoder bucket 3 belongs to the guest's
    // station, so outbox/bucket 3 is not drained here (no team uses id 3 then).
    const uint32_t last_id = coop_guest_orders_route() == 1 ? 2u : 3u;
    static const bool cmdlog = std::getenv("LB_COOP_CMDLOG") != nullptr;
    if (cmdlog) {   // every turn release: the tick it happens before
        const uint32_t sim = bus_read_u32(0x021553D8u);
        std::fprintf(stderr, "[lb_coop_cmd] t %u release\n",
                     guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u);
    }
    const uint32_t buf = (g_cpu.R[13] - 0x20u) & ~7u;   // an ArrayU8 (0x18 bytes)
    for (uint32_t id = 1u; id <= last_id && c.qn + 4 <= 16; ++id) {
        c.q[c.qn++] = {kArrayU8Init, {buf, 0x80u, 1u, 0u}};
        c.q[c.qn++] = {kOutboxDrain | 1u, {id, buf, 0x80u, 0u}};
        c.q[c.qn++] = {kCommandsIn, {id, buf, 0u, 0u}};
        c.q[c.qn++] = {kArrayU8Free, {buf, 0u, 0u, 0u}};
    }
    return c.qn > 0;
}

}  // namespace

// THE MISSION, FROM THE HOST (ROADMAP step 7, first piece). Only the host
// chooses (today LB_COOP_STORY on the host; the Story screens next). While it
// has a mission armed it offers it, and a joined guest confirms what it holds:
//
//   "LBM1" [u8 version 1] [u32 offer epoch] [u16 overlay]   host -> guest, 500 ms
//   "LBM2" [u8 version 1] [u32 offer epoch] [u16 overlay]   guest -> host, 500 ms
//
// both inside the chat datagram type (lb_chat.cpp), like LBF1. At Start (the
// joined start's case 2) the HOST plays the story only if the guest has
// confirmed this very offer, and the GUEST only if it holds a fresh offer
// (heard within 3 s); otherwise each plays the lobby's own map, so the two can
// never start different games except in the moment between a guest's first
// confirmation and the host hearing it. Each co-op start makes a new offer
// epoch, so a confirmation never carries over to the next match.
extern "C" int lb_net_guest_state(void);   /* lb_net.cpp */
namespace {
bool coop_net_hosting(int s) { return s == 10 || s == 2 || s == 3 || s == 4 || s == 11; }
bool coop_net_joined(int s) { return s == 9 || s == 6 || s == 7 || s == 5 || s == 12; }
std::atomic<uint32_t> g_offer_epoch{0};          // host: this offer; 0 = none yet
std::atomic<uint32_t> g_offer_acked{0};          // host: the epoch the guest confirmed
std::atomic<int> g_offer_acked_overlay{-1};
std::atomic<uint32_t> g_held_epoch{0};           // guest: the offer it holds
std::atomic<int> g_held_overlay{-1};
std::atomic<unsigned long long> g_held_at{0};    // guest: when it was last heard (ms)
unsigned long long coop_now_ms(void) {
    return (unsigned long long)std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}
uint32_t coop_new_epoch(void) {
    uint32_t e = (uint32_t)coop_now_ms() * 2654435761u ^ (uint32_t)(g_coop_match + 1u) * 40503u;
    return e ? e : 1u;
}
void coop_put_mission(unsigned char* buf, const char* tag, uint32_t epoch, int overlay) {
    std::memcpy(buf, tag, 4);
    buf[4] = 1;
    for (int i = 0; i < 4; ++i) buf[5 + i] = (unsigned char)(epoch >> (8 * i));
    buf[9] = (unsigned char)(overlay & 0xFF);
    buf[10] = (unsigned char)((overlay >> 8) & 0xFF);
}

// BOTH PLAYERS MUST HAVE THE MISSION UNLOCKED (owner's decision 2026-11-21).
// The guest checks its own profile with the game's own rule, the predicate
// 0x02045764(mission) (Sol, batch 11 §2), read here rather than called: rule
// u32 at +0x130 -- 0: every non-null prerequisite complete, 1: any complete,
// otherwise unlocked; prerequisites at +0x110 (data), +0x114 (count); each
// is asked through its vtable slot 2, which for mission objects is
// 0x02040611 (read +0x15F; both ov019's and ov047's vtables have it). A
// prerequisite with another slot 2 is not guessed at: the check says so.
// The campaigns are built at front-end start and hold the profile's
// completion in the lobbies (Sol, batch 12 §3). Read on the emulation thread
// (the bridge's DrainSocket runs from the emulated WiFi and the bridge pump).
//
// Level Select also needs the mission's ACT page enabled. Its open
// (0x020B3324, loop 0x020B335A-0x020B340C) asks the same predicate
// 0x02045764 of each act's head mission (byte +0x15C set; act from vtable
// slot 8, a "movs r0,#n; bx lr" stub, pages 1..3) and sets bit 0 (disabled)
// of that page's button when it fails; the page select 0x020B2A7C refuses a
// disabled page. So a mission counts as unlocked only when its own rule AND
// its act head's rule pass (measured: a save with ov019 complete but its act
// head ov016 not lets ov022/ov028 pass the mission rule on a grey page).
enum CoopAvail : uint8_t { kAvailYes = 1, kAvailNo = 0, kAvailMissing = 2, kAvailUnknown = 3,
                           kAvailSolo = 4 };   // 4: a tutorial, single player only
int coop_mission_act(uint32_t m) {           // vtable slot 8; -1 for another shape
    const uint32_t vt = guest_ptr(m) ? bus_read_u32(m) : 0u;
    const uint32_t fn = guest_ptr(vt) ? (bus_read_u32(vt + 8u * 4u) & ~1u) : 0u;
    if (!guest_ptr(fn) || bus_read_u16(fn + 2u) != 0x4770u) return -1;
    const uint16_t i0 = bus_read_u16(fn);
    return (i0 & 0xFF00u) == 0x2000u ? (int)(i0 & 0xFFu) : -1;   // movs r0, #imm8
}
CoopAvail coop_mission_rule(uint32_t m);
CoopAvail coop_mission_available(int overlay) {
    if (coop_overlay_solo_only(overlay)) return kAvailSolo;
    const uint32_t m = overlay >= 0 ? coop_find_story_mission(overlay) : 0u;
    if (!guest_ptr(m)) return kAvailMissing;
    // TEST AID: LB_TEST_COOP_UNLOCKALL=1 counts every found mission as
    // unlocked (the unattended 90-mission sync check, ROADMAP step 6).
    static const bool unlock_all = [] {
        const char* v = std::getenv("LB_TEST_COOP_UNLOCKALL");
        return v && *v && *v != '0';
    }();
    if (unlock_all) return kAvailYes;
    const CoopAvail own = coop_mission_rule(m);
    if (own != kAvailYes) return own;
    const int act = coop_mission_act(m);
    if (act < 0) return kAvailUnknown;
    if (act < 1 || act > 3) return own;           // the open leaves other pages alone
    const uint32_t cd = bus_read_u32(kCoopCampaignVec + 4u);   // the campaign holding m
    const uint32_t cn = bus_read_u32(kCoopCampaignVec + 8u);
    uint32_t md = 0u, mn = 0u;
    for (uint32_t i = 0; guest_ptr(cd) && i < cn && i < 16u && !md; ++i) {
        const uint32_t c = bus_read_u32(cd + 4u * i);
        if (!guest_ptr(c)) continue;
        const uint32_t d = bus_read_u32(c + 0x10u), n = bus_read_u32(c + 0x14u);
        for (uint32_t k = 0; guest_ptr(d) && k < n && k < 64u; ++k)
            if (bus_read_u32(d + 4u * k) == m) { md = d; mn = n; break; }
    }
    if (!md) return kAvailUnknown;
    CoopAvail page = own;                         // no head for this act: as the mission
    for (uint32_t k = 0; guest_ptr(md) && k < mn && k < 64u; ++k) {   // the last head wins, as natively
        const uint32_t h = bus_read_u32(md + 4u * k);
        if (guest_ptr(h) && bus_read_u8(h + 0x15Cu) && coop_mission_act(h) == act) page = coop_mission_rule(h);
    }
    return page;
}
CoopAvail coop_mission_rule(uint32_t m) {
    const uint32_t rule = bus_read_u32(m + 0x130u);
    if (rule != 0u && rule != 1u) return kAvailYes;
    const uint32_t data = bus_read_u32(m + 0x110u);
    const int32_t n = (int32_t)bus_read_u32(m + 0x114u);
    int done = 0, total = 0;
    for (int32_t i = 0; i < n && i < 32; ++i) {
        const uint32_t p = guest_ptr(data) ? bus_read_u32(data + 4u * (uint32_t)i) : 0u;
        if (!guest_ptr(p)) continue;
        const uint32_t vt = bus_read_u32(p);
        if (!guest_ptr(vt) || (bus_read_u32(vt + 8u) & ~1u) != 0x02040610u) return kAvailUnknown;
        ++total;
        if (bus_read_u8(p + 0x15Fu)) ++done;
    }
    if (rule == 0u) return done == total ? kAvailYes : kAvailNo;
    return done > 0 ? kAvailYes : kAvailNo;
}
const char* coop_avail_text(int a) {
    return a == kAvailYes ? "unlocked" : a == kAvailNo ? "NOT unlocked" :
           a == kAvailMissing ? "not found" : a == kAvailUnknown ? "not checkable" :
           a == kAvailSolo ? "single player only (a tutorial)" : "?";
}
std::atomic<int> g_offer_acked_avail{-1};        // host: what the guest said about it

// ---- The host's red bricks for both (owner's decision; Sol, batch 17 Q1) ----
//
// The game's effective cheat switches are the 33 runtime bytes at
// [*0x02150A70 + 0..0x20]. They are not kept in the save; the cartridge's
// Extras screen and the port's F1 settings both write them; the online start
// can reset them (0x02007F10); and bytes past index 17 change the simulation
// too (+12 harvest, +13 costs, +14 work, +15 unit cap, +1B AI planning, +1E/1F
// visibility). The port used to send only an 18-bit F1 mask, so the host's
// own Extras switches applied on the host and not on the guest.
//
// Now the host's offer (LBM1) carries its live 33 bytes. A change makes a
// new offer, so Start waits until the guest has confirmed the values it will
// play with. At the co-op start each machine freezes the values of the offer
// (the host its own, the guest the one it holds). For the whole story match,
// both write exactly those bytes before every simulation tick and at every
// VBlank, over the game's reset and over each machine's own settings. When
// the match is over, each machine's own bytes from before the start come back.
constexpr uint32_t kCoopFlagsPtr = 0x02150A70u;
constexpr int kCoopFlagN = 0x21;
std::mutex g_flags_mu;                                // the offer's bytes cross threads
uint8_t g_offer_flags[kCoopFlagN];                    // host: the bytes of g_offer_epoch
bool g_offer_flags_ok = false;
uint8_t g_held_flags[kCoopFlagN];                     // guest: the bytes of g_held_epoch
bool g_held_flags_ok = false;
struct CoopFlagFreeze {
    bool on = false;                                  // a match's bytes are frozen
    unsigned gen = 0;
    bool wrote = false;                               // written at least once: restore later
    bool ticked = false;                              // a simulation tick ran under these bytes
    uint8_t want[kCoopFlagN] = {};
    uint8_t own[kCoopFlagN] = {};                     // this machine's bytes before the start
};
CoopFlagFreeze g_ff;

bool coop_read_flags(uint8_t* out) {
    const uint32_t f = bus_read_u32(kCoopFlagsPtr);
    if (f < 0x02000000u || f >= 0x02400000u) return false;   // not up yet
    for (int i = 0; i < kCoopFlagN; ++i) out[i] = bus_read_u8(f + (uint32_t)i);
    return true;
}
std::string coop_flags_hex(const uint8_t* b) {
    char t[kCoopFlagN * 2 + 1];
    for (int i = 0; i < kCoopFlagN; ++i) std::snprintf(t + 2 * i, 3, "%02X", b[i]);
    return std::string(t);
}
// In force from the co-op start (event copy) through the loading and, once
// the first simulation tick has run, for as long as the story is active
// (coop_story_active: armed, this generation, online byte set) and the
// simulation exists. Measured
// 2026-11-25 on ov003: the online byte is set in the lobby, clear for part
// of the loading, and set again in play, so neither "story active" nor "seen
// set, then clear" can tell the loading from the end of the match.
bool coop_flags_enforced(void) {
    if (!g_ff.on || g_ff.gen != coop_gen()) return false;
    if (!(g_story.gen == coop_gen() && (g_story.active || g_story.saved))) return false;
    // After the first tick: while the simulation exists. The online byte stays
    // set after the match (measured on ov055 after a win, back on Level
    // Select), but the simulation holder 0x021553D8 is cleared.
    return !g_ff.ticked || (coop_story_active() && guest_ptr(bus_read_u32(0x021553D8u)));
}
}  // namespace

// Called before every simulation tick (lb_coop_hash.inc) and at the top of
// apply_cheats (lb_patches.cpp). 1: the co-op match's bytes are in force and
// apply_cheats must not touch them.
extern "C" int coop_story_apply_flags_tick(void) {
    const int r = coop_story_apply_flags();
    if (r) g_ff.ticked = true;
    return r;
}
extern "C" int coop_story_apply_flags(void) {
    const uint32_t f = bus_read_u32(kCoopFlagsPtr);
    if (f < 0x02000000u || f >= 0x02400000u) return 0;
    if (coop_flags_enforced()) {
        for (int i = 0; i < kCoopFlagN; ++i)
            if (bus_read_u8(f + (uint32_t)i) != g_ff.want[i]) bus_write_u8(f + (uint32_t)i, g_ff.want[i]);
        g_ff.wrote = true;
        return 1;
    }
    if (g_ff.on) {
        if (g_ff.wrote)
            for (int i = 0; i < kCoopFlagN; ++i) bus_write_u8(f + (uint32_t)i, g_ff.own[i]);
        std::fprintf(stderr, "[lb_coop_flags] the co-op match is over: this machine's own "
                     "switches are back (%s; gen %u/%u/%u, story active %d saved %d, ticked %d, "
                     "online byte %u)\n", coop_flags_hex(g_ff.own).c_str(), g_ff.gen, g_story.gen,
                     coop_gen(), g_story.active ? 1 : 0, g_story.saved ? 1 : 0, g_ff.ticked ? 1 : 0,
                     bus_read_u8(kCoopCtx + 0x70u));
        std::fflush(stderr);
        g_ff.on = false;
        g_ff.wrote = false;
        g_ff.ticked = false;
    }
    return 0;
}

extern "C" int lb_coop_mission_outgoing(unsigned char* buf, int cap) {
    if (!buf || cap < 12) return 0;
    static unsigned long long last = 0;
    const unsigned long long now = coop_now_ms();
    if (now - last < 500ull) return 0;
    const int net = lb_net_guest_state();
    const int want = coop_story_want();
    if (coop_net_hosting(net) && want >= 0) {
        uint8_t cur[kCoopFlagN];
        bool have = false;
        if (coop_flags_enforced()) { std::memcpy(cur, g_ff.want, kCoopFlagN); have = true; }
        else have = coop_read_flags(cur);
        uint32_t e = g_offer_epoch.load();
        std::lock_guard<std::mutex> lk(g_flags_mu);
        if (have && e && g_offer_flags_ok && std::memcmp(cur, g_offer_flags, kCoopFlagN) != 0) {
            std::fprintf(stderr, "[lb_coop_flags] host: the red-brick switches changed (%s); "
                         "a new offer, Start waits for the guest's confirmation\n",
                         coop_flags_hex(cur).c_str());
            std::fflush(stderr);
            e = 0;
        }
        if (!e) {
            e = coop_new_epoch();
            g_offer_epoch.store(e);
            g_offer_flags_ok = have;
            if (have) std::memcpy(g_offer_flags, cur, kCoopFlagN);
        }
        last = now;
        coop_put_mission(buf, "LBM1", e, want);
        if (!g_offer_flags_ok || cap < 12 + kCoopFlagN) return 11;
        buf[11] = (unsigned char)kCoopFlagN;
        std::memcpy(buf + 12, g_offer_flags, kCoopFlagN);
        return 12 + kCoopFlagN;
    }
    if (coop_net_joined(net) && g_held_epoch.load() && now - g_held_at.load() < 3000ull) {
        last = now;
        const int overlay = g_held_overlay.load();
        const CoopAvail a = coop_mission_available(overlay);
        static uint32_t told_epoch = 0;
        if (told_epoch != g_held_epoch.load()) {
            told_epoch = g_held_epoch.load();
            std::fprintf(stderr, "[lb_coop_story] guest: story overlay %d is %s for this profile\n",
                         overlay, coop_avail_text(a));
            std::fflush(stderr);
        }
        coop_put_mission(buf, "LBM2", g_held_epoch.load(), overlay);
        buf[11] = (unsigned char)a;   // the guest's own check (LBM2 only)
        return 12;
    }
    return 0;
}

extern "C" void lb_coop_mission_incoming(const unsigned char* buf, int len, unsigned int sender) {
    (void)sender;
    if (!buf || len < 11 || buf[4] != 1) return;
    uint32_t e = 0;
    for (int i = 0; i < 4; ++i) e |= (uint32_t)buf[5 + i] << (8 * i);
    const int overlay = buf[9] | (buf[10] << 8);
    if (std::memcmp(buf, "LBM1", 4) == 0) {
        if (g_held_epoch.load() != e || g_held_overlay.load() != overlay) {
            std::fprintf(stderr, "[lb_coop_story] the host offers story overlay %d (offer %08X)\n",
                         overlay, e);
            std::fflush(stderr);
        }
        {
            std::lock_guard<std::mutex> lk(g_flags_mu);
            const bool ok = len >= 12 + kCoopFlagN && buf[11] == (unsigned char)kCoopFlagN;
            if (ok && (!g_held_flags_ok || std::memcmp(g_held_flags, buf + 12, kCoopFlagN) != 0)) {
                std::memcpy(g_held_flags, buf + 12, kCoopFlagN);
                std::fprintf(stderr, "[lb_coop_flags] guest: the host's red-brick switches are "
                             "%s\n", coop_flags_hex(g_held_flags).c_str());
                std::fflush(stderr);
            }
            g_held_flags_ok = ok;
        }
        g_held_overlay.store(overlay);
        g_held_epoch.store(e);
        g_held_at.store(coop_now_ms());
    } else if (std::memcmp(buf, "LBM2", 4) == 0 && len >= 12) {
        const int a = buf[11];
        if (g_offer_acked.load() != e || g_offer_acked_avail.load() != a) {
            std::fprintf(stderr, "[lb_coop_story] the guest confirmed story overlay %d (offer %08X): "
                         "%s for the guest\n", overlay, e, coop_avail_text(a));
            std::fflush(stderr);
        }
        g_offer_acked_overlay.store(overlay);
        g_offer_acked_avail.store(a);
        g_offer_acked.store(e);
    }
}

// The host's Start (HostLobby 0x020BA65C) with a co-op mission armed: only
// once the guest has confirmed THIS offer and has the mission unlocked;
// otherwise the press is declined, as the native not-ready path does (it
// returns without action), with a notice saying why.
constexpr uint32_t kHostLobbyStart = 0x020BA65Cu;   // Thumb (lobby)
extern "C" void lb_overlay_notice(const char* text);   /* lb_overlay.cpp */
extern "C" int coop_ui_chain_step(uint32_t self, void (*original)(void));   // below
extern "C" int coop_host_start_direct(uint32_t lobby);                     // below
extern "C" int coop_four_host_continue(uint32_t lobby);   // lb_coop_four.inc
extern "C" void coop_four_after_net_reset(void);          // lb_coop_four.inc
extern "C" uint32_t coop_four_lobby_rec(int p);           // lb_coop_four.inc
extern "C" int lb_vwh_remote_members(void);               // lb_vwh.cpp
extern "C" void coop_host_start_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kHostLobbyStart);
    if (coop_ui_chain_step(kHostLobbyStart, original)) return;
    const int want = coop_story_want();
    if (want >= 0) {
        // Story co-op has one partner (Sol batch 33 Q2: the offer, its confirmation
        // and the guest's orders are for one guest). The lobby admits one partner
        // while a story is armed (lb_vwh.cpp); this catches anyone already in it.
        int present = 0;
        for (int i = 1; i < 4; ++i)
            if (const uint32_t rec = coop_four_lobby_rec(i))
                if (bus_read_u8(rec + 0x21u) & 1u) ++present;
        const int linked = lb_vwh_remote_members();
        if (present > 1 || linked > 1) {
            std::fprintf(stderr, "[lb_coop_story] host: Start declined for story overlay %d: "
                         "%d players in the lobby records, %d connected; story co-op is for two\n",
                         want, present, linked);
            std::fflush(stderr);
            lb_overlay_notice("Story co-op is for two players. Ask the extra players to leave the lobby.");
            lb_override_return();
            return;
        }
        const uint32_t e = g_offer_epoch.load();
        const bool acked = e && g_offer_acked.load() == e && g_offer_acked_overlay.load() == want;
        const int a = g_offer_acked_avail.load();
        if (!acked || a != kAvailYes) {
            const char* why = !acked ? "Co-op: waiting for your friend's game to confirm the mission. "
                                       "Try Start again in a moment."
                            : a == kAvailNo ? "Co-op: your friend hasn't unlocked this mission yet. "
                                              "Pick a mission you both have."
                            : a == kAvailSolo ? "Tutorial mission: single player only. Co-op is "
                                                "available from the next mission on."
                            : "Co-op: your friend's game couldn't find or check this mission.";
            std::fprintf(stderr, "[lb_coop_story] host: Start declined for story overlay %d (%s; "
                         "the guest says %s)\n", want, acked ? "confirmed" : "not confirmed",
                         coop_avail_text(a));
            std::fflush(stderr);
            lb_overlay_notice(why);
            lb_override_return();
            return;
        }
        if (coop_host_start_direct(g_cpu.R[0])) return;   // no army screen
    }
    if (coop_four_host_continue(g_cpu.R[0])) {   // four players (LB_FOUR): declined
        lb_override_return();
        return;
    }
    if (original) original();
}

// The story overlay THIS machine plays at the joined start, or -1 for the
// lobby's map. Called once, at the start.
int coop_start_overlay(void) {
    if (lb_net_is_hosting_state()) {
        const int want = coop_story_want();
        if (want < 0) return -1;
        const uint32_t e = g_offer_epoch.load();
        if (e && g_offer_acked.load() == e && g_offer_acked_overlay.load() == want &&
            g_offer_acked_avail.load() == kAvailYes) return want;
        std::fprintf(stderr, "[lb_coop_story] host: story overlay %d armed, but the guest has not "
                     "confirmed it (offer %08X, confirmed %08X); playing the lobby's map\n",
                     want, e, g_offer_acked.load());
        std::fflush(stderr);
        return -1;
    }
    const uint32_t e = g_held_epoch.load();
    const unsigned long long age = coop_now_ms() - g_held_at.load();
    if (e && age < 3000ull) {
        const int overlay = g_held_overlay.load();
        if (coop_mission_available(overlay) == kAvailYes) return overlay;
        std::fprintf(stderr, "[lb_coop_story] guest: story overlay %d is %s here; playing the "
                     "lobby's map\n", overlay, coop_avail_text(coop_mission_available(overlay)));
        std::fflush(stderr);
        return -1;
    }
    if (e || coop_story_want() >= 0)
        std::fprintf(stderr, "[lb_coop_story] guest: no fresh mission offer from the host (offer "
                     "%08X, %llu ms old); playing the lobby's map\n", e, age);
    std::fflush(stderr);
    return -1;
}

extern "C" void coop_event_copy_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopEventCopy);
    const int want = g_cpu.R[14] == kCoopEventCopyFromCase2 ? coop_start_overlay() : -1;
    // An online start that is NOT a co-op story (an ordinary versus match):
    // the last co-op match's state must not stay "active" -- with the online
    // byte set again, coop_story_active() would otherwise turn the story's
    // rules (timer clock, order routing, AI drains) on in a versus match.
    if (want < 0 && g_cpu.R[14] == kCoopEventCopyFromCase2 && g_story.active) {
        std::fprintf(stderr, "[lb_coop_story] an online start without a co-op story: the last "
                     "co-op match's state is cleared\n");
        std::fflush(stderr);
        g_story.active = false;
        coop_story_apply_flags();   // this machine's own switches back before the new start
    }
    if (want >= 0 && g_cpu.R[14] == kCoopEventCopyFromCase2) {
        const uint32_t mp = g_cpu.R[1];                  // the multiplayer mission's params
        const uint32_t m = coop_find_story_mission(want);
        if (!m) {
            std::fprintf(stderr, "[lb_coop_story] overlay %d: no campaign mission found; "
                         "starting the multiplayer map instead\n", want);
            std::fflush(stderr);
        } else {
            const uint32_t p = m + 4u;
            {
                // The red-brick switches this match plays with (see above).
                std::lock_guard<std::mutex> lk(g_flags_mu);
                const bool hosting = lb_net_is_hosting_state();
                const bool ok = hosting ? g_offer_flags_ok : g_held_flags_ok;
                if (!g_ff.on && !coop_read_flags(g_ff.own)) std::memset(g_ff.own, 0, kCoopFlagN);
                if (ok) {
                    std::memcpy(g_ff.want, hosting ? g_offer_flags : g_held_flags, kCoopFlagN);
                    g_ff.on = true;
                    g_ff.gen = ~0u;                      // set below, once the match counter moved
                    g_ff.ticked = false;
                    std::fprintf(stderr, "[lb_coop_flags] start (%s): this match plays with the "
                                 "host's switches %s (own %s)\n", hosting ? "host" : "guest",
                                 coop_flags_hex(g_ff.want).c_str(), coop_flags_hex(g_ff.own).c_str());
                } else {
                    std::fprintf(stderr, "[lb_coop_flags] start (%s): no switches in the offer; "
                                 "each machine keeps its own\n", hosting ? "host" : "guest");
                }
                std::fflush(stderr);
            }
            ++g_coop_match;                              // a new match: every per-match key resets
            g_story = CoopStory{};
            g_story.gen = coop_gen();
            if (g_ff.on && g_ff.gen == ~0u) g_ff.gen = coop_gen();   // the switches: this match
            g_offer_epoch.store(0u);                     // the next lobby makes a new offer
            g_held_epoch.store(0u);
            g_coop_armed.store(-1);                      // a later lobby is a normal one again
            g_story.mission = m;
            g_story.overlay = want;
            g_story.seed = bus_read_u32(mp + 0x24u);
            g_story.save_online = bus_read_u8(p + 4u);
            g_story.save_seed = bus_read_u32(p + 0x24u);
            g_story.saved = true;
            bus_write_u8(p + 4u, bus_read_u8(mp + 4u));
            bus_write_u32(p + 0x24u, g_story.seed);
            g_cpu.R[1] = p;
            std::fprintf(stderr, "[lb_coop_story] start: overlay %d, mission %08X (vt %08X), "
                         "seed %08X, online byte %u, mode %u, local player %u (was online %u)\n",
                         want, m, bus_read_u32(m), g_story.seed, bus_read_u8(p + 4u),
                         bus_read_u32(p + 8u), bus_read_u32(p + 0x4Cu), g_story.save_online);
            std::fflush(stderr);
        }
    }
    if (original) original();
}

constexpr uint32_t kCoopSerialCounter = 0x0215541Au;   // u16, (serial << 4) | owner

extern "C" void coop_set_mission_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopSetMission);
    // The briefing's single-player start (0x020B05E4, its call at 0x020B061A):
    // the last co-op match's state must not carry into it (2026-11-21: a
    // single-player game right after a co-op one still counted as the co-op
    // story for the win latch, the auto-finish and the progress commit).
    if (g_cpu.R[14] == (0x020B061Eu | 1u) && g_story.active) {
        std::fprintf(stderr, "[lb_coop_story] a single-player start: the last co-op match's state "
                     "is cleared\n");
        std::fflush(stderr);
        g_story.active = false;
        coop_story_apply_flags();   // this machine's own switches back before the new start
    }
    if (g_cpu.R[14] == kCoopSetMissionFromCase2 && g_story.saved && g_story.gen == coop_gen()) {
        const uint32_t m = g_story.mission, p = m + 4u;
        bus_write_u8(p + 4u, g_story.save_online);
        bus_write_u32(p + 0x24u, g_story.save_seed);
        g_story.saved = false;
        g_story.active = true;
        g_story.host = lb_net_is_hosting_state();
        g_cpu.R[0] = m;
        bus_write_u32(0x021569ACu, g_story.seed);       // the AI planner's LCG, as the
        bus_write_u32(0x021569B0u, 0u);                 // cartridge seeds it (lb_coop_cpu.inc)
        // THE COMMAND SERIAL COUNTER, THE SAME ON BOTH. The map's trigger areas
        // remember the serials of the spawn orders they issue at load and wait
        // for those orders to run before the mission script's opening key
        // (0x020A5138 -> 0x02045AB4). The guest drops its own copies and runs
        // the host's, so the serials must match; the counter (0x0215541A,
        // stepped by 0x020871F8) runs on across matches, so any game played
        // earlier in the session put the two apart (2026-11-26: no opening,
        // no objectives, enemies on one screen only). Both start from 0 here.
        const uint32_t serial_was = bus_read_u16(kCoopSerialCounter);
        bus_write_u16(kCoopSerialCounter, 0u);
        std::fprintf(stderr, "[lb_coop_story] active mission is the story (%08X); AI random "
                     "state reseeded from %08X; command serials from 0 (were at %04X); this machine "
                     "is the %s\n", m, g_story.seed, serial_was,
                     lb_net_is_hosting_state() ? "host" : "guest");
        // The outgoing order queues (Submit 0x020EB910 -> 0x021585CC + 0x10 * owner,
        // count at +0xC) and their spill bytes (0x0215860C + 0x18 * owner, length at
        // +8; drain 0x020EB95C) are never cleared between matches (Sol, batch 20).
        // An order left in them would go out in the new match.
        for (uint32_t i = 0; i < 4u; ++i) {
            const uint32_t qn = bus_read_u32(0x021585CCu + 0x10u * i + 0xCu);
            const uint32_t sn = bus_read_u32(0x0215860Cu + 0x18u * i + 8u);
            std::fprintf(stderr, "[lb_coop_story] outgoing queue %u at the start: %u orders, "
                         "%u spill bytes\n", i, qn, sn);
        }
        std::fflush(stderr);
    }
    if (original) original();
}

// The player's own orders: the 29 UI Submit sites Sol mapped
// (COOP_SUBMIT_SITES.tsv, "candidate UI"), each as (Submit's Thumb return
// address, command type at cmd+0x0C). All build the command with the local
// simulation player (ctx+0x64) as owner. Everything else the guest submits for
// team 0 -- map spawns, script orders, AI-like automatic behaviour, cheats,
// the offline pause -- is the host's too, and stays dropped.
struct CoopUiSite { uint32_t lr; uint8_t type; const char* what; };
extern "C" int coop_shore_trusted(void);   // lb_coop_hud.inc
extern "C" int coop_chop_trusted(void);    // lb_coop_hud.inc
extern "C" int coop_repair_trusted(void);  // lb_coop_hud.inc
constexpr CoopUiSite kCoopUiSites[] = {
    {0x020A8BFBu, 0x19, "train/produce"},      {0x020A8C0Du, 0x1D, "research"},
    {0x020A8C1Fu, 0x1D, "research"},           {0x020A8EA5u, 0x0F, "attack"},
    {0x020A8EE9u, 0x0F, "attack (list)"},      {0x020A8F57u, 0x17, "move"},
    {0x020A902Bu, 0x18, "patrol"},             {0x020A9095u, 0x15, "garrison"},
    {0x020A912Du, 0x0E, "assist"},             {0x020A9185u, 0x1C, "repair"},
    {0x020A91E9u, 0x0E, "assist"},             {0x020A9251u, 0x1B, "rally point"},
    {0x020A92C5u, 0x12, "stand ground"},       {0x020A950Du, 0x10, "spell (entity)"},
    {0x020A9537u, 0x10, "spell (tile)"},       {0x020A954Fu, 0x10, "spell (self)"},
    {0x020AAC77u, 0x14, "build"},              {0x020AB097u, 0x14, "build"},
    {0x020AB2FBu, 0x14, "build"},              {0x020AB46Bu, 0x13, "build multiple"},
    {0x020D0AFDu, 0x1A, "cancel production"},  {0x020D47FDu, 0x1A, "cancel production"},
    {0x020D48A3u, 0x20, "unload"},             {0x020E2E41u, 0x0E, "assist (tap)"},
    {0x020E2F29u, 0x0F, "attack (tap)"},       {0x020E2F8Fu, 0x17, "move (tap)"},
    {0x020E2FF1u, 0x16, "harvest"},            {0x020E3043u, 0x1E, "retire"},
    {0x020E306Fu, 0x1F, "stop"},
    // co-op fork (Sol batch 41 Q2-Q4): the blue list's own buttons, which the
    // HUD shortcuts press: Retire 617, Unload All 621, and Stop 616.
    {0x020DC75Du, 0x1E, "retire (blue list)"}, {0x020DC6F5u, 0x20, "unload all"},
    {0x020DC805u, 0x1F, "stop (blue list)"},   {0x020DC84Du, 0x1F, "stop (blue list)"},
    {0x020DC837u, 0x1A, "stop (cancel queue)"},
};

const CoopUiSite* coop_ui_site(uint32_t lr, uint32_t type) {
    for (const CoopUiSite& s : kCoopUiSites)
        if (s.lr == lr && s.type == type) return &s;
    return nullptr;
}

// TEST: LB_COOP_SUBMITLOG also logs each entry to the AI worker routine
// 0x020965EC (the one that issued the guest-only Harvest on ov002) in the
// first 12 ticks, with its AI record, so two machines' inputs can be diffed.
static void coop_ailog(const char* tag, uint32_t fn) {
    static const bool submitlog = std::getenv("LB_COOP_SUBMITLOG") != nullptr;
    const uint32_t sim = bus_read_u32(0x021553D8u);
    const uint32_t tick = guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u;
    const uint32_t r0 = g_cpu.R[0];
    if (submitlog && coop_story_active() && tick < 12u && guest_ptr(r0)) {
        const uint32_t map = bus_read_u32(0x02156CB0u);
        std::fprintf(stderr, "[lb_coop_%s] t %u fn %08X r0 %08X r1 %08X r2 %08X r3 %08X lr %08X map2C0 %02X rec",
                     tag, tick, fn, r0, g_cpu.R[1], g_cpu.R[2], g_cpu.R[3], g_cpu.R[14],
                     guest_ptr(map) ? bus_read_u8(map + 0x2C0u) : 0xEEu);
        for (uint32_t i = 0; i < 0xA0u; i += 4u) std::fprintf(stderr, " %08X", bus_read_u32(r0 + i));
        // the economy record the caller reads: *(*(rec+4)+0x44)
        const uint32_t a = bus_read_u32(r0 + 4u);
        const uint32_t s = guest_ptr(a) ? bus_read_u32(a + 0x44u) : 0u;
        std::fprintf(stderr, " a %08X:", a);
        for (uint32_t i = 0; guest_ptr(a) && i < 0x60u; i += 4u) std::fprintf(stderr, " %08X", bus_read_u32(a + i));
        std::fprintf(stderr, " eco %08X:", s);
        for (uint32_t i = 0; guest_ptr(s) && i < 0x60u; i += 4u) std::fprintf(stderr, " %08X", bus_read_u32(s + i));
        std::fputc('\n', stderr);
        std::fflush(stderr);
    }
}
extern "C" void coop_aiwork_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020965ECu);
    coop_ailog("aiw", 0x020965ECu);
    if (original) original();
}
extern "C" void coop_aicall_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x02094C38u);
    coop_ailog("aic", 0x02094C38u);
    if (original) original();
}

// ---- Online play: every new heap block starts zeroed ----------------------
//
// The start-of-mission drift (sweep, 16 missions; traced on ov002): the game
// does not clear heap blocks, and the computer player's first worker decision
// (0x02094C38) reads a field of an AI object, *(*(rec+4)+0x44)+0x48, that
// held old data: 0 on the host and 0x19 on the guest, because the two reach
// the mission through different menus and so leave different leftovers. The
// guest then sent workers to harvest and the host did not.
//
// The game's heaps are the SDK's expanded heaps, which have their own
// zero-clear option: bit 0 of the heap's attribute word (heap+0x20). When it
// is set, carving a new block clears it (0x020F8CD0-0x020F8CF0), and so does
// growing a block in place (0x020F9150-0x020F9170). Sol (batch 17 Q4) found
// that the port's first fix, which cleared blocks after the three allocating
// wrappers only, missed the in-place resizes and two other routes into the
// same heap. So the option is turned on instead: on entry to the allocator
// 0x020F9028 and the resizer 0x020F9058 (both ARM, r0 = the heap), while a
// network session exists (guest state > 0), and the heap's own bit is put
// back once the session is gone. LB_COOP_NO_HEAPZERO=1 switches it off.
namespace {
struct CoopHeapOpt { uint32_t heap; bool orig; };
CoopHeapOpt g_heapopt[8];
int g_heapopt_n = 0;

void coop_heap_option(uint32_t heap) {
    static const bool off = std::getenv("LB_COOP_NO_HEAPZERO") != nullptr;
    if (off || !guest_ptr(heap)) return;
    const bool online = lb_net_guest_state() > 0;
    CoopHeapOpt* e = nullptr;
    for (int i = 0; i < g_heapopt_n; ++i) if (g_heapopt[i].heap == heap) { e = &g_heapopt[i]; break; }
    const uint32_t attr = bus_read_u32(heap + 0x20u);
    if (online) {
        if (!e) {
            if (g_heapopt_n >= 8) {
                static bool warned = false;
                if (!warned) {
                    warned = true;
                    std::fprintf(stderr, "[lb_coop_heap] more than 8 heaps; heap %08X not "
                                 "zero-filled\n", heap);
                    std::fflush(stderr);
                }
                return;
            }
            e = &g_heapopt[g_heapopt_n++];
            e->heap = heap;
            e->orig = (attr & 1u) != 0u;
            std::fprintf(stderr, "[lb_coop_heap] online: heap %08X (attribute %08X) now "
                         "zero-fills new blocks\n", heap, attr);
            std::fflush(stderr);
        }
        if (!(attr & 1u)) bus_write_u32(heap + 0x20u, attr | 1u);
    } else if (e) {
        if (!e->orig && (attr & 1u)) bus_write_u32(heap + 0x20u, attr & ~1u);
        std::fprintf(stderr, "[lb_coop_heap] offline: heap %08X zero-fill back to %s\n", heap,
                     e->orig ? "on" : "off");
        std::fflush(stderr);
        *e = g_heapopt[--g_heapopt_n];
    }
}
}  // namespace

// TEST (LB_COOP_ENDLOG): the story screen's mission-entry call 0x020B0BB0
// (Thumb), from 0x020B3B70 with r4 = that screen: page [r4+0x40], the page
// record r4 + (page-1)*0x98, its selected entry [rec+0x4C], the entry's
// mission [rec + sel*16 + 0x5C] (= r2). Crashed after a lost co-op story.
extern "C" void coop_storyentry_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020B0BB0u);
    static const bool on = std::getenv("LB_COOP_ENDLOG") != nullptr;
    static unsigned n = 0;
    if (on && n < 40u) {
        ++n;
        const uint32_t scr = g_cpu.R[4], m = g_cpu.R[2];
        const uint32_t page = guest_ptr(scr) ? bus_read_u8(scr + 0x40u) : 0u;
        const uint32_t rec = scr + (page - 1u) * 0x98u;
        const uint32_t sel = guest_ptr(scr) ? bus_read_u32(rec + 0x4Cu) : 0u;
        std::fprintf(stderr, "[lb_coop_end] story entry: screen %08X page %u sel %u mission %08X "
                     "(vt %08X) r0 %08X r1 %08X lr %08X; entries", scr, page, sel, m,
                     guest_ptr(m) ? bus_read_u32(m) : 0u, g_cpu.R[0], g_cpu.R[1], g_cpu.R[14]);
        for (uint32_t i = 0; guest_ptr(scr) && i < 8u; ++i)
            std::fprintf(stderr, " %08X", bus_read_u32(rec + 0x5Cu + 16u * i));
        std::fprintf(stderr, "; campaign list overlay %d at %08X\n", g_story.overlay,
                     g_story.overlay >= 0 ? coop_find_story_mission(g_story.overlay) : 0u);
        std::fflush(stderr);
    }
    if (original) original();
}

// The campaign (0-based, in the campaign vector) holding a story overlay, or -1.
int coop_story_campaign_index(int overlay) {
    const uint32_t cd = bus_read_u32(kCoopCampaignVec + 4u);
    const uint32_t cn = bus_read_u32(kCoopCampaignVec + 8u);
    for (uint32_t i = 0; guest_ptr(cd) && i < cn && i < 16u; ++i) {
        const uint32_t c = bus_read_u32(cd + 4u * i);
        if (!guest_ptr(c)) continue;
        const uint32_t md = bus_read_u32(c + 0x10u);
        const uint32_t mn = bus_read_u32(c + 0x14u);
        for (uint32_t k = 0; guest_ptr(md) && k < mn && k < 64u; ++k)
            if (coop_mission_overlay(bus_read_u32(md + 4u * k)) == overlay) return (int)i;
    }
    return -1;
}

// TEST (LB_COOP_ENDLOG): the story screen's open 0x020B3324 (Thumb, r0 = the
// screen) selects the page [screen+0x210] through 0x020B2A7C.
extern "C" void coop_storyopen_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020B3324u);
    static const bool on = std::getenv("LB_COOP_ENDLOG") != nullptr;
    const uint32_t scr = g_cpu.R[0];
    if (on && guest_ptr(scr)) {
        std::fprintf(stderr, "[lb_coop_end] story screen open: screen %08X want page %08X, page %u, "
                     "last co-op overlay %d (campaign index %d), lr %08X\n", scr,
                     bus_read_u32(scr + 0x210u), bus_read_u8(scr + 0x40u), g_story.overlay,
                     g_story.overlay >= 0 ? coop_story_campaign_index(g_story.overlay) : -1,
                     g_cpu.R[14]);
        std::fflush(stderr);
    }
    if (original) original();
}

extern "C" void coop_heap_alloc_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020F9028u);
    coop_heap_option(g_cpu.R[0]);
    if (original) original();
}

extern "C" void coop_heap_resize_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020F9058u);
    coop_heap_option(g_cpu.R[0]);
    if (original) original();
}

extern "C" void coop_chop_player_order(void);   // lb_coop_hud.inc
extern "C" void coop_submit_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopSubmit);
    const uint32_t cmd = g_cpu.R[0];
    const uint32_t lr = g_cpu.R[14];
    // co-op fork (2026-12-09): an order from the game's own UI stops the
    // selected units chopping trees (lb_coop_hud.inc).
    if (guest_ptr(cmd) && coop_ui_site(lr, bus_read_u32(cmd + 0x0Cu))) coop_chop_player_order();
    // LB_COOP_APPLYLOG accounting: every UI move submitted, on either machine,
    // with its simulation tick. Applied moves on each machine must equal the
    // host's submitted plus the guest's admitted ones.
    static const bool applylog = std::getenv("LB_COOP_APPLYLOG") != nullptr;
    static const bool submitlog = std::getenv("LB_COOP_SUBMITLOG") != nullptr;
    if (submitlog && coop_story_active() && guest_ptr(cmd)) {   // TEST: every submit
        const uint32_t sim = bus_read_u32(0x021553D8u);
        const uint32_t sp = g_cpu.R[13];
        uint32_t up[8] = {};
        for (int i = 0; i < 8; ++i) up[i] = bus_read_u32(sp + 4u * (uint32_t)i);
        std::fprintf(stderr, "[lb_coop_sub] t %u type 0x%02X owner/serial %04X from %08X "
                     "stack %08X %08X %08X %08X %08X %08X %08X %08X\n",
                     guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u,
                     bus_read_u32(cmd + 0x0Cu), bus_read_u16(cmd + 0x10u), lr,
                     up[0], up[1], up[2], up[3], up[4], up[5], up[6], up[7]);
        // the command's first 0x40 bytes, for comparing two routes to one order
        char hex[3 * 0x40 + 1];
        int k = 0;
        for (uint32_t i = 0; i < 0x40u; ++i)
            k += std::snprintf(hex + k, sizeof hex - (size_t)k, "%02X", bus_read_u8(cmd + i));
        std::fprintf(stderr, "[lb_coop_sub]   bytes %s\n", hex);
        std::fflush(stderr);
    }
    if (applylog && coop_story_active() && guest_ptr(cmd) &&
        (bus_read_u16(cmd + 0x10u) & 0xFu) == 0u) {
        const CoopUiSite* s = coop_ui_site(lr, bus_read_u32(cmd + 0x0Cu));
        if (s && s->type == 0x17) {
            const uint32_t sim = bus_read_u32(0x021553D8u);
            std::fprintf(stderr, "[lb_coop_ui] t %u %s submits %s\n",
                         guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u,
                         lb_net_is_hosting_state() ? "host" : "guest", s->what);
            std::fflush(stderr);
        }
    }
    if (coop_story_active() && !lb_net_is_hosting_state() && guest_ptr(cmd) &&
        (bus_read_u16(cmd + 0x10u) & 0xFu) == 0u) {
        const uint32_t type = bus_read_u32(cmd + 0x0Cu);   // the type (cmd+4 is a list link)
        // Step 4: the guest's OWN orders travel (its station, bucket 3); the
        // map's and the script's team 0 commands, which the host also makes,
        // are still dropped here.
        const CoopUiSite* site = coop_guest_orders_mode() ? coop_ui_site(lr, type) : nullptr;
        // TEST AID: LB_TEST_COOP_ADMIT_AID=1 also admits the drive file's
        // `move` (submitted from the view update's carrier, 0x020DD709).
        static const CoopUiSite kAidMove = {0x020DD709u, 0x17u, "move (drive-file test aid)"};
        static const bool admit_aid = std::getenv("LB_TEST_COOP_ADMIT_AID") != nullptr;
        if (!site && admit_aid && coop_guest_orders_mode() && lr == kAidMove.lr && type == 0x17u)
            site = &kAidMove;
        // co-op fork: the HUD's sail-to-shore helper's own Move (the same carrier),
        // only while that order is in flight.
        static const CoopUiSite kShoreMove = {0x020DD709u, 0x17u, "move (sail to shore)"};
        if (!site && coop_guest_orders_mode() && lr == kShoreMove.lr && type == 0x17u && coop_shore_trusted())
            site = &kShoreMove;
        // co-op fork (2026-12-09): the HUD's "Chop trees" Attack (the same
        // carrier, type 0x0F), only while one of its orders is in flight.
        static const CoopUiSite kChopAttack = {0x020DD709u, 0x0Fu, "attack (chop trees)"};
        if (!site && coop_guest_orders_mode() && lr == kChopAttack.lr && type == 0x0Fu && coop_chop_trusted())
            site = &kChopAttack;
        // co-op fork (2026-12-09): the HUD's auto-repair (the same carrier,
        // type 0x1C), only while one of its orders is in flight.
        static const CoopUiSite kAutoRepair = {0x020DD709u, 0x1Cu, "repair (auto-repair)"};
        if (!site && coop_guest_orders_mode() && lr == kAutoRepair.lr && type == 0x1Cu && coop_repair_trusted())
            site = &kAutoRepair;
        if (site) {
            static unsigned admitted = 0;
            if (admitted++ < 32u) {
                std::fprintf(stderr, "[lb_coop_story] guest: own order admitted: %s (type 0x%02X, "
                             "serial %04X, from %08X; %u so far)\n", site->what, type,
                             bus_read_u16(cmd + 0x10u), lr, admitted);
                std::fflush(stderr);
            }
            if (original) original();
            return;
        }
        if (g_story.dropped++ < 32u) {
            std::fprintf(stderr, "[lb_coop_story] guest: dropped its own team 0 command, "
                         "class %08X type 0x%02X from %08X (%u so far)\n", bus_read_u32(cmd),
                         type, lr, g_story.dropped);
            std::fflush(stderr);
        }
        lb_override_return();
        return;
    }
    if (original) original();
}

// Receive (FUN_020F5168 case 3): each station's dataset block goes to the
// decoder 0x02082F38(slot = station index, ArrayU8*) at 0x020F56E0. Calls
// from the AI drain (other return addresses) are untouched.
//
// Route 1 (three teams or fewer): the guest's station (1) decodes in bucket 3
// instead of bucket 1, which belongs to the story's AI 1, on BOTH machines.
// The wire owner stays 0, so the orders still act on team 0.
//
// Route 2 (a team uses id 3; Sol, batch 13 Q2): bucket i's decoder state is
// its partly decoded command [P + 4i] and its byte array (an ArrayU8, 0x18
// bytes) at A + 0x18i, P and A read from the decoder's own literals
// (0x02082FD8, 0x02082FD0). The decoder appends the block to the array,
// decodes whole commands into ready queue i (0x02082FDC) and keeps a partial
// one. The guest gets its OWN partial pointer and array: bucket 0's two
// slots hold whichever stream decoded last, and before each receive-decode
// the right one is swapped in (plain memory: the other is kept here), with
// r0 = 0 for the guest. So the guest's fragments never mix with the host's,
// both finished streams go to queue 0 in station order (host, then guest),
// and bucket 3 stays the story team's. Only the decoder itself and its
// cleanup 0x02082FF4 touch these slots.
//
// The guest's array starts as bucket 0's descriptor with no buffer (data,
// count, capacity 0: the append's 0x020EE240 allocates). The cleanup
// (coop_decode_cleanup_override) frees it the native way: one extra native
// pass with the guest's state in bucket 0, then the host's.
constexpr uint32_t kCoopDecode = 0x02082F38u;           // ARM
constexpr uint32_t kCoopDecodeFromReceive = 0x020F56E4u;
constexpr uint32_t kCoopDecodeCleanup = 0x02082FF4u;    // ARM
constexpr uint32_t kCoopArrayDesc = 0x18u;

namespace {
struct CoopStream { uint32_t partial = 0; uint8_t desc[kCoopArrayDesc] = {}; };
struct CoopSwap {
    bool made = false;         // the guest has a stream this match
    bool guest_in = false;     // bucket 0's slots hold the guest's stream
    unsigned gen = 0;
    unsigned boot = 0;         // g_boot_gen when it was made: a reset (Ctrl+R) reloads
                               // guest RAM, so its pointers are then gone
    CoopStream away;           // whichever stream is NOT in bucket 0
    unsigned swaps = 0;
} g_swap;
uint32_t coop_slot_partial(void) { return bus_read_u32(0x02082FD8u); }   // bucket 0's
uint32_t coop_slot_array(void) { return bus_read_u32(0x02082FD0u); }
void coop_stream_read(CoopStream& s) {
    s.partial = bus_read_u32(coop_slot_partial());
    for (uint32_t i = 0; i < kCoopArrayDesc; ++i) s.desc[i] = bus_read_u8(coop_slot_array() + i);
}
void coop_stream_write(const CoopStream& s) {
    bus_write_u32(coop_slot_partial(), s.partial);
    for (uint32_t i = 0; i < kCoopArrayDesc; ++i) bus_write_u8(coop_slot_array() + i, s.desc[i]);
}
// Put the guest's (true) or the host's stream into bucket 0.
void coop_swap_to(bool guest) {
    if (!g_swap.made && guest) {               // the guest's first block this match
        g_swap.made = true;
        g_swap.guest_in = false;
        g_swap.gen = coop_gen();
        g_swap.boot = g_boot_gen;
        coop_stream_read(g_swap.away);         // bucket 0's descriptor, with no buffer:
        g_swap.away.partial = 0u;
        for (uint32_t off : {4u, 8u, 0xCu})    // data, count, capacity
            for (uint32_t i = 0; i < 4u; ++i) g_swap.away.desc[off + i] = 0u;
        std::fprintf(stderr, "[lb_coop_story] four teams: the guest's own decoder state "
                     "(bucket 0's slots: partial %08X, array %08X)\n",
                     coop_slot_partial(), coop_slot_array());
        std::fflush(stderr);
    }
    if (!g_swap.made || g_swap.guest_in == guest) return;
    CoopStream here;
    coop_stream_read(here);
    coop_stream_write(g_swap.away);
    g_swap.away = here;
    g_swap.guest_in = guest;
    ++g_swap.swaps;
}

// The cleanup's extra native pass (its own small chain: the pass returns
// into the overridden function itself, as the view update's carriers do).
// After the cleanup freed the guest's stream, the match is over: blocks that
// still arrive (the finish handshake keeps the link up) go to their native
// buckets, so no new guest stream is made that nothing would free.
unsigned g_swap_freed_gen = 0;
struct CoopCleanChain {
    int phase = 0;                             // 0 idle, 1 issued, 2 running the pass
    uint32_t r[4] = {}, r12 = 0, lr = 0, sp = 0, sp_call = 0;
} g_clean;
}  // namespace

extern "C" void coop_decode_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopDecode);
    if (g_swap.made && g_swap.gen != coop_gen()) {   // a new match without the cleanup
        std::fprintf(stderr, "[lb_coop_story] four teams: the last match's guest decoder state "
                     "was not cleaned up (%s in bucket 0); forgetting it\n",
                     g_swap.guest_in ? "the guest's" : "the host's");
        std::fflush(stderr);
        g_swap = CoopSwap{};
    }
    const int route = g_cpu.R[14] == kCoopDecodeFromReceive ? coop_guest_orders_route() : 0;
    if (route) {
        static unsigned logged = 0;
        const uint32_t slot = g_cpu.R[0];
        static const bool cmdlog = std::getenv("LB_COOP_CMDLOG") != nullptr;
        if (cmdlog) {   // every received block: the tick and the station it came from
            const uint32_t sim = bus_read_u32(0x021553D8u);
            std::fprintf(stderr, "[lb_coop_cmd] t %u decode station %u\n",
                         guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u, slot);
        }
        if (logged < 8u) {
            ++logged;
            std::fprintf(stderr, "[lb_coop_story] receive: station %u's block -> bucket %u%s\n",
                         slot, slot == 1u ? (route == 1 ? 3u : 0u) : slot,
                         slot == 1u && route == 2 ? " (the guest's own state)" : "");
            std::fflush(stderr);
        }
        if (route == 1 && slot == 1u) g_cpu.R[0] = 3u;
        if (route == 2 && slot <= 1u && g_swap_freed_gen != coop_gen()) {
            coop_swap_to(slot == 1u);
            g_cpu.R[0] = 0u;
        }
    } else if (g_swap.guest_in && g_cpu.R[0] == 0u) {
        coop_swap_to(false);                   // any other bucket-0 decode is the host's
    }
    if (original) original();
}

// The decoder cleanup 0x02082FF4 (ARM; callers 0x02083464, 0x02083548,
// 0x020835A8) empties the four buckets: their ready queues, partial
// commands (vtable +4) and arrays (0x020EE07C). With a guest stream this
// match: install it in bucket 0 and run one native pass (frees it), then the
// host's stream and the original (frees the host's; the rest is empty by then).
extern "C" void coop_decode_cleanup_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopDecodeCleanup);
    if (g_clean.phase == 1 && g_cpu.R[13] == g_clean.sp_call) {   // the pass's own entry
        g_clean.phase = 2;
        if (original) original();
        return;
    }
    if (g_clean.phase == 2 && g_cpu.R[13] == g_clean.sp_call) {   // the pass came back
        g_clean.phase = 0;
        g_swap.guest_in = true;                // what is in bucket 0 now is the freed guest's
        coop_swap_to(false);                   // the host's back
        std::fprintf(stderr, "[lb_coop_story] four teams: the guest's decoder state freed "
                     "(%u swaps this match)\n", g_swap.swaps);
        std::fflush(stderr);
        g_swap_freed_gen = g_swap.gen;         // the stream's own match, not a newer one
        g_swap = CoopSwap{};
        for (int i = 0; i < 4; ++i) g_cpu.R[i] = g_clean.r[i];
        g_cpu.R[12] = g_clean.r12;
        g_cpu.R[14] = g_clean.lr;
        g_cpu.R[13] = g_clean.sp;
        if (original) original();
        return;
    }
    if (g_clean.phase == 0 && g_swap.made && g_swap.boot != g_boot_gen) {
        // Sol batch 19 Q1: after a reset its pointers are not this boot's.
        std::fprintf(stderr, "[lb_coop_story] four teams: a guest decoder state from before "
                     "a reset; forgetting it without touching memory\n");
        std::fflush(stderr);
        g_swap = CoopSwap{};
    }
    if (g_clean.phase == 0 && g_swap.made) {   // this boot's (this match's, or a stale one
        coop_swap_to(true);                    // whose allocation is still valid): free it
        g_clean.phase = 1;
        for (int i = 0; i < 4; ++i) g_clean.r[i] = g_cpu.R[i];
        g_clean.r12 = g_cpu.R[12];
        g_clean.lr = g_cpu.R[14];
        g_clean.sp = g_cpu.R[13];
        g_clean.sp_call = (g_clean.sp - 0x40u) & ~7u;
        g_cpu.R[13] = g_clean.sp_call;
        g_cpu.R[14] = kCoopDecodeCleanup;      // ARM: the pass returns into this function
        g_cpu.R[15] = kCoopDecodeCleanup;
        runtime_dispatch_with_exchange(kCoopDecodeCleanup);
        return;
    }
    if (original) original();
}

// Diagnostic: what stage 4 of the CreateGameEvent sees in a co-op story.
// FUN_0208AF38 (Thumb, the AI module's event handler; r1 = the event, type at
// +0xC, 0xD = CreateGameEvent) hands it to FUN_0208AF58, whose stage-4 branch
// (event+0x104 == 4) builds an AI for every slot whose player id
// (FUN_0200A008: event+0x54+4*slot) is >= 1 -- when mode (event+0x20) is 0,
// or mode 1 with the online byte (event+0x1C) clear.
extern "C" void coop_story_note_ai_event(uint32_t ev) {
    if (!coop_story_active() || !guest_ptr(ev)) return;
    if (bus_read_u32(ev + 0xCu) != 0xDu) return;
    const uint32_t stage = bus_read_u32(ev + 0x104u);
    static uint32_t last = 0xFFFFFFFFu;
    static unsigned last_gen = 0;
    if (last_gen != coop_gen()) { last_gen = coop_gen(); last = 0xFFFFFFFFu; }
    if (stage == last) return;
    last = stage;
    std::fprintf(stderr, "[lb_coop_story] CreateGameEvent stage %u: mode %u online %u ids %d %d %d %d; "
                 "AI list %d\n", stage, bus_read_u32(ev + 0x20u), bus_read_u8(ev + 0x1Cu),
                 (int)bus_read_u32(ev + 0x54u), (int)bus_read_u32(ev + 0x58u),
                 (int)bus_read_u32(ev + 0x5Cu), (int)bus_read_u32(ev + 0x60u),
                 guest_ptr(bus_read_u32(kCoopAiList)) ? (int)bus_read_u32(bus_read_u32(kCoopAiList) + 8u) : -1);
    std::fflush(stderr);
}

// Diagnostic (LB_COOP_APPLYLOG=1): every Move the simulation APPLIES, on every
// machine -- the type-0x17 handler 0x020848AC (ARM, dispatched at 0x02083AF0,
// Sol's trace), r0 = the command. Logged with the simulation tick and the
// command's owner/serial halfword (+0x10: owner in the low nibble, the issuing
// process's counter above it). Two machines must apply the same list, and the
// guest's admitted serials must be in it: then each guest order arrived, once,
// on both.
constexpr uint32_t kCoopMoveApply = 0x020848ACu;        // ARM
// (Corrected 2026-11-20, Sol batch 10: the dispatcher at 0x02083AF0 passes
// r0 = Simulation, r1 = the MoveEntitiesCommand. The first version read r0.)
namespace {
uint32_t coop_tick_now(void) {
    const uint32_t sim = bus_read_u32(0x021553D8u);
    return guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u;
}
bool coop_cmdlog(void) {
    static const bool on = std::getenv("LB_COOP_CMDLOG") != nullptr;
    return on && coop_story_active();
}
}  // namespace

extern "C" void coop_move_apply_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopMoveApply);
    static const bool on = std::getenv("LB_COOP_APPLYLOG") != nullptr;
    const uint32_t cmd = g_cpu.R[1];
    if ((on || coop_cmdlog()) && coop_story_active() && guest_ptr(cmd)) {
        // The decoded command's bytes, so both machines' copies can be diffed.
        char hex[3 * 0x40 + 1];
        int k = 0;
        for (uint32_t i = 0; i < 0x40u; ++i)
            k += std::snprintf(hex + k, sizeof hex - (size_t)k, "%02X", bus_read_u8(cmd + i));
        std::fprintf(stderr, "[lb_coop_apply] t %u move owner/serial %04X bytes %s\n",
                     coop_tick_now(), bus_read_u16(cmd + 0x10u), hex);
        std::fflush(stderr);
    }
    if (original) original();
}

// LB_COOP_CMDLOG: every write of a unit's pending command (0x0205A03C, ARM:
// r0 = entity, r1 = the new command), with the tick, the unit's handle, the
// command's class and the caller -- the boundary Sol asked to compare.
constexpr uint32_t kCoopSetPending = 0x0205A03Cu;
extern "C" void coop_set_pending_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopSetPending);
    if (coop_cmdlog()) {
        const uint32_t e = g_cpu.R[0], c = g_cpu.R[1];
        std::fprintf(stderr, "[lb_coop_cmd] t %u pending ent %02X%02X <- %08X from %08X\n",
                     coop_tick_now(), guest_ptr(e) ? bus_read_u8(e + 0xDDu) : 0u,
                     guest_ptr(e) ? bus_read_u8(e + 0xDCu) : 0u,
                     guest_ptr(c) ? bus_read_u32(c) : 0u, g_cpu.R[14]);
        std::fflush(stderr);
    }
    if (original) original();
}

// ---- The win counts for both players (owner's decision, ROADMAP.md) ---------
//
// The online result path never marked the story mission complete, so neither
// peer's save recorded ov19's win (Sol, batch 6: the completion bit, record 0
// byte 0x42 & 0x40, stayed clear in both). Sol's plan (batch 7,
// COOP_ORDERS_AND_PROGRESS.md "Save the result to both local profiles"):
//
//  1. LATCH. 0x02086864 (ARM, LR 0x0208685C) is the native team-result event,
//     entered right after 0x02086854 stored the result in Team+0x9C; r0 = the
//     team. For the story's human team (player id +0x10 == 0) the result is
//     latched for this story. Win = 2 or 4.
//  2. COMMIT. 0x020A8630 (Thumb, LR 0x020A6E33) is stage 9's native progress
//     commit. It reads the local result slot ([0x021571A4+0x14]), its rank
//     ([0x0215720C + 0xA4*slot]) and the win flag ([0x02157484+0x14]), then
//     either commits (0x020EB2FC, 0x020EB8F4) or rolls back (0x020EB8D8)
//     the unlock snapshot. BOTH branches then call SaveGame(1) via 0x0204FA6C,
//     which rebuilds the campaign bits from every mission's completion byte
//     (+0x15F). So, on a latched win, the story mission's byte is set here the
//     way its own v03 does (0x0204061C: strb 1, [mission+0x15F]; checked to
//     be this mission's v03), before the original runs. Each peer saves into
//     its OWN selected profile; nothing is sent between machines.
//
// Keyed to the story (g_story, this boot generation), not to the online byte,
// which teardown may already have cleared. A loss, a retry or a disconnect
// latches no win and marks nothing.
constexpr uint32_t kCoopTeamResult = 0x02086864u;          // ARM
constexpr uint32_t kCoopTeamResultFromSetter = 0x0208685Cu;
constexpr uint32_t kCoopProgressCommit = 0x020A8630u;      // Thumb
constexpr uint32_t kCoopProgressCommitFromStage9 = 0x020A6E32u | 1u;
constexpr uint32_t kCoopMissionV03 = 0x0204061Cu | 1u;     // sets +0x15F

namespace {
struct CoopResult { unsigned gen = 0; bool have = false; uint32_t result = 0; };
CoopResult g_coop_result;
bool coop_story_this_gen(void) { return g_story.active && g_story.gen == coop_gen(); }
}  // namespace

extern "C" void coop_team_result_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopTeamResult);
    const uint32_t team = g_cpu.R[0];
    if (g_cpu.R[14] == kCoopTeamResultFromSetter && coop_story_this_gen() && guest_ptr(team) &&
        bus_read_u32(team + 0x10u) == 0u) {
        g_coop_result.gen = coop_gen();
        g_coop_result.have = true;
        g_coop_result.result = bus_read_u32(team + 0x9Cu);
        std::fprintf(stderr, "[lb_coop_win] team 0's result is %u (%s)\n", g_coop_result.result,
                     g_coop_result.result == 2u || g_coop_result.result == 4u ? "a win" : "not a win");
        std::fflush(stderr);
    }
    if (original) original();
}

extern "C" void coop_progress_commit_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopProgressCommit);
    if (g_cpu.R[14] == kCoopProgressCommitFromStage9 && coop_story_this_gen()) {
        // The mission object as the campaign list holds it NOW -- what the
        // save walks. 2026-11-21, a second match in one session: the start's
        // pointer failed the v03 check at the host's commit (its object had
        // been replaced), so the mission was not marked. Look it up again.
        const uint32_t m0 = g_story.mission;
        const uint32_t found = g_story.overlay >= 0 ? coop_find_story_mission(g_story.overlay) : 0u;
        const uint32_t m = found ? found : m0;
        if (m != m0) {
            const uint32_t vt0 = guest_ptr(m0) ? bus_read_u32(m0) : 0u;
            std::fprintf(stderr, "[lb_coop_win] the campaign list now holds overlay %d at %08X (the "
                         "start's %08X reads vt %08X, active mission %08X)\n", g_story.overlay, m, m0,
                         vt0, bus_read_u32(0x02154078u + 8u));
        }
        const uint32_t slot = bus_read_u8(0x021571A4u + 0x14u);
        const uint32_t rank = bus_read_u8(0x0215720Cu + 0xA4u * slot);
        const uint32_t winflag = bus_read_u8(0x02157484u + 0x14u);
        const bool win = g_coop_result.have && g_coop_result.gen == coop_gen() &&
                         (g_coop_result.result == 2u || g_coop_result.result == 4u);
        const uint32_t vt = guest_ptr(m) ? bus_read_u32(m) : 0u;
        const bool v03_ok = guest_ptr(vt) && bus_read_u32(vt + 3u * 4u) == kCoopMissionV03;
        const uint32_t before = guest_ptr(m) ? bus_read_u8(m + 0x15Fu) : 0xFFu;
        std::fprintf(stderr, "[lb_coop_win] progress commit (%s, kind %u, ctx+0x74 %u): slot %u rank %u win flag %u, "
                     "latched %s, mission %08X complete byte %u, v03 %s -> the native %s branch\n",
                     g_story.host ? "host" : "guest", bus_read_u32(0x021571A4u),
                     bus_read_u8(kCoopCtx + 0x74u), slot, rank, winflag,
                     g_coop_result.have ? (win ? "WIN" : "no win") : "nothing", m, before,
                     v03_ok ? "verified" : "UNEXPECTED", rank == 1u && winflag ? "commit" : "rollback");
        if (win && v03_ok && before == 0u) {
            bus_write_u8(m + 0x15Fu, 1u);
            std::fprintf(stderr, "[lb_coop_win] mission %08X marked complete for this player's save\n", m);
        }
        std::fflush(stderr);
    }
    if (original) original();
}

// ---- Finishing a co-op story after the win (Sol, batch 8,
// COOP_POST_VICTORY_FLOW.md) --------------------------------------------------
//
// Online, the story-win PauseMenu ("Explore Mode", Explore / Finish) never
// takes input: the online result branch 0x020DA0C2 sets WorldView+0x22D, and
// both its input handlers (0x020D6B3C, 0x020D6AA4) return early on it. Offline,
// Finish calls the native teardown 0x020A2334(ctx) (from 0x020D6C38), which
// runs DestroyGameEvent: stage 3 result data, stage 9 the progress commit
// (0x020A8630, where coop_progress_commit_override marks the mission) and
// SaveGame(1), stage 10 CampaignScore when the result kind is 4.
//
// So, once THIS peer has latched team 0's win, it starts that same teardown by
// itself, once, 90 frames later (before the 5-second win callbacks), as a
// chain of one guest call returning into the view update (carrier 9 of
// g_aic, like the kill-team test aid). Both peers latch the win at the same
// simulation tick (lockstep), so each starts its teardown within a moment of
// the other. FIRST PROTOTYPE: there is no finish handshake yet (Sol's step 1),
// so a peer that is much slower could be stranded; the logs will show it.
// Wins only: a defeat keeps the native behaviour for now.
constexpr uint32_t kCoopTeardown = 0x020A2334u | 1u;      // Thumb: (ctx)
constexpr int kCoopCarrierFinish = 9;
constexpr int kCoopCarrierTestWin = 10;
constexpr uint32_t kCoopTeamResultSet = 0x02086770u;       // ARM: (team, result)
constexpr uint32_t kCoopTeamVec = 0x0215540Cu;             // -> teams: data +8, count +0xC
constexpr uint32_t kCoopPauseLinkEvent = 0x020D65C0u;      // Thumb: PauseMenu listener (this, event)

namespace {
bool coop_win_latched(void) {
    return coop_story_this_gen() && g_coop_result.have && g_coop_result.gen == coop_gen() &&
           (g_coop_result.result == 2u || g_coop_result.result == 4u);
}
// The partner left after the win, in boot generation g_coop_finish_now_gen.
// A flag of its own: generation 0 is the first match after a launch.
bool g_coop_finish_now = false;
unsigned g_coop_finish_now_gen = 0;
bool coop_partner_left_after_win(void) {
    return g_coop_finish_now && g_coop_finish_now_gen == coop_gen();
}
unsigned coop_env_frames(const char* name, unsigned dflt) {
    const char* v = std::getenv(name);
    return v && *v ? (unsigned)std::strtoul(v, nullptr, 10) : dflt;
}

// THE FINISH HANDSHAKE (Sol, batches 9 and 10). Neither peer may leave before
// the other has latched the win: the leaver's teardown closes the link, and a
// peer that has not latched it then takes the native aborted exit. So, once
// a peer latches the win, it says so -- "LBF1" inside the chat datagram type
// (LBCH, as LBK1 rides it; lb_chat.cpp), every 250 ms -- and starts its
// teardown only when the partner has said the same (or the partner left, or
// a time limit passed). The messages travel BEFORE either teardown, while
// both sessions are fully live, which avoids the transport lifetime question
// of Sol's batch 10: hearing the partner's LBF1 proves the partner latched,
// and a partner that latched finishes by itself when this peer leaves
// (coop_pause_link_event_override). A lost LBF1 only costs the time limit.
//
//   "LBF1" [u8 version 1] [u32 match key: the story seed both peers share]
//          [u8 the latched team-0 result]
//
// Network thread <-> emulation thread: only these atomics are shared.
std::atomic<bool> g_fin_send_on{false};
std::atomic<uint32_t> g_fin_send_key{0}, g_fin_send_result{0};
std::atomic<bool> g_fin_heard{false};
std::atomic<uint32_t> g_fin_heard_key{0}, g_fin_heard_result{0};
// How many LBF1 this peer has actually sent for the current win: a peer
// leaves only after a few, so the partner hears it even when the partner's
// own message arrived first (2026-11-20 test: the guest heard the host and
// left before sending one, and the host waited out its time limit).
std::atomic<unsigned> g_fin_sent{0};
constexpr unsigned kFinMinSent = 3u;
// The host-level link (lb_vwh.cpp) saw the partner leave: a count, compared
// with its value when the win latched, so a leave before the win (an abort)
// never counts. Independent of the native menus, which a test win does not
// open (the PauseMenu listener below only exists on Explore Mode).
std::atomic<unsigned> g_fin_link_left{0};
}  // namespace

extern "C" void lb_coop_partner_left(void) { g_fin_link_left.fetch_add(1); }

extern "C" int lb_coop_finish_outgoing(unsigned char* buf, int cap) {
    if (!buf || cap < 10 || !g_fin_send_on.load()) return 0;
    static std::chrono::steady_clock::time_point last{};
    const auto now = std::chrono::steady_clock::now();
    if (now - last < std::chrono::milliseconds(250)) return 0;
    last = now;
    // TEST AID: LB_TEST_COOP_DROPWON=<n> drops this peer's first n messages.
    static unsigned dropped = 0;
    static const unsigned drop = coop_env_frames("LB_TEST_COOP_DROPWON", 0u);
    if (dropped < drop) { ++dropped; return 0; }
    const uint32_t key = g_fin_send_key.load();
    std::memcpy(buf, "LBF1", 4);
    buf[4] = 1;
    for (int i = 0; i < 4; ++i) buf[5 + i] = (unsigned char)(key >> (8 * i));
    buf[9] = (unsigned char)g_fin_send_result.load();
    g_fin_sent.fetch_add(1);
    return 10;
}

extern "C" void lb_coop_finish_incoming(const unsigned char* buf, int len, unsigned int sender) {
    (void)sender;
    if (!buf || len < 10 || buf[4] != 1) return;
    uint32_t key = 0;
    for (int i = 0; i < 4; ++i) key |= (uint32_t)buf[5 + i] << (8 * i);
    g_fin_heard_key.store(key);
    g_fin_heard_result.store(buf[9]);
    g_fin_heard.store(true);
}

// THE PARTNER LEAVES AFTER THE WIN (2026-11-20, the first online playtest).
// The guest's teardown closed the link about 8 s after the win, before the
// host's 300-frame start. On the host, the online PauseMenu (Explore Mode) took
// the link event: its listener 0x020D65C0 handles event 4 (WiFiError) and 0xB
// (WiFiClientDropped) by setting the abort flag 0x02157484+8, possibly calling
// the teardown 0x020A2334 itself (0x020D666A..76, unless 0x021581A7), and
// setting WorldView+0x22E -- an ABORTED exit, which commits no progress. The
// host sat on Explore Mode with no win saved. (WorldView's own handler
// 0x020D9E0C only sets +0x22E while its layout is inactive, as under the menu.)
//
// After a latched co-op win that exit is wrong for either peer: the partner's
// leaving means its own teardown is under way. So the listener is declined for
// those two events, and this peer's win teardown starts at once.
extern "C" void coop_pause_link_event_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopPauseLinkEvent);
    const uint32_t ev = g_cpu.R[1];
    const uint32_t code = guest_ptr(ev) ? bus_read_u32(ev + 0xCu) : 0u;
    if ((code == 4u || code == 0xBu) && coop_win_latched()) {
        const bool first = !coop_partner_left_after_win();
        g_coop_finish_now = true;
        g_coop_finish_now_gen = coop_gen();
        if (first) {
            std::fprintf(stderr, "[lb_coop_win] %s: link event %u after the win; the menu's "
                         "aborted exit declined, this peer's win teardown starts now\n",
                         g_story.host ? "host" : "guest", code);
            std::fflush(stderr);
        }
        lb_override_return();
        return;
    }
    if (original) original();
}

extern "C" int coop_finish_step(void (*original)(void)) {
    static unsigned gen = 0, frames = 0, gen_said = 0;
    static bool done = false, test_won = false;
    if (gen != coop_gen()) { gen = coop_gen(); frames = 0; done = false; test_won = false; }
    if (g_aic.active && (g_aic.carrier == kCoopCarrierFinish || g_aic.carrier == kCoopCarrierTestWin)) {
        if (g_cpu.R[13] != g_aic.sp_call) return 0;
        if (g_aic.qi < g_aic.qn) { aic_issue(kViewUpdate); return 1; }
        const bool fin = g_aic.carrier == kCoopCarrierFinish;
        aic_finish(original);
        std::fprintf(stderr, fin ? "[lb_coop_win] native teardown returned\n"
                                 : "[lb_coop_win] TEST: team results set\n");
        std::fflush(stderr);
        return 1;
    }
    // TEST AID: LB_TEST_COOP_WIN=<tick> ends the co-op story in a win at that
    // simulation tick, through the native team-result setter: teams 1.. lose
    // (3), team 0 wins (2; the setter makes it 4 for the local team). Runs from
    // the view update, so the peers may set it a frame apart; for testing the
    // finish only.
    // LB_TEST_COOP_LOSE=<tick> instead sets only team 0's result to 3 (lost),
    // so the native defeat runs (the loss path, ROADMAP step 7).
    static const unsigned lose_tick = coop_env_frames("LB_TEST_COOP_LOSE", 0u);
    static const unsigned test_tick = lose_tick ? lose_tick : coop_env_frames("LB_TEST_COOP_WIN", 0u);
    if (test_tick && !test_won && !g_aic.active && coop_story_this_gen()) {
        const uint32_t sim = bus_read_u32(0x021553D8u);
        const uint32_t tick = guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u;
        const uint32_t vec = bus_read_u32(kCoopTeamVec);
        if (tick >= test_tick && guest_ptr(vec)) {
            test_won = true;
            const uint32_t arr = bus_read_u32(vec + 8u);
            const uint32_t n = bus_read_u32(vec + 0xCu);
            g_aic.qn = 0;
            for (uint32_t i = 1; !lose_tick && i < n && i < 8 && guest_ptr(arr); ++i) {
                const uint32_t t = bus_read_u32(arr + i * 4u);
                if (guest_ptr(t)) g_aic.q[g_aic.qn++] = {kCoopTeamResultSet, {t, 3u, 0u, 0u}};
            }
            const uint32_t t0 = guest_ptr(arr) ? bus_read_u32(arr) : 0u;
            if (guest_ptr(t0)) g_aic.q[g_aic.qn++] = {kCoopTeamResultSet, {t0, lose_tick ? 3u : 2u, 0u, 0u}};
            std::fprintf(stderr, "[lb_coop_win] TEST: ending the story in a %s at tick %u (%d calls)\n",
                         lose_tick ? "loss" : "win", tick, g_aic.qn);
            std::fflush(stderr);
            if (g_aic.qn) {
                aic_begin(kCoopCarrierTestWin);
                aic_issue(kViewUpdate);
                return 1;
            }
        }
    }
    static bool said = false, heard_logged = false;
    static unsigned left_at_win = 0;
    if (gen_said != coop_gen()) {   // a new match: say nothing until its own win
        gen_said = coop_gen(); said = false; heard_logged = false;
        g_fin_send_on.store(false);
    }
    const bool win = coop_win_latched();
    if (done || !win || g_aic.active) return 0;
    if (!said) {
        said = true;
        left_at_win = g_fin_link_left.load();
        g_fin_sent.store(0);
        g_fin_send_key.store(g_story.seed);
        g_fin_send_result.store(g_coop_result.result);
        g_fin_send_on.store(true);
        std::fprintf(stderr, "[lb_coop_win] %s: telling the partner about the win (key %08X), "
                     "every 250 ms\n", g_story.host ? "host" : "guest", g_story.seed);
        std::fflush(stderr);
    }
    // WHEN TO START (the finish handshake above): not before `min_frames`
    // (the win banner shows first), then as soon as the partner has said it
    // latched the win too, or has left (coop_pause_link_event_override); at
    // the latest after the time limit, which falls back to the order that is
    // safe without messages -- the guest first (the host simulates every turn
    // before the guest does, so the host has latched any win the guest has),
    // the host after. LB_TEST_COOP_FINISH_HOST / _GUEST (frames) replace the
    // two limits, a test aid to choose who leaves first.
    static const unsigned min_frames = 30u;
    static const unsigned host_frames = coop_env_frames("LB_TEST_COOP_FINISH_HOST", 1200u);
    static const unsigned guest_frames = coop_env_frames("LB_TEST_COOP_FINISH_GUEST", 600u);
    const bool now = coop_partner_left_after_win() || g_fin_link_left.load() != left_at_win;
    const bool heard = g_fin_heard.load() && g_fin_heard_key.load() == g_story.seed;
    if (heard && !heard_logged) {
        heard_logged = true;
        const uint32_t r = g_fin_heard_result.load();
        std::fprintf(stderr, "[lb_coop_win] %s: the partner latched the win too (result %u)%s\n",
                     g_story.host ? "host" : "guest", r,
                     r == 2u || r == 4u ? "" : " -- NOT A WIN on the partner");
        std::fflush(stderr);
    }
    ++frames;
    const unsigned limit = g_story.host ? host_frames : guest_frames;
    const bool agreed = heard && g_fin_sent.load() >= kFinMinSent;
    if (frames < limit && !(frames >= min_frames && (agreed || now))) return 0;
    done = true;
    std::fprintf(stderr, "[lb_coop_win] %s: starting the native story teardown 0x020A2334 "
                 "(online byte %u, ctx+0x74 %u, result kind %u, abort flag %u) after %u frames, %s\n",
                 g_story.host ? "host" : "guest", bus_read_u8(kCoopCtx + 0x70u),
                 bus_read_u8(kCoopCtx + 0x74u), bus_read_u32(0x021571A4u),
                 bus_read_u8(0x02157484u + 8u), frames,
                 now ? "the partner having left" : heard ? "the partner having latched the win"
                                                         : "the TIME LIMIT (no word from the partner)");
    std::fflush(stderr);
    g_aic.qn = 0;
    g_aic.q[g_aic.qn++] = {kCoopTeardown, {kCoopCtx, 0u, 0u, 0u}};
    aic_begin(kCoopCarrierFinish);
    aic_issue(kViewUpdate);
    return 1;
}

// LOADING IN LOCKSTEP (lb_vwh.cpp asks, once per WH_StepDS).
//
// THE FAULT (2026-11-20, a resize test with host Move orders). Both machines
// consumed the same datasets in the same order -- every Move and every empty
// block on the same release number -- but the simulation's first tick came
// after release 57 on the host and 62 on the guest, so every human order ran
// five ticks earlier in the guest's world than in the host's. The
// CreateGameEvent stages advance once per frame, not once per dataset: stages
// 0..13 took the same releases on both, then the host ran stages 14..17 inside
// one release while the guest was stalled (its window resized). A frame whose
// step finds no dataset still runs the stage machine.
//
// THE FIX. From the co-op story's start until the simulation's first tick, a
// step waits for its dataset instead of returning without one, so every
// loading frame consumes exactly one dataset on every machine and loading ends
// on the same release everywhere. In the match itself a stalled frame does
// not advance the simulation (the same log: the 5-tick offset stayed constant
// through four depth raises), so nothing changes there.
// LB_COOP_STRICTLOAD=0 turns it off.
extern "C" int coop_story_loading_lockstep(void) {
    static const bool off = [] {
        const char* v = std::getenv("LB_COOP_STRICTLOAD");
        return v && v[0] == '0';
    }();
    if (off || !coop_story_active()) return 0;
    const uint32_t sim = bus_read_u32(0x021553D8u);
    return (!guest_ptr(sim) || bus_read_u32(sim + 0x8B4u) == 0u) ? 1 : 0;
}

// ---- "Play together" on a story briefing (ROADMAP step 7; Sol, batch 12) ---
//
// Briefing Play (0x020B01D4, widget 0x146) calls the offline start
// 0x020B05E4(briefing) at 0x020B0208. Called from there, the start is
// declined and the native QuickDialog asks first, built exactly as the
// PauseMenu's Quit question (0x020D6C3E):
//
//   0x020AE174(desc, parent, 0xFFFF)   descriptor on the stack; +0x18 the message SID
//   0x020AE208(desc, label, default, flags)  one per button, in order
//   0x020AE22C(desc, callback)         the result callback (context = parent)
//   0x020AE304(desc) -> the dialog     open; then 0x020F187C on desc+0x3C, +0x2C
//
// Message "Play" (LOC 0x93), buttons "Multiplayer" (0x1F, choice 0) and
// "Single Player" (0x1E, choice 1, the default): the game has no "Play together" text of its own.
// The callback address is the PauseMenu Quit callback 0x020D6D19, overridden
// below: for OUR dialog (event+0x20) it handles the choice (event+0x24, from
// 0); for any other it is the native one.
//
//   Single Player: close the dialog (0x020AE824) and run the offline start.
//   Multiplayer:   arm this briefing's mission (its overlay; coop_story_want)
//                  and go hosting as Multiplayer -> Host does (0x020BFCFE):
//                  0x020F6520(), byte 0x0215B7A2 = 0, 0x020C454C(1, 0,
//                  parent = the briefing): the faction select, with the
//                  briefing as the screen Back returns to.
//
// Each step is a guest call returning into the overridden function itself
// (the view update's carrier pattern), on a stack area well below the
// caller's frame. LB_COOP_PLAYTOGETHER=0 keeps the stock Play.
constexpr uint32_t kBriefingPlayStart = 0x020B05E4u;         // Thumb (briefing)
constexpr uint32_t kBriefingPlayFrom = 0x020B020Cu | 1u;     // its call's return
constexpr uint32_t kQuickDialogCb = 0x020D6D18u;             // Thumb (ctx, event)
namespace {
struct UiChain {
    bool active = false;
    uint32_t self = 0;                   // the overridden function the steps return into
    int kind = 0;                        // 1 build the dialog, 2 alone, 3 together (direct),
                                         // 4 the lobby's Start, 5 network ready, 6 together (old route)
    uint32_t r[4] = {0, 0, 0, 0}, r12 = 0, lr = 0, sp = 0, sp_call = 0;
    AiGCall q[12];
    int qn = 0, qi = 0;
    uint32_t desc = 0, briefing = 0;
} g_ui;
uint32_t g_ui_dialog = 0, g_ui_briefing = 0;   // the open question, and its briefing

// DIRECT HOSTING (Sol, batch 13 section 3): from the briefing straight to the
// HostLobby, without the faction select / SkirmishSetup screens, as
// SkirmishSetup's Continue does it (0x020C74CE..0x020C74F4): flag
// 0x02157ADC = 1, an event-8 listener (0x02009A3C(bus, 8, 0x020C6E01, ctx),
// stack args "file" 0x0214DA9C and line 0x1F1), byte 0x0215B7A0 = 0,
// 0x020F5FC0(2, 0). Its event-8 handler 0x020C6E00 is overridden for our
// context (the briefing): unsubscribe, 0x020F5DA8(carrier), 0x020B9EAC(
// carrier, briefing) -- WITHOUT the stock lobby+0x18 = 0x2A, so Back returns
// to the briefing. The carrier is the registered multiplayer mission with
// key 0x4DA (mp01), options as its constructor sets them.
// LB_COOP_DIRECTHOST=0 keeps the faction select route.
struct HostPend { bool on = false; uint32_t ctx = 0, carrier = 0, handle = 0; } g_pend;
uint32_t coop_find_carrier(void) {
    const uint32_t data = bus_read_u32(0x021540ECu);
    const uint32_t n = bus_read_u32(0x021540F0u);
    for (uint32_t i = 0; guest_ptr(data) && i < n && i < 64u; ++i) {
        const uint32_t m = bus_read_u32(data + 4u * i);
        if (guest_ptr(m) && bus_read_u32(m + 0xF0u) == 0x4DAu) return m;
    }
    return 0u;
}

void ui_begin(uint32_t self, int kind) {
    g_ui.active = true;
    g_ui.self = self;
    g_ui.kind = kind;
    g_ui.qi = 0;
    for (int i = 0; i < 4; ++i) g_ui.r[i] = g_cpu.R[i];
    g_ui.r12 = g_cpu.R[12];
    g_ui.lr = g_cpu.R[14];
    g_ui.sp = g_cpu.R[13];
    g_ui.desc = (g_ui.sp - 0x100u) & ~7u;       // the dialog descriptor (< 0x60 bytes)
    g_ui.sp_call = (g_ui.sp - 0x180u) & ~7u;    // the steps' own stack, below it
}
void ui_issue(void) {
    const AiGCall& c = g_ui.q[g_ui.qi++];
    for (int i = 0; i < 4; ++i) g_cpu.R[i] = c.a[i];
    g_cpu.R[13] = g_ui.sp_call;
    g_cpu.R[14] = g_ui.self | 1u;
    g_cpu.R[15] = c.fn;
    runtime_dispatch_with_exchange(c.fn);
}
// The registers as they were; then return to the caller without the
// original function (a declined call, lb_override_return).
void ui_return(void) {
    g_ui.active = false;
    for (int i = 0; i < 4; ++i) g_cpu.R[i] = g_ui.r[i];
    g_cpu.R[12] = g_ui.r12;
    g_cpu.R[14] = g_ui.lr;
    g_cpu.R[13] = g_ui.sp;
    lb_override_return();
}
// One step came back (what it returned is in R0). True when the chain ended.
bool ui_step(void) {
    const int done = g_ui.qi;   // the steps finished so far
    if (g_ui.kind == 1 && done == 1)   // after 0x020AE174: the message
        bus_write_u16(g_ui.desc + 0x18u, 0x93u);
    if (g_ui.kind == 1 && done == 5) {   // after 0x020AE304: the dialog
        g_ui_dialog = g_cpu.R[0];
        g_ui_briefing = g_ui.briefing;
        std::fprintf(stderr, "[lb_coop_ui] briefing Play: asked alone/together (dialog %08X)\n",
                     g_ui_dialog);
        std::fflush(stderr);
    }
    if ((g_ui.kind == 3 || g_ui.kind == 6) && done == 2)   // after 0x020F6520, as the Host button does
        bus_write_u8(0x0215B7A2u, 0u);
    if (g_ui.kind == 3 && done == 2) {   // the carrier's options; the waiting flag
        const uint32_t c = g_pend.carrier;
        bus_write_u8(c + 0x08u, 0u);
        bus_write_u32(c + 0x10u, 1u);
        bus_write_u8(c + 0x14u, 1u);
        bus_write_u32(c + 0x18u, 0u);
        bus_write_u8(c + 0xECu, 0u);
        bus_write_u8(c + 0xEDu, 1u);
        bus_write_u8(0x02157ADCu, 1u);
    }
    if (g_ui.kind == 3 && done == 3) {   // the bus: the listener's call, and its two stack args
        g_ui.q[3].a[0] = g_cpu.R[0];
        bus_write_u32(g_ui.sp_call, 0x0214DA9Cu);
        bus_write_u32(g_ui.sp_call + 4u, 0x1F1u);
    }
    if (g_ui.kind == 3 && done == 4) {   // the listener's handle
        g_pend.handle = g_cpu.R[0];
        bus_write_u8(0x0215B7A0u, 0u);
        std::fprintf(stderr, "[lb_coop_ui] direct hosting: waiting for the network (listener %08X, "
                     "carrier %08X)\n", g_pend.handle, g_pend.carrier);
        std::fflush(stderr);
    }
    if (g_ui.kind == 5 && done == 3) {   // 0x020B9EAC returned the lobby
        const uint32_t lobby = g_cpu.R[0];
        bus_write_u8(0x02157ADCu, 0u);
        g_pend.on = false;
        // The transition saved the screen it left as Back's target: the
        // question dialog (0x60, 2026-11-21), not the briefing. As the stock
        // handler sets its own (0x2A at 0x020C6E3A), this sets the briefing, 3.
        if (guest_ptr(lobby) && bus_read_u32(lobby + 0x18u) != 3u) {
            std::fprintf(stderr, "[lb_coop_ui] direct hosting: the lobby's back screen %u -> 3 (the briefing)\n",
                         bus_read_u32(lobby + 0x18u));
            bus_write_u32(lobby + 0x18u, 3u);
        }
        std::fprintf(stderr, "[lb_coop_ui] direct hosting: the lobby is open (%08X, back screen %u)\n",
                     lobby, guest_ptr(lobby) ? bus_read_u32(lobby + 0x18u) : 0u);
        std::fflush(stderr);
    }
    if (g_ui.kind == 4 && done == 1) {   // 0x020F6684: the native player count check
        const uint32_t want = g_ui.q[0].a[3];   // the count of present remotes, stashed
        if (g_cpu.R[0] == want) {
            g_ui.q[g_ui.qn++] = {0x020BA5BCu | 1u, {g_ui.briefing, 0u, 0u, 0u}};
            std::fprintf(stderr, "[lb_coop_ui] Start: straight to the start (0x020BA5BC), no army screen\n");
        } else {
            std::fprintf(stderr, "[lb_coop_ui] Start: declined, %u present but the count says %u\n",
                         want, g_cpu.R[0]);
        }
        std::fflush(stderr);
    }
    if (g_ui.qi < g_ui.qn) { ui_issue(); return false; }
    return true;
}
bool ui_enabled(void) {
    static const bool off = [] {
        const char* v = std::getenv("LB_COOP_PLAYTOGETHER");
        return v && v[0] == '0';
    }();
    return !off;
}
}  // namespace

extern "C" void coop_briefing_play_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kBriefingPlayStart);
    if (g_ui.active && g_ui.self == kBriefingPlayStart) {
        if (g_cpu.R[13] != g_ui.sp_call) { if (original) original(); return; }
        if (ui_step()) ui_return();
        return;
    }
    // THE TUTORIAL MISSIONS ARE SINGLE PLAYER (owner's decision 2026-11-21).
    // ov047 Dark Shadows, ov050 Costly Distractions and ov061 Put to Sea are
    // the only scripts that wait for a "Touch this box to continue" tap, and
    // that tap advances the mission locally on each machine (Sol, batch 14):
    // in co-op the two would continue at different ticks. Their Play starts
    // them alone, with a notice saying so.
    if (g_cpu.R[14] == kBriefingPlayFrom && ui_enabled() && !g_ui.active && !g_ui_dialog) {
        const uint32_t m = guest_ptr(g_cpu.R[0]) ? bus_read_u32(g_cpu.R[0] + 0x3Cu) : 0u;
        if (coop_overlay_solo_only(coop_mission_overlay(m))) {
            std::fprintf(stderr, "[lb_coop_ui] briefing Play: tutorial mission (overlay %d), single "
                         "player only\n", coop_mission_overlay(m));
            std::fflush(stderr);
            lb_overlay_notice("Tutorial mission: single player only. Co-op is available from the "
                              "next mission on.");
            if (original) original();
            return;
        }
    }
    if (g_cpu.R[14] == kBriefingPlayFrom && ui_enabled() && !g_ui.active && !g_ui_dialog) {
        const uint32_t briefing = g_cpu.R[0];
        ui_begin(kBriefingPlayStart, 1);
        g_ui.briefing = briefing;
        const uint32_t d = g_ui.desc;
        g_ui.qn = 0;
        g_ui.q[g_ui.qn++] = {0x020AE174u | 1u, {d, briefing, 0xFFFFu, 0u}};
        // The dialog lays its buttons out right to left in the order added
        // (2026-11-21 screenshot), so Multiplayer first: Single Player left.
        g_ui.q[g_ui.qn++] = {0x020AE208u | 1u, {d, 0x1Fu, 0u, 0u}};   // Multiplayer (choice 0)
        g_ui.q[g_ui.qn++] = {0x020AE208u | 1u, {d, 0x1Eu, 1u, 0u}};   // Single Player (choice 1, default)
        g_ui.q[g_ui.qn++] = {0x020AE22Cu | 1u, {d, kQuickDialogCb | 1u, 0u, 0u}};
        g_ui.q[g_ui.qn++] = {0x020AE304u | 1u, {d, 0u, 0u, 0u}};
        g_ui.q[g_ui.qn++] = {0x020F187Cu, {d + 0x3Cu, 0u, 0u, 0u}};
        g_ui.q[g_ui.qn++] = {0x020F187Cu, {d + 0x2Cu, 0u, 0u, 0u}};
        ui_issue();
        return;
    }
    if (original) original();
}

extern "C" void coop_quickdialog_cb_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kQuickDialogCb);
    if (g_ui.active && g_ui.self == kQuickDialogCb) {
        if (g_cpu.R[13] != g_ui.sp_call) { if (original) original(); return; }
        if (ui_step()) {
            std::fprintf(stderr, "[lb_coop_ui] %s\n", g_ui.kind == 2
                         ? "Single Player: the offline start ran"
                         : g_ui.kind == 3 ? "Multiplayer: the network is starting (direct hosting)"
                                          : "Multiplayer: hosting opened (faction select)");
            std::fflush(stderr);
            ui_return();
        }
        return;
    }
    const uint32_t ev = g_cpu.R[1];
    if (g_ui_dialog && guest_ptr(ev) && bus_read_u32(ev + 0x20u) == g_ui_dialog && !g_ui.active) {
        const uint32_t opt = bus_read_u32(ev + 0x24u);
        const uint32_t dlg = g_ui_dialog, briefing = g_ui_briefing;
        g_ui_dialog = 0;
        if (opt == 0u) {
            const uint32_t m = guest_ptr(briefing) ? bus_read_u32(briefing + 0x3Cu) : 0u;
            const int overlay = coop_mission_overlay(m);
            g_coop_armed.store(overlay);
            std::fprintf(stderr, "[lb_coop_ui] Multiplayer: story overlay %d armed (mission %08X); "
                         "opening hosting\n", overlay, m);
            std::fflush(stderr);
            const uint32_t carrier = coop_find_carrier();
            static const bool old_route = [] {
                const char* v = std::getenv("LB_COOP_DIRECTHOST");
                return v && v[0] == '0';
            }();
            if (carrier && !old_route && !g_pend.on) {
                g_pend.on = true;
                g_pend.ctx = briefing;
                g_pend.carrier = carrier;
                ui_begin(kQuickDialogCb, 3);
                g_ui.qn = 0;
                g_ui.q[g_ui.qn++] = {0x020AE824u | 1u, {dlg, 0u, 0u, 0u}};
                g_ui.q[g_ui.qn++] = {0x020F6520u, {0u, 0u, 0u, 0u}};
                g_ui.q[g_ui.qn++] = {0x020097F8u, {0u, 0u, 0u, 0u}};
                g_ui.q[g_ui.qn++] = {0x02009A3Cu, {0u, 8u, 0x020C6E01u, briefing}};
                // co-op fork (Sol batch 34 Q4): one child, story co-op's one partner,
                // so the radio fallback (LB_VWH=0) keeps the same two-player rule.
                g_ui.q[g_ui.qn++] = {0x020F5FC0u, {1u, 0u, 0u, 0u}};
            } else {
                std::fprintf(stderr, "[lb_coop_ui] direct hosting unavailable (carrier %08X, pending %d); "
                             "the faction select route\n", carrier, (int)g_pend.on);
                std::fflush(stderr);
                ui_begin(kQuickDialogCb, 6);
                g_ui.qn = 0;
                g_ui.q[g_ui.qn++] = {0x020AE824u | 1u, {dlg, 0u, 0u, 0u}};
                g_ui.q[g_ui.qn++] = {0x020F6520u, {0u, 0u, 0u, 0u}};
                g_ui.q[g_ui.qn++] = {0x020C454Cu | 1u, {1u, 0u, briefing, 0u}};
            }
        } else {
            std::fprintf(stderr, "[lb_coop_ui] choice %u: Single Player\n", opt);
            std::fflush(stderr);
            ui_begin(kQuickDialogCb, 2);
            g_ui.qn = 0;
            g_ui.q[g_ui.qn++] = {0x020AE824u | 1u, {dlg, 0u, 0u, 0u}};
            g_ui.q[g_ui.qn++] = {kBriefingPlayStart | 1u, {briefing, 0u, 0u, 0u}};
        }
        ui_issue();
        return;
    }
    if (original) original();
}

// The native network reset 0x020F6520 (ARM) starts both Multiplayer -> Host
// and -> Join (0x020BFCFE, 0x020BFD14), and the Play together route above.
// Called by anything but that route, it clears an armed co-op mission, so
// a later ordinary versus lobby never inherits it.
constexpr uint32_t kNetReset = 0x020F6520u;
extern "C" void coop_net_reset_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kNetReset);
    if (!(g_ui.active && (g_ui.kind == 3 || g_ui.kind == 6)) && g_coop_armed.load() >= 0) {
        std::fprintf(stderr, "[lb_coop_ui] an ordinary Multiplayer start: the armed story overlay %d "
                     "is cleared\n", g_coop_armed.load());
        std::fflush(stderr);
        g_coop_armed.store(-1);
    }
    coop_four_after_net_reset();   // four players (LB_FOUR): the fourth record/block too
    if (original) original();
}

// BACK FROM A PLAY-TOGETHER LOBBY (2026-11-21 test: the host was left on an
// empty screen). The lobby's leave completion (in 0x020BA1xx, from event 7)
// opens the screen [0x02157E3C + 4 * lobby+0x18] through 0x020E1FA0, the call
// returning to 0x020BA24C. The stock host route sets +0x18 to SkirmishSetup
// (0x2A, at 0x020C6E3A). With a co-op mission armed this returns to the
// briefing instead, screen 3 (Sol, batch 12 section 2), when that screen exists.
constexpr uint32_t kScreenOpen = 0x020E1FA0u;           // Thumb (screen)
constexpr uint32_t kScreenOpenFromLobbyLeave = 0x020BA24Cu | 1u;
extern "C" void coop_screen_open_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kScreenOpen);
    if (g_cpu.R[14] == kScreenOpenFromLobbyLeave && g_coop_armed.load() >= 0) {
        const uint32_t briefing = bus_read_u32(0x02157E3Cu + 4u * 3u);
        std::fprintf(stderr, "[lb_coop_ui] Back from the co-op lobby: to the briefing (screen 3, "
                     "%08X) instead of %08X\n", briefing, g_cpu.R[0]);
        std::fflush(stderr);
        if (guest_ptr(briefing)) g_cpu.R[0] = briefing;
    }
    if (original) original();
}

// ---- Mission timers on the simulation clock (Sol, COOP_ORDERS_AND_PROGRESS.md
// "Use simulation ticks for campaign timers") ----------------------------------
//
// ScriptingMacros::Timer runs on OS_GetMilliseconds (0x020F2648), each
// machine's own clock: 2026-11-21, ov050's opening timer lived ~4 s on the
// host and had expired before the guest's first checksum. During a co-op
// story, the six timer reads of that clock get a clock made of simulation
// ticks instead, 1 + (tick - origin) * 1000 / 30 ms, the same on both
// machines at the same tick:
//
//   0x02047EFD  TimeNode construction        0x0204A7AB  scheduler update
//   0x02047F7B  alternate-event TimeNode     0x0204AA1B  pause-time sample
//   0x02048083  timer requeue/reset          0x0204AA2F  pause correction
//
// (Thumb return addresses into the ARM 0x020F2648.) Every other reader keeps
// its clock. The scheduler (0x0204A7A0) keeps its previous reading at
// 0x0215439C+0x24 (u64) and treats 0 as "none yet"; at each switch of clock
// (into a co-op story and out of it) that baseline is set to 0 at the
// scheduler's own read, so its first delta in the new clock is 0, not the
// distance between the two clocks. The origin is the tick of the match's
// first read. LB_COOP_TIMERCLOCK=0 keeps the millisecond clock.
extern "C" int coop_story_timer_ms(uint32_t lr, uint64_t* out) {
    static const bool off = [] {
        const char* v = std::getenv("LB_COOP_TIMERCLOCK");
        return v && v[0] == '0';
    }();
    if (off) return 0;
    const bool timer_site = lr == 0x02047EFDu || lr == 0x02047F7Bu || lr == 0x02048083u ||
                            lr == 0x0204A7ABu || lr == 0x0204AA1Bu || lr == 0x0204AA2Fu;
    if (!timer_site) return 0;
    const uint32_t sim = bus_read_u32(0x021553D8u);
    const bool on = coop_story_active() && guest_ptr(sim);
    static bool was_on = false;
    if (lr == 0x0204A7ABu && on != was_on) {
        bus_write_u32(0x0215439Cu + 0x24u, 0u);
        bus_write_u32(0x0215439Cu + 0x28u, 0u);
        std::fprintf(stderr, "[lb_coop_timer] the timer clock is now %s (tick %u); scheduler "
                     "baseline reset\n", on ? "SIMULATION TICKS" : "the millisecond clock",
                     guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u);
        std::fflush(stderr);
        was_on = on;
    }
    if (!on) return 0;
    const uint32_t tick = bus_read_u32(sim + 0x8B4u);
    static unsigned gen = 0;
    static uint32_t origin = 0;
    if (gen != coop_gen()) { gen = coop_gen(); origin = tick; }
    const uint64_t ms = 1ull + (uint64_t)(tick - origin) * 1000ull / 30ull;
    *out = ms;
    return 1;
}

// DIAGNOSTICS for the stuck Back after a declined Start (Sol, batch 13 §1):
// the leave confirmation's callback 0x020BA7A8(lobby, event) and HostLobby's
// event handler 0x020BA200(lobby, event), observers only. Logged: the choice,
// native session state [0x0215B7BC], WH state [0x02158AF0], the lobby's
// event-7 handle (+0x44) and listener; then each event the lobby receives.
extern "C" void coop_lobby_leave_yes_observer(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020BA7A8u);
    const uint32_t lobby = g_cpu.R[0], ev = g_cpu.R[1];
    if (guest_ptr(lobby) && guest_ptr(ev) && bus_read_u32(ev + 0x20u) == bus_read_u32(lobby + 0x54u)) {
        std::fprintf(stderr, "[lb_coop_ui] lobby leave question answered %u: session state %u, WH "
                     "state %u, lobby+0x44 %08X, armed %d\n", bus_read_u32(ev + 0x24u),
                     bus_read_u32(0x0215B7BCu), bus_read_u32(0x02158AF0u), bus_read_u32(lobby + 0x44u),
                     g_coop_armed.load());
        std::fflush(stderr);
    }
    if (original) original();
}
extern "C" void coop_lobby_event_observer(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020BA200u);
    const uint32_t lobby = g_cpu.R[0], ev = g_cpu.R[1];
    if (guest_ptr(ev)) {
        const uint32_t code = bus_read_u32(ev + 0x0Cu);
        static unsigned logged = 0;   // at most 200 lines a session
        if (logged++ < 200u)
            std::fprintf(stderr, "[lb_coop_ui] HostLobby %08X event %u (session state %u, WH state %u, "
                         "+0x18 %u)\n", lobby, code, bus_read_u32(0x0215B7BCu),
                         bus_read_u32(0x02158AF0u), guest_ptr(lobby) ? bus_read_u32(lobby + 0x18u) : 0u);
        std::fflush(stderr);
    }
    if (original) original();
}

// A chain step returning into `self` (the lobby's Start or the event-8
// handler): 1 when handled.
extern "C" int coop_ui_chain_step(uint32_t self, void (*original)(void)) {
    if (!(g_ui.active && g_ui.self == self)) return 0;
    if (g_cpu.R[13] != g_ui.sp_call) { if (original) original(); return 1; }
    if (ui_step()) ui_return();
    return 1;
}

// The lobby's Start with a confirmed, unlocked co-op mission (Sol, batch 13
// section 3): the native presence/ready checks of 0x020BA660..0x020BA696 --
// each remote record (0x0215B840, 0x0215B86C; stride 0x2C) present (+0x21
// bit 0) must be ready (+0x20 bit 0), at least one present, and their count
// equal to 0x020F6684() -- then 0x020BA5BC(lobby), the lobby's own start
// (online flag, 0x020F5DA8, 0x020F6138), WITHOUT the accepted Start's tail
// (CustomizeArmy at 0x020BA704 and its customization handshake). Returns 1
// when it took the press over (started the chain or declined it).
// LB_COOP_ARMYSCREEN=1 keeps the native Start.
extern "C" int coop_host_start_direct(uint32_t lobby) {
    static const bool keep = [] {
        const char* v = std::getenv("LB_COOP_ARMYSCREEN");
        return v && v[0] == '1';
    }();
    if (keep || g_ui.active) return 0;
    uint32_t present = 0;
    bool unready = false;
    for (int i = 1; i < 4; ++i) {   // co-op fork: the moved records with four players
        const uint32_t rec = coop_four_lobby_rec(i);
        if (rec && (bus_read_u8(rec + 0x21u) & 1u)) {
            ++present;
            if (!(bus_read_u8(rec + 0x20u) & 1u)) unready = true;
        }
    }
    if (!present || unready) {
        std::fprintf(stderr, "[lb_coop_ui] Start: not yet (%u present%s), as the native not-ready\n",
                     present, unready ? ", one not ready" : "");
        std::fflush(stderr);
        lb_override_return();
        return 1;
    }
    // The local record as 0x020F49F0 fills it (Sol, batch 13 section 3):
    // base faction 0x0215B802, army selection 0x0215B807, five picks
    // 0x0215B7F8, four picks 0x0215B7F0.
    std::fprintf(stderr, "[lb_coop_ui] Start: local record faction %02X selection %02X picks "
                 "%04X %04X %04X %04X %04X / %04X %04X %04X %04X\n",
                 bus_read_u8(0x0215B802u), bus_read_u8(0x0215B807u),
                 bus_read_u16(0x0215B7F8u), bus_read_u16(0x0215B7FAu), bus_read_u16(0x0215B7FCu),
                 bus_read_u16(0x0215B7FEu), bus_read_u16(0x0215B800u),
                 bus_read_u16(0x0215B7F0u), bus_read_u16(0x0215B7F2u), bus_read_u16(0x0215B7F4u),
                 bus_read_u16(0x0215B7F6u));
    std::fflush(stderr);
    ui_begin(kHostLobbyStart, 4);
    g_ui.briefing = lobby;   // the lobby, for 0x020BA5BC
    g_ui.qn = 0;
    g_ui.q[g_ui.qn++] = {0x020F6684u, {0u, 0u, 0u, present}};   // a[3]: the count, kept for the check
    ui_issue();
    return 1;
}

// SkirmishSetup's event-8 handler 0x020C6E00(ctx, event), the listener the
// direct route registered with the briefing as its context.
constexpr uint32_t kHostReady = 0x020C6E00u;   // Thumb (ctx, event)
extern "C" void coop_host_ready_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kHostReady);
    if (coop_ui_chain_step(kHostReady, original)) return;
    const uint32_t ctx = g_cpu.R[0], ev = g_cpu.R[1];
    if (g_pend.on && ctx == g_pend.ctx && !g_ui.active) {
        if (!guest_ptr(ev) || bus_read_u32(ev + 0x0Cu) != 8u) { lb_override_return(); return; }
        std::fprintf(stderr, "[lb_coop_ui] direct hosting: the network is ready (event 8); opening the lobby\n");
        std::fflush(stderr);
        const uint32_t lay = bus_read_u32(ctx + 0x1Cu);   // as the stock handler: layout flag 4
        if (guest_ptr(lay)) bus_write_u8(lay, (uint8_t)(bus_read_u8(lay) | 4u));
        ui_begin(kHostReady, 5);
        bus_write_u32(g_ui.desc, g_pend.handle);   // the handle cell 0x02009B10 wants
        g_pend.handle = 0;
        g_ui.qn = 0;
        g_ui.q[g_ui.qn++] = {0x02009B10u, {g_ui.desc, 0u, 0u, 0u}};
        g_ui.q[g_ui.qn++] = {0x020F5DA8u, {g_pend.carrier, 0u, 0u, 0u}};
        g_ui.q[g_ui.qn++] = {0x020B9EACu | 1u, {g_pend.carrier, ctx, 0u, 0u}};
        ui_issue();
        return;
    }
    if (original) original();
}

// THE CAMERA PAN'S DEADLINE (Sol, batch 15; owner's decision 2026-11-21: fix
// it rather than make the mission single player). The scripted pan
// 0x02048F3C(nextKey, marker, speed) -- in the retained missions only ov068
// "Hostile Waters" -- stores its start tick at 0x021542A4+4 and an end tick
// at +8 = start + the travel of THIS machine's camera / speed (0x02048FFC).
// Its task 0x020490E8 (task list 0x0215CD3C) moves the camera by
// (tick - start) / (end - start) and, once tick >= end, continues the mission
// script (0x02049990 -> 0x02045AB4): the continuation tick depended on each
// player's own camera. In a co-op story the end becomes start + a fixed
// kCoopPanTicks, the same on both machines (the start is the script's own
// tick); each camera still flies to the marker, in that time.
constexpr uint32_t kCoopPanTask = 0x020490E8u;   // Thumb
constexpr uint32_t kCoopPanTicks = 45u;          // 1.5 s
extern "C" void coop_pan_task_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopPanTask);
    if (coop_story_active()) {
        const uint32_t start = bus_read_u32(0x021542A4u + 4u);
        const uint32_t end = bus_read_u32(0x021542A4u + 8u);
        if (end != start + kCoopPanTicks) {
            std::fprintf(stderr, "[lb_coop_story] camera pan: end tick %u -> %u (start %u + %u, the same "
                         "on both machines)\n", end, start + kCoopPanTicks, start, kCoopPanTicks);
            std::fflush(stderr);
            bus_write_u32(0x021542A4u + 8u, start + kCoopPanTicks);
        }
    }
    if (original) original();
}

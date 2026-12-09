// lb_coop_hash.inc -- co-op project: a per-tick world checksum.
//
// Included at the end of lb_patches.cpp (one line there), after
// lb_coop_cpu.inc, so it shares that file's helpers (bus_read_*, guest_ptr,
// lb_dispatch_original, kEntityPoolPtr, g_boot_gen).
//
// WHY. The harness's live sampler (tools/lb_mp.py --desync) reads two running
// instances one after the other. While anything moves -- the computer player
// always does -- every sample is discarded as skewed, so it proves nothing.
// This checksum is computed INSIDE the simulation, at the same simulation tick
// on every machine, so two machines' logs can be compared line by line.
//
// WHERE. At the entry of the tick function 0x020836A0 (ARM). Its only direct
// caller (0x02083664) has already dispatched the ready command queues, and
// 0x020836C0 increments the tick counter (Simulation+0x8B4) before the world
// is updated. A sample here is labelled "before tick N", N = counter + 1.
// The override does its work and then tail-calls the original (nothing may
// follow it: recompiled bodies are resumable).
//
// WHAT. Sol's spec (CAMPAIGN_SYNC_AND_START.md, "World checksum"), first pass:
//   - entities: every pool slot in index order -- class (vtable), handle,
//     owner, world position, blueprint index; for Unit-derived classes also
//     the order byte +0x227, HP, mana, construction, tile, transport, the
//     current and pending command (presence and type) and the production
//     queue (blueprint indices); for collectables the eligibility byte;
//   - teams: player id, handle, bricks, thresholds, result, allies, the
//     applied-upgrade handles;
//   - random state ("ai" section): the AI planner's LCG (0x021569AC/B0) and
//     the simulation's RNG (Simulation+0x10/+0x14).
// Pointers are never hashed, only what they lead to. An invalid pointer is
// hashed as a marker, so it is visible rather than skipped.
//
// HOW TO USE. LB_COOP_SYNCHASH=N prints one line every N ticks (30 = once a
// second of game time):
//   [lb_coop_hash] v1 epoch E tick N before: ents XXXXXXXX (n) teams XXXXXXXX
//                  (n) ai XXXXXXXX all XXXXXXXX
// tools in the planning repo compare two machines' logs and report the first
// tick and section that differ. LB_COOP_HASHDETAIL=N additionally prints every
// entity's and team's fields at tick N, for finding what differed.

namespace {

constexpr uint32_t kCoopTickFn = 0x020836A0u;          // ARM
constexpr uint32_t kCoopSimHolder = 0x021553D8u;       // -> Simulation; +0x8B4 tick
constexpr uint32_t kCoopTeamPool = 0x0215540Cu;        // -> teams; +8 array, +0xC count
constexpr uint32_t kCoopVtUnit = 0x02149728u;
constexpr uint32_t kCoopVtUnitB = 0x021493FCu;
constexpr uint32_t kCoopVtUnitC = 0x0214967Cu;
constexpr uint32_t kCoopVtCollectable = 0x02149434u;

struct CoopFnv {
    uint32_t h = 2166136261u;
    void u8(uint32_t v) { h ^= (v & 0xFFu); h *= 16777619u; }
    void u16(uint32_t v) { u8(v); u8(v >> 8); }
    void u32(uint32_t v) { u8(v); u8(v >> 8); u8(v >> 16); u8(v >> 24); }
};

bool coop_unit_class(uint32_t vt) {
    return vt == kCoopVtUnit || vt == kCoopVtUnitB || vt == kCoopVtUnitC;
}

// u16[u32[u32[e+0xE0]+4]+4], or 0xFFFF when a link is not a guest pointer.
uint32_t coop_blueprint_index_of_bp(uint32_t bp) {
    if (!guest_ptr(bp)) return 0xFFFFu;
    const uint32_t rec = bus_read_u32(bp + 4u);
    return guest_ptr(rec) ? bus_read_u16(rec + 4u) : 0xFFFFu;
}
uint32_t coop_blueprint_index(uint32_t e) {
    return coop_blueprint_index_of_bp(bus_read_u32(e + 0xE0u));
}

void coop_hash_command(CoopFnv& f, uint32_t cmd) {
    if (!guest_ptr(cmd)) { f.u32(0u); return; }
    f.u32(1u);
    f.u32(bus_read_u32(cmd));          // command class (vtable; stable in this ROM)
    f.u32(bus_read_u32(cmd + 4u));     // command type
}

void coop_hash_entity(CoopFnv& f, uint32_t e, bool detail, int idx) {
    const uint32_t vt = bus_read_u32(e);
    f.u32(vt);
    f.u8(bus_read_u8(e + 0xDCu));
    f.u8(bus_read_u8(e + 0xDDu));
    f.u8(bus_read_u8(e + 0xE4u));
    f.u32(bus_read_u32(e + 0xECu));
    f.u32(bus_read_u32(e + 0xF0u));
    f.u16(coop_blueprint_index(e));
    char extra[200] = "";
    if (coop_unit_class(vt)) {
        f.u8(bus_read_u8(e + 0x227u));
        f.u16(bus_read_u16(e + 0x1A0u));
        f.u16(bus_read_u16(e + 0x1A2u));
        f.u8(bus_read_u8(e + 0x22Eu));
        f.u8(bus_read_u8(e + 0x128u));
        f.u8(bus_read_u8(e + 0x129u));
        f.u16(bus_read_u16(e + 0x114u));
        const uint32_t cur = bus_read_u32(e + 0xF4u), pend = bus_read_u32(e + 0xF8u);
        coop_hash_command(f, cur);
        coop_hash_command(f, pend);
        const uint32_t q = bus_read_u32(e + 0x200u);
        const int32_t qn = (int32_t)bus_read_u32(e + 0x204u);
        const int32_t qm = (qn >= 0 && qn <= 32 && guest_ptr(q)) ? qn : 0;
        f.u32((uint32_t)qn);
        for (int32_t k = 0; k < qm; ++k)
            f.u16(coop_blueprint_index_of_bp(bus_read_u32(q + 4u * (uint32_t)k)));
        if (detail)
            std::snprintf(extra, sizeof extra, " ord %u hp %u mana %u con %u tile %u,%u tr %04X "
                          "cur %08X/%u pend %08X/%u q %d", bus_read_u8(e + 0x227u),
                          bus_read_u16(e + 0x1A0u), bus_read_u16(e + 0x1A2u),
                          bus_read_u8(e + 0x22Eu), bus_read_u8(e + 0x128u),
                          bus_read_u8(e + 0x129u), bus_read_u16(e + 0x114u),
                          guest_ptr(cur) ? bus_read_u32(cur) : 0u,
                          guest_ptr(cur) ? bus_read_u32(cur + 4u) : 0u,
                          guest_ptr(pend) ? bus_read_u32(pend) : 0u,
                          guest_ptr(pend) ? bus_read_u32(pend + 4u) : 0u, qn);
    } else if (vt == kCoopVtCollectable) {
        f.u8(bus_read_u8(e + 0x17Cu));
        if (detail) std::snprintf(extra, sizeof extra, " eligible %u", bus_read_u8(e + 0x17Cu));
    }
    if (detail)
        std::fprintf(stderr, "[lb_coop_hashd] ent %4d vt %08X h %02X%02X own %u pos %08X %08X "
                     "bp %u%s\n", idx, vt, bus_read_u8(e + 0xDDu), bus_read_u8(e + 0xDCu),
                     bus_read_u8(e + 0xE4u), bus_read_u32(e + 0xECu), bus_read_u32(e + 0xF0u),
                     coop_blueprint_index(e), extra);
}

void coop_hash_team(CoopFnv& f, uint32_t t, bool detail, int idx) {
    f.u32(bus_read_u32(t + 0x10u));
    f.u8(bus_read_u8(t + 0x14u));
    f.u32(bus_read_u32(t + 0x90u));
    f.u32(bus_read_u32(t + 0x94u));
    f.u32(bus_read_u32(t + 0x98u));
    f.u32(bus_read_u32(t + 0x9Cu));
    const uint32_t ad = bus_read_u32(t + 0x50u);
    const uint32_t an = bus_read_u32(t + 0x54u);
    const uint32_t am = (an <= 8u && guest_ptr(ad)) ? an : 0u;
    f.u32(an);
    for (uint32_t k = 0; k < am; ++k) f.u8(bus_read_u8(ad + k));
    const uint32_t ud = bus_read_u32(t + 0xA4u);
    const uint32_t un = bus_read_u32(t + 0xA8u);
    const uint32_t um = (un <= 64u && guest_ptr(ud)) ? un : 0u;
    f.u32(un);
    for (uint32_t k = 0; k < um; ++k) {
        const uint32_t u = bus_read_u32(ud + 4u * k);
        f.u16(guest_ptr(u) ? bus_read_u16(u + 0xCu) : 0xFFFFu);
    }
    if (detail)
        std::fprintf(stderr, "[lb_coop_hashd] team %d player %u handle %u bricks %u thr %u/%u "
                     "result %u allies %u upgrades %u\n", idx, bus_read_u32(t + 0x10u),
                     bus_read_u8(t + 0x14u), bus_read_u32(t + 0x90u), bus_read_u32(t + 0x94u),
                     bus_read_u32(t + 0x98u), bus_read_u32(t + 0x9Cu), an, un);
}

// ---- v2: mission objectives and script timers (Sol's layout,
// CAMPAIGN_OBJECTIVE_CHECKSUM.md) ----------------------------------------------
//
// [0x0215434C] -> MissionObjectives (vtable 0x02148628): active DList head +0x0C
// count +0x14, completed DList head +0x34 count +0x3C, pending completion keys
// (ArrayU8) data +0x1C length +0x20. Nodes: next +0x04; ObjectiveBase payload
// +0x0C type, +0x10 completion, +0x11 suppress-notification, +0x12 script key.
// The concrete class (vtable) adds the fields below; UserUIPen's pen counters
// are left out until pen events are synchronized.
constexpr uint32_t kCoopObjMgr = 0x0215434Cu;
constexpr uint32_t kCoopObjMgrVt = 0x02148628u;
constexpr uint32_t kCoopTimerMgr = 0x021543A4u;
constexpr uint32_t kCoopTimerMgrVt = 0x0214867Cu;
constexpr uint32_t kCoopTimeNodeVt = 0x021485A0u;

// Hash one objective node's class-specific scalars. False for an unknown class.
bool coop_hash_objective_fields(CoopFnv& f, uint32_t o, uint32_t vt, char* out, size_t cap) {
    auto u8 = [&](uint32_t off) { const uint32_t v = bus_read_u8(o + off); f.u8(v); return v; };
    auto u32 = [&](uint32_t off) { const uint32_t v = bus_read_u32(o + off); f.u32(v); return v; };
    switch (vt) {
    case 0x021482B0u: { const uint32_t a = u8(0x20), b = u32(0x24);            // DestroyMarkedUnits
        std::snprintf(out, cap, " DestroyMarked mark %u filter %u", a, b); return true; }
    case 0x02148260u: { const uint32_t a = u32(0x24), b = u8(0x28), c = u8(0x29);   // CreateUnits
        std::snprintf(out, cap, " CreateUnits type %u left %u team %u", a, b, c); return true; }
    case 0x02148304u: { const uint32_t a = u32(0x20), b = u8(0x24), c = u8(0x25);   // DestroyUnits
        std::snprintf(out, cap, " DestroyUnits mode %u left %u team %u", a, b, c); return true; }
    case 0x02148418u: { const uint32_t a = u8(0x20), b = u8(0x21);              // RepairMarkedUnits
        std::snprintf(out, cap, " RepairMarked mark %u need %u", a, b); return true; }
    case 0x021483C4u: { const uint32_t a = u8(0x20), b = u8(0x21);              // ProtectMarkedUnits
        std::snprintf(out, cap, " ProtectMarked mark %u min %u", a, b); return true; }
    case 0x0214820Cu: { const uint32_t a = u8(0x20);                           // CollectSomeItems
        std::snprintf(out, cap, " CollectSome left %u", a); return true; }
    case 0x02148164u: { const uint32_t a = u8(0x20);                           // CollectMarkedItems
        std::snprintf(out, cap, " CollectMarkedItems mark %u", a); return true; }
    case 0x021481B8u: { const uint32_t a = u8(0x20), b = u8(0x21);              // CollectMarkedUnits
        std::snprintf(out, cap, " CollectMarkedUnits mark %u extra %u", a, b); return true; }
    case 0x0214846Cu: { const uint32_t a = u8(0x20), b = u8(0x21);              // RetrieveMarkedUnits
        std::snprintf(out, cap, " RetrieveMarked mark %u dest %u", a, b); return true; }
    case 0x02148508u: { const uint32_t a = u8(0x1C);                           // TriggerArea
        std::snprintf(out, cap, " TriggerArea trigger %u", a); return true; }
    case 0x02148354u: std::snprintf(out, cap, " Manual"); return true;        // ManualCompletion
    case 0x021484E0u: { const uint32_t a = u8(0x18);                           // TimerObjective
        std::snprintf(out, cap, " Timer key %u", a); return true; }
    case 0x02148554u: std::snprintf(out, cap, " UserUIPen"); return true;     // counters left out
    default: return false;
    }
}

// One DList of objectives, in engine order. Returns the nodes walked.
int coop_hash_objective_list(CoopFnv& f, uint32_t head, uint32_t count, bool detail,
                             const char* which) {
    f.u32(count);
    int n = 0;
    uint32_t o = head;
    for (; guest_ptr(o) && (uint32_t)n < count && n < 64; ++n) {
        const uint32_t vt = bus_read_u32(o);
        f.u32(bus_read_u32(o + 0xCu));   // type tag
        f.u8(bus_read_u8(o + 0x10u));    // completion
        f.u8(bus_read_u8(o + 0x11u));    // suppress notification
        f.u8(bus_read_u8(o + 0x12u));    // script key
        char extra[96] = "";
        if (!coop_hash_objective_fields(f, o, vt, extra, sizeof extra)) {
            f.u32(0xBADu);
            std::snprintf(extra, sizeof extra, " UNKNOWN vt %08X", vt);
        }
        if (detail)
            std::fprintf(stderr, "[lb_coop_hashd] obj %s %d type %u done %u quiet %u key %u loc %u%s\n",
                         which, n, bus_read_u32(o + 0xCu), bus_read_u8(o + 0x10u),
                         bus_read_u8(o + 0x11u), bus_read_u8(o + 0x12u), bus_read_u32(o + 0x14u),
                         extra);
        o = bus_read_u32(o + 4u);
    }
    if ((uint32_t)n != count) f.u32(0xC0DEu);   // the list ended early, or ran past 64: visible
    return n;
}

void coop_hash_objectives(CoopFnv& f, bool detail, int* na, int* nc, int* np) {
    const uint32_t m = bus_read_u32(kCoopObjMgr);
    const bool present = guest_ptr(m) && bus_read_u32(m) == kCoopObjMgrVt;
    f.u8(present ? 1u : 0u);
    *na = *nc = *np = 0;
    if (!present) return;
    *na = coop_hash_objective_list(f, bus_read_u32(m + 0x0Cu), bus_read_u32(m + 0x14u), detail, "active");
    *nc = coop_hash_objective_list(f, bus_read_u32(m + 0x34u), bus_read_u32(m + 0x3Cu), detail, "done");
    const uint32_t pd = bus_read_u32(m + 0x1Cu), pn = bus_read_u32(m + 0x20u);
    const uint32_t pm = (guest_ptr(pd) && pn <= 64u) ? pn : 0u;
    f.u32(pn);
    for (uint32_t k = 0; k < pm; ++k) f.u8(bus_read_u8(pd + k));
    *np = (int)pn;
    if (detail) {
        std::fprintf(stderr, "[lb_coop_hashd] obj pending %u:", pn);
        for (uint32_t k = 0; k < pm; ++k) std::fprintf(stderr, " %u", bus_read_u8(pd + k));
        std::fprintf(stderr, "\n");
    }
}

// Script timers: which are queued and their keys -- NOT their countdowns, which
// run on the emulated millisecond clock (detail output shows them).
void coop_hash_timers(CoopFnv& f, bool detail, int* nr, int* nq) {
    const uint32_t m = bus_read_u32(kCoopTimerMgr);
    const bool present = guest_ptr(m) && bus_read_u32(m) == kCoopTimerMgrVt;
    f.u8(present ? 1u : 0u);
    *nr = *nq = 0;
    if (!present) return;
    const uint32_t heads[2] = {bus_read_u32(m + 0x0Cu), bus_read_u32(m + 0x1Cu)};
    const uint32_t counts[2] = {bus_read_u32(m + 0x14u), bus_read_u32(m + 0x24u)};
    for (int l = 0; l < 2; ++l) {
        f.u32(counts[l]);
        int n = 0;
        for (uint32_t t = heads[l]; guest_ptr(t) && (uint32_t)n < counts[l] && n < 64; ++n) {
            const bool ok = bus_read_u32(t) == kCoopTimeNodeVt;
            f.u8(ok ? bus_read_u8(t + 0x20u) : 0xFFu);                  // the expiry key
            f.u8(ok && bus_read_u32(t + 0x24u) ? 1u : 0u);              // alternate event present
            f.u8(ok && (bus_read_u32(t + 0x34u) | bus_read_u32(t + 0x38u)) ? 1u : 0u);   // repeats
            if (detail)
                std::fprintf(stderr, "[lb_coop_hashd] timer %s %d key %u ticks %u ms %u alt %u\n",
                             l ? "ready" : "running", n, bus_read_u8(t + 0x20u),
                             bus_read_u32(t + 0x0Cu), bus_read_u32(t + 0x10u),
                             bus_read_u32(t + 0x24u) ? 1u : 0u);
            t = bus_read_u32(t + 4u);
        }
        if (l == 0) *nr = n; else *nq = n;
    }
}

void coop_drawlog_sample(uint32_t tick, int objectives_done);   // below

}  // namespace

extern "C" void coop_tick_hash_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopTickFn);
    coop_story_apply_flags_tick();   // co-op: the host's switches before every tick
    static const int every = [] {
        const char* v = std::getenv("LB_COOP_SYNCHASH");
        return v ? std::atoi(v) : 0;
    }();
    static const int detail_tick = [] {
        const char* v = std::getenv("LB_COOP_HASHDETAIL");
        return v ? std::atoi(v) : -1;
    }();
    if (every > 0) {
        const uint32_t sim = bus_read_u32(kCoopSimHolder);
        const uint32_t tick = guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) + 1u : 0u;
        // LB_COOP_HASHDETAIL_EVERY=N also prints every field each N ticks, so a
        // desync that can't be reproduced on demand (a player resizing a
        // window) still leaves both machines' fields to diff.
        static const int detail_every = [] {
            const char* v = std::getenv("LB_COOP_HASHDETAIL_EVERY");
            return v ? std::atoi(v) : 0;
        }();
        const bool detail = (detail_tick >= 0 && tick == (uint32_t)detail_tick) ||
                            (detail_every > 0 && tick % (uint32_t)detail_every == 0u);
        if (guest_ptr(sim) && (tick % (uint32_t)every == 0u || detail)) {
            CoopFnv ents, teams, ai;
            int ne = 0, nt = 0;
            const uint32_t pool = bus_read_u32(kEntityPoolPtr);
            const uint32_t arr = guest_ptr(pool) ? bus_read_u32(pool + 8u) : 0u;
            const int32_t cnt = guest_ptr(pool) ? (int32_t)bus_read_u32(pool + 0xCu) : -1;
            ents.u32((uint32_t)cnt);
            for (int32_t i = 0; guest_ptr(arr) && i < cnt && i < 4096; ++i) {
                const uint32_t e = bus_read_u32(arr + (uint32_t)i * 4u);
                if (!guest_ptr(e)) { ents.u32(0xDEADu); continue; }   // an empty slot, explicitly
                coop_hash_entity(ents, e, detail, i);
                ++ne;
            }
            const uint32_t tp = bus_read_u32(kCoopTeamPool);
            const uint32_t tarr = guest_ptr(tp) ? bus_read_u32(tp + 8u) : 0u;
            const int32_t tcnt = guest_ptr(tp) ? (int32_t)bus_read_u32(tp + 0xCu) : -1;
            teams.u32((uint32_t)tcnt);
            for (int32_t i = 0; guest_ptr(tarr) && i < tcnt && i < 8; ++i) {
                const uint32_t t = bus_read_u32(tarr + (uint32_t)i * 4u);
                if (!guest_ptr(t)) { teams.u32(0xDEADu); continue; }
                coop_hash_team(teams, t, detail, i);
                ++nt;
            }
            ai.u32(bus_read_u32(0x021569ACu));     // the AI planner's LCG (process lifetime)
            ai.u32(bus_read_u32(0x021569B0u));
            ai.u32(bus_read_u32(sim + 0x10u));     // the simulation's own RNG (reseeded per
            ai.u32(bus_read_u32(sim + 0x14u));     // match from the event; Sol, batch 5)
            CoopFnv obj, tmr;
            int oa = 0, oc = 0, op = 0, tr = 0, tq = 0;
            coop_hash_objectives(obj, detail, &oa, &oc, &op);
            coop_hash_timers(tmr, detail, &tr, &tq);
            coop_drawlog_sample(tick, oc);   // LB_COOP_DRAWLOG: arm/close the draw window
            // "all" covers the strict sections. The timer section is reported on
            // its own: mission timers run on the emulated millisecond clock, not
            // the simulation tick (Sol, CAMPAIGN_OBJECTIVE_CHECKSUM.md), so a
            // difference there is a finding to measure, not yet a verdict.
            CoopFnv all;
            all.u32(ents.h); all.u32(teams.h); all.u32(ai.h); all.u32(obj.h);
            std::fprintf(stderr, "[lb_coop_hash] v2 epoch %u tick %u before: ents %08X (%d) "
                         "teams %08X (%d) ai %08X obj %08X (%d/%d/%d) tmr %08X (%d/%d) "
                         "all %08X rng lcg %08X%08X sim %08X%08X\n", g_coop_match, tick, ents.h,
                         ne, teams.h, nt, ai.h, obj.h, oa, oc, op, tmr.h, tr, tq, all.h,
                         // the two random lanes raw (high word first), so a drift
                         // says WHICH generator moved, and from where
                         bus_read_u32(0x021569B0u), bus_read_u32(0x021569ACu),
                         bus_read_u32(sim + 0x14u), bus_read_u32(sim + 0x10u));
            std::fflush(stderr);
        }
    }
    if (original) original();
}

// ---- Diagnostic: every draw from the two simulation-relevant generators ----
//
// The owner's ov19 session (mp-play1) drifted in the random-state section
// from tick 10350 with the world unchanged. Sol (CAMPAIGN_COOP_FOLLOWUP.md)
// narrowed it to two suspects: effects drawing from the simulation LCG
// (conditional on particle allocation, 0x0205F520), or the AI planner -- a
// separate task (0x0208B01C) that is not tied one-to-one to simulation ticks
// -- drawing from the AI LCG a different number of times per tick.
//
// LB_COOP_DRAWLOG=1 logs, for a window of LB_COOP_DRAWLOG_TICKS (default 3000)
// simulation ticks starting at the first completed objective (the rescue in
// ov19), every draw through the shared LCG 0x020F11F8 whose generator is the
// AI's (0x021569A8) or the simulation's (Simulation+0x0C), and every planner
// pass. Each line: the simulation tick, the lane, the caller, the bound and the
// state before the draw. Two machines' lists are then diffed in order; the
// first unequal line names the code that drew differently.
//   [lb_coop_draw] t 10351 sim lr 0205F568 b 16 st 1234ABCD5678EF01
//   [lb_coop_draw] t 10351 ai  lr 0208D0F3 b 100 st ...
//   [lb_coop_draw] t 10351 plan
// The AI wrapper 0x0208AF10 always reaches the LCG from 0x0208AF20, so its own
// caller is recorded at its entry and reported instead.
namespace {
constexpr uint32_t kCoopDraw = 0x020F11F8u;       // ARM: the shared LCG draw
constexpr uint32_t kCoopAiDraw = 0x0208AF10u;     // Thumb: the AI wrapper
constexpr uint32_t kCoopAiPlan = 0x0208B01Cu;     // Thumb: the AI task callback
constexpr uint32_t kCoopAiLcg = 0x021569A8u;

struct CoopDrawLog {
    bool on = false;
    unsigned gen = 0;
    uint32_t from = 0, until = 0;
    uint32_t ai_caller = 0;
    unsigned long lines = 0;
};
CoopDrawLog g_drawlog;

bool coop_drawlog_wanted(void) {
    static const bool want = std::getenv("LB_COOP_DRAWLOG") != nullptr;
    return want;
}

uint32_t coop_sim_tick(uint32_t* sim_out) {
    const uint32_t sim = bus_read_u32(kCoopSimHolder);
    if (sim_out) *sim_out = sim;
    return guest_ptr(sim) ? bus_read_u32(sim + 0x8B4u) : 0u;
}

// Called from the checksum at each sample: arm the window at the first
// completed objective.
void coop_drawlog_sample(uint32_t tick, int objectives_done) {
    if (!coop_drawlog_wanted()) return;
    if (g_drawlog.gen != coop_gen()) { g_drawlog = CoopDrawLog{}; g_drawlog.gen = coop_gen(); }
    // LB_COOP_DRAWLOG_FROM=<tick> opens the window at a fixed tick instead (a
    // skirmish has no objective to complete).
    static const long fixed_from = [] {
        const char* v = std::getenv("LB_COOP_DRAWLOG_FROM");
        return v ? std::atol(v) : -1L;
    }();
    const bool trigger = fixed_from >= 0 ? (long)tick >= fixed_from : objectives_done > 0;
    if (!g_drawlog.on && g_drawlog.from == 0 && trigger) {
        static const uint32_t span = [] {
            const char* v = std::getenv("LB_COOP_DRAWLOG_TICKS");
            return v ? (uint32_t)std::atoi(v) : 3000u;
        }();
        g_drawlog.on = true;
        g_drawlog.from = tick;
        g_drawlog.until = tick + span;
        std::fprintf(stderr, "[lb_coop_draw] window opens at tick %u (%s), %u ticks\n", tick,
                     fixed_from >= 0 ? "LB_COOP_DRAWLOG_FROM" : "first completed objective", span);
        std::fflush(stderr);
    }
    if (g_drawlog.on && tick >= g_drawlog.until) {
        g_drawlog.on = false;
        std::fprintf(stderr, "[lb_coop_draw] window closes at tick %u, %lu lines\n", tick,
                     g_drawlog.lines);
        std::fflush(stderr);
    }
}

bool coop_drawlog_active(void) {
    return g_drawlog.on && g_drawlog.gen == coop_gen();
}
}  // namespace

extern "C" void coop_draw_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopDraw);
    if (coop_drawlog_active()) {
        uint32_t sim = 0;
        const uint32_t tick = coop_sim_tick(&sim);
        const uint32_t g = g_cpu.R[0];
        const char* lane = g == kCoopAiLcg ? "ai " : (guest_ptr(sim) && g == sim + 0x0Cu ? "sim" : nullptr);
        if (lane) {
            const uint32_t lr = lane[0] == 'a' ? g_drawlog.ai_caller : g_cpu.R[14];
            std::fprintf(stderr, "[lb_coop_draw] t %u %s lr %08X b %u st %08X%08X\n", tick, lane, lr,
                         g_cpu.R[1], bus_read_u32(g + 8u), bus_read_u32(g + 4u));
            ++g_drawlog.lines;
        }
    }
    if (original) original();
}

extern "C" void coop_ai_draw_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopAiDraw);
    g_drawlog.ai_caller = g_cpu.R[14];   // the AI code that asked for a number
    if (original) original();
}

// TEST AID (2026-12-02): Battles::VictoryEffect draws its positions from the
// simulation RNG (0x02023708 -> 0x020833E4). The world view makes it (LR
// 0x02016A98) on the WINNER's copy only, after the win, so the winner's RNG
// parts from the others' then; harmless, the match is decided (owner's manual
// match: effect at tick 6866, win between 6840 and 6870). LB_COOP_VICTORYLOG=1
// logs each one made: tick, caller, argument, code addresses on the stack.
// Unset, this is a tail call to the original.
extern "C" void coop_victory_effect_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020234C0u);
    static const bool on = std::getenv("LB_COOP_VICTORYLOG") != nullptr;
    if (on) {
        char st[200];
        int at = 0;
        const uint32_t sp = g_cpu.R[13];
        for (uint32_t k = 0; k < 48u && at < (int)sizeof st - 12; ++k) {
            const uint32_t w = bus_read_u32(sp + 4u * k);
            if (w >= 0x02000000u && w < 0x02150000u)
                at += std::snprintf(st + at, sizeof st - at, " %08X", w);
        }
        std::fprintf(stderr, "[lb_coop_victory] VictoryEffect made at tick %u: lr %08X r0 %08X r1 %08X; stack%s\n",
                     coop_sim_tick(nullptr), g_cpu.R[14], g_cpu.R[0], g_cpu.R[1], st);
        std::fflush(stderr);
    }
    if (original) original();
}

// THE FIX for the AI drift (owner's session mp-play2, 2026-11-19): the AI task
// callback 0x0208B01C runs per FRAME, not per simulation tick. The host ran it
// exactly once per tick (3,000 passes in 3,000 ticks); the guest, as the
// network client, sometimes ran a second pass in the same tick (3,006 passes,
// first at tick 5015). An extra pass drew an extra number from the AI LCG
// (156 vs 155 draws), and the two machines' AI random states parted; the
// simulation LCG matched draw for draw (5,043 each). Online, a pass in a tick
// that already had one is now declined the way the callback's own "not ready"
// exit declines it (0x0208B024 -> pop with r0 = 0). A tick with NO pass is
// logged rather than assumed away. Offline play is untouched.
namespace {
struct CoopPlanGate { unsigned gen = 0; bool have = false; uint32_t last = 0;
                      unsigned skipped = 0, gaps = 0; };
CoopPlanGate g_plangate;
}  // namespace

extern "C" void coop_ai_plan_override(void) {
    void (*original)(void) = lb_dispatch_original(0, kCoopAiPlan);
    const uint32_t tick = coop_sim_tick(nullptr);
    if (bus_read_u8(kCoopCtx + 0x70u) != 0u && !std::getenv("LB_COOP_NO_PLANGATE")) {
        if (g_plangate.gen != coop_gen()) { g_plangate = CoopPlanGate{}; g_plangate.gen = coop_gen(); }
        if (g_plangate.have && tick == g_plangate.last) {
            if (g_plangate.skipped++ < 16u) {
                std::fprintf(stderr, "[lb_coop_plan] tick %u: a second AI pass in one tick "
                             "declined (%u so far)\n", tick, g_plangate.skipped);
                std::fflush(stderr);
            }
            g_cpu.R[0] = 0u;
            lb_override_return();
            return;
        }
        if (g_plangate.have && tick > g_plangate.last + 1u && g_plangate.gaps++ < 16u) {
            std::fprintf(stderr, "[lb_coop_plan] tick %u: NO AI pass in %u tick(s) before it "
                         "(%u gaps so far)\n", tick, tick - g_plangate.last - 1u, g_plangate.gaps);
            std::fflush(stderr);
        }
        g_plangate.have = true;
        g_plangate.last = tick;
    }
    if (coop_drawlog_active()) {
        std::fprintf(stderr, "[lb_coop_draw] t %u plan\n", tick);
        ++g_drawlog.lines;
    }
    if (original) original();
}

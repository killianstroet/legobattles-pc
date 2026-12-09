// co-op fork: THE BATTLE HUD'S NUMBERS (owner's wishes, 2026-12-08; ROADMAP §12).
//
// Read-only views of guest state for the PC-side HUD drawn in lb_overlay.cpp
// (draw_coop_hud). Nothing here writes guest memory, so it cannot change the
// simulation, replays or what peers see.
//
// Sources (runtime-checked in co-op story ov1 on test copies, 2026-12-08):
//   * the studs banner "<1> of <2> LEGO Studs collected!" (LOC 111) is built at
//     0x0205EFC0..EFEC from u16 [0x02157218 + 0xA4 * u8[0x021571A4+0x14]] and
//     u8 [0x021571A4+0x55]: the per-player results records at 0x021571FC +
//     0xA4*i (count u8 0x021571E4+0x12) hold the collected count at +0x1C, and
//     0x021571F9 the mission's total. Two pickups took the record from 0 to 2.
//   * each results record's +8 points at the player's name (ASCII; the
//     test profiles read "Wrd").
//   * teams: [0x0215540C] +8 array, +0xC count; Team +0x10 player id, +0x14
//     handle, +0x90 bricks, +0x9C defeated. The local player's handle is
//     u32 [0x02156A24 + 100].
//   * a team's colour: the minimap palette copy 0x021518BC, entry 11 + team
//     index (FUN_02025F50), entry 15 for the fourth team when lb_coop_four's
//     minimap colour is live (14, white, otherwise).
namespace {
constexpr uint32_t kHudResHdr = 0x021571E4u, kHudRes = 0x021571FCu, kHudResStride = 0xA4u;
constexpr uint32_t kHudStudTotal = 0x021571F9u;
constexpr uint32_t kHudTeams = 0x0215540Cu, kHudLocal = 0x02156A88u;   // the local player ID (Sol 41 Q1)
constexpr uint32_t kHudResLocal = 0x021571B8u;   // u8: this PC's results record (Sol 41 Q1)
constexpr uint32_t kHudMiniPal = 0x021518BCu;
}  // namespace

struct LbHudPlayer {
    char name[16];
    unsigned rgb;     // 0xRRGGBB
    int local;        // this PC's player
    int defeated;
    int ping;         // round trip in ms to that player's PC as this PC knows it, -1 unknown
};
extern "C" int lb_vwh_ping(int aid);   // lb_vwh.cpp

extern "C" int coop_four_minimap_entry15_live(void);   // lb_coop_four.inc
extern "C" void lb_hud_hint(const char* text, unsigned ms);   // lb_overlay.cpp

// Returns 0 outside a battle. *studs / *studs_total: -1 unless a co-op story
// mission is running. *online: hosting or joined. Fills up to `cap` players
// (one per team, in team order) and returns 1 + nothing else; *n_players says
// how many.
extern "C" int lb_hud_data(int* studs, int* studs_total, int* online, LbHudPlayer* pl, int cap,
                           int* n_players) {
    *studs = *studs_total = -1;
    *online = 0;
    *n_players = 0;
    int cx = 0, cy = 0;
    if (!lb_field_camera(&cx, &cy)) return 0;
    // The camera cache can outlive a match (batch 40 Q5): a live simulation
    // holder and the battle view with its own vtable too (Sol batch 42 Q1).
    if (!check_in_ram(bus_read_u32(0x021553D8u))) return 0;
    const uint32_t view = bus_read_u32(kViewSlot);
    if (!check_in_ram(view) || bus_read_u32(view) != kViewVtable) return 0;
    const int nres = std::min<int>(4, bus_read_u8(kHudResHdr + 0x12u));
    // Every story mission, solo or co-op (the owner, 2026-12-08); not versus or
    // Free Play (the multiplayer-kind mission, free_play_mission()).
    if (coop_story_active() || !free_play_mission()) {
        // The banner's own pair: this PC's record (record 0 on both co-op copies:
        // the pickup credits the local story team's record, Sol 41 Q1) and the
        // map's authored total (0: the mission has no studs).
        const uint32_t me = bus_read_u8(kHudResLocal);
        const int total = bus_read_u8(kHudStudTotal);
        if (me < 4u && total > 0) {
            *studs = bus_read_u16(kHudRes + kHudResStride * me + 0x1Cu);
            *studs_total = total;
        }
    }
    *online = (lobby_joined() || lb_net_is_hosting_state()) ? 1 : 0;
    const uint32_t tl = bus_read_u32(kHudTeams);
    if (!check_in_ram(tl)) return 1;
    auto x8 = [](unsigned v) { return (v << 3) | (v >> 2); };
    auto rgb_of = [&](unsigned entry) {
        const uint16_t c = (uint16_t)bus_read_u16(kHudMiniPal + 2u * entry);
        return (x8(c & 31u) << 16) | (x8((c >> 5) & 31u) << 8) | x8((c >> 10) & 31u);
    };
    if (coop_story_active()) {
        // Story co-op: both people play team 0 (the guest's orders go to it), so the
        // list is the lobby's two players (records 0 = host, 1 = guest) in team 0's
        // colour. The results records carry no names in a story mission.
        const int me = lb_net_is_hosting_state() ? 0 : 1;
        for (int p = 0; p < 2 && *n_players < cap; ++p) {
            const uint32_t rec = coop_four_lobby_rec(p);
            if (!rec || !(bus_read_u8(rec + 0x21u) & 1u)) continue;
            LbHudPlayer& q = pl[*n_players];
            int n = 0;
            for (; n < 11; ++n) {
                const uint8_t c = bus_read_u8(rec + (uint32_t)n);
                if (c < 0x20 || c > 0x7E) break;
                q.name[n] = (char)c;
            }
            q.name[n] = 0;
            q.rgb = rgb_of(11u);
            q.local = p == me ? 1 : 0;
            q.defeated = 0;
            q.ping = q.local ? -1 : lb_vwh_ping(p);   // lobby record p is station p
            ++*n_players;
        }
        return 1;
    }
    const uint32_t arr = bus_read_u32(tl + 8u);
    const int nt = (int)std::min<uint32_t>(4u, bus_read_u32(tl + 0xCu));
    const uint32_t local = bus_read_u32(kHudLocal);
    for (int k = 0; check_in_ram(arr) && k < nt && *n_players < cap; ++k) {
        const uint32_t t = bus_read_u32(arr + 4u * (uint32_t)k);
        if (!check_in_ram(t)) continue;
        const uint32_t id = bus_read_u32(t + 0x10u);
        if (id >= (uint32_t)nres) continue;   // not a seated player (story enemies)
        LbHudPlayer& p = pl[*n_players];
        const uint32_t np = bus_read_u32(kHudRes + kHudResStride * id + 8u);
        int n = 0;
        for (; check_in_ram(np) && n < 15; ++n) {
            const uint8_t c = bus_read_u8(np + (uint32_t)n);
            if (c < 0x20 || c > 0x7E) break;
            p.name[n] = (char)c;
        }
        p.name[n] = 0;
        // The minimap's dot colour: 11 + the team's handle (0x02026E0C), the
        // fourth handle drawn with 15 while lb_coop_four's colour is live.
        const unsigned hnd = bus_read_u8(t + 0x14u) & 3u;
        const unsigned entry = hnd < 3u ? 11u + hnd : (coop_four_minimap_entry15_live() ? 15u : 14u);
        p.rgb = rgb_of(entry);
        p.local = id == local ? 1 : 0;
        const uint32_t res = bus_read_u32(t + 0x9Cu);   // 2 and 4 are wins (Sol 41 Q1)
        p.defeated = (res != 0u && res != 2u && res != 4u) ? 1 : 0;
        p.ping = p.local ? -1 : lb_vwh_ping((int)id);   // a versus player's id is its station (Sol 41 Q1)
        ++*n_players;
    }
    return 1;
}

// ---- The counters, read from the simulation (Sol batch 42 Q2) ----------------
// So the HUD needs no top-screen pixels: the native WorldViewTopScreen numbers,
// recomputed by reads only (the native cap getter writes its cache on a miss,
// and the timer getter plays sounds, so neither is called).
//   units  (widget 754): min(L1, live categories 1-4 + pending Team+0xC6) /
//          (cheat +0xC ? L1 : cap1), cap1 = Team+0xD0 or, uncached,
//          L1 with cheat +0x15 (or +0xC for the local team), else
//          min(L1, 4 * (1 + completed Farms))
//   specials (755): min(L2, live categories 5-6 + pending Team+0xC7) /
//          min(cap2, cheat +0xC ? L2 : ([021553F0] == 0 ? Team+0xF0 : Farms)),
//          cap2 = Team+0xD1 or, uncached, L2
//   timer  (757): the first node of [[021543A4]+0xC] (next at +4) whose byte
//          +0x45 is set; its s32 +0x10 is the time left in ms.
// L = u8 [0x02126D94 + c]; cheats at [0x02150A70].
struct LbHudCounters {
    int ok;
    unsigned bricks;
    int units, units_max, specials, specials_max;
    int timer_ms;   // -1: no timer shown
};
namespace {
uint32_t hud_local_team() {
    const uint32_t tl = bus_read_u32(kHudTeams);
    if (!check_in_ram(tl)) return 0;
    const uint32_t arr = bus_read_u32(tl + 8u), local = bus_read_u32(kHudLocal);
    const uint32_t nt = std::min<uint32_t>(8u, bus_read_u32(tl + 0xCu));
    for (uint32_t k = 0; check_in_ram(arr) && k < nt; ++k) {
        const uint32_t t = bus_read_u32(arr + 4u * k);
        if (check_in_ram(t) && bus_read_u32(t + 0x10u) == local) return t;
    }
    return 0;
}
uint32_t hud_entity_ref(uint32_t ref) {   // packed: slot, generation
    const uint32_t tbl = bus_read_u32(0x02155028u);
    if (!check_in_ram(tbl)) return 0;
    const uint32_t slot = ref & 0xFFu, gen = (ref >> 8) & 0xFFu;
    if (slot >= bus_read_u32(tbl + 0xCu)) return 0;
    const uint32_t e = bus_read_u32(bus_read_u32(tbl + 8u) + 4u * slot);
    if (!check_in_ram(e) || bus_read_u8(e + 0xDDu) != gen) return 0;
    return e;
}
bool hud_unit_live(uint32_t e) {   // FUN_02087308's test
    const uint32_t h = bus_read_u32(e + 0xE0u);
    const uint32_t r = check_in_ram(h) ? bus_read_u32(h + 4u) : 0u;
    return check_in_ram(r) && bus_read_u8(r + 8u) == 0u && bus_read_u8(e + 0x227u) != 0u;
}
int hud_unit_cat(uint32_t e) {
    const uint32_t bp = unit_blueprint(e);
    return bp ? (int)bus_read_u8(bp + 0x5Cu) : -1;
}
}  // namespace

extern "C" int lb_hud_counters(LbHudCounters* c) {
    std::memset(c, 0, sizeof *c);
    c->timer_ms = -1;
    const uint32_t t = hud_local_team();
    if (!t) return 0;
    c->bricks = bus_read_u32(t + 0x90u);
    const int L1 = bus_read_u8(0x02126D94u + 1u), L2 = bus_read_u8(0x02126D94u + 2u);
    const uint32_t refs = bus_read_u32(t + 0xF8u);
    const uint32_t n = std::min<uint32_t>(512u, bus_read_u32(t + 0xFCu));
    uint8_t c1 = 0, c2 = 0;
    int farms = 0;
    for (uint32_t i = 0; check_in_ram(refs) && i < n; ++i) {
        const uint32_t e = hud_entity_ref(bus_read_u16(refs + 2u * i));
        if (!e || !hud_unit_live(e)) continue;
        const int cat = hud_unit_cat(e);
        if (cat >= 1 && cat <= 4) ++c1;
        else if (cat == 5 || cat == 6) ++c2;
        else if (cat == 0xA && bus_read_u8(e + 0x22Eu) == 100u) ++farms;
    }
    const uint32_t cheats = bus_read_u32(0x02150A70u);
    auto cheat = [&](uint32_t off) { return check_in_ram(cheats) && bus_read_u8(cheats + off) != 0u; };
    const bool local = true;   // this is the local team
    int cap1 = bus_read_u8(t + 0xD0u), cap2 = bus_read_u8(t + 0xD1u);
    if (cap1 == 0xFF) cap1 = (cheat(0x15) || (cheat(0xC) && local)) ? L1 : std::min(L1, 4 * (1 + farms));
    if (cap2 == 0xFF) cap2 = L2;
    c->units = std::min(L1, (int)(uint8_t)(c1 + bus_read_u8(t + 0xC6u)));
    c->units_max = cheat(0xC) ? L1 : cap1;
    c->specials = std::min(L2, (int)(uint8_t)(c2 + bus_read_u8(t + 0xC7u)));
    const int basis = cheat(0xC) ? L2 : (bus_read_u8(0x021553F0u) == 0u ? (int)bus_read_u8(t + 0xF0u) : farms);
    c->specials_max = std::min(cap2, basis);
    const uint32_t tm = bus_read_u32(0x021543A4u);
    if (check_in_ram(tm)) {
        uint32_t node = bus_read_u32(tm + 0xCu);
        for (int k = 0; check_in_ram(node) && k < 64; ++k, node = bus_read_u32(node + 4u))
            if (bus_read_u8(node + 0x45u)) {
                const int32_t lo = (int32_t)bus_read_u32(node + 0x10u);
                c->timer_ms = lo < 0 ? 0 : lo;
                break;
            }
    }
    c->ok = 1;
    return 1;
}

// ---- The minimap's own canvas (Sol batch 42 Q3) -----------------------------
// The field view [02152034] +0x34 is the minimap; its composite canvas (terrain,
// fog, team dots and the camera box, kept up to date even while the top
// screen's info pane covers it) is [mm+0x84], [mm+0x88] bytes: 4bpp tiles,
// 128 px a tile row, the visible 96x96 at byte (y>>3)*0x200 + (x>>3)*0x20 +
// (y&7)*4 + (x&7)/2 (low nibble for even x), coloured by the 16 entries at
// 0x021518BC (with lb_coop_four's entry 15). Fills 96*96 0xAARRGGBB.
extern "C" int lb_hud_minimap(uint32_t* out) {
    const uint32_t view = bus_read_u32(0x02152034u);
    if (!check_in_ram(view)) return 0;
    const uint32_t mm = bus_read_u32(view + 0x34u);
    if (!check_in_ram(mm)) return 0;
    const uint32_t buf = bus_read_u32(mm + 0x84u), len = bus_read_u32(mm + 0x88u);
    if (!check_in_ram(buf) || len < 0x1780u || len > 0x10000u) return 0;
    uint32_t pal[16];
    auto x8 = [](unsigned v) { return (v << 3) | (v >> 2); };
    for (int i = 0; i < 16; ++i) {
        const uint16_t c = (uint16_t)bus_read_u16(kHudMiniPal + 2u * (uint32_t)i);
        pal[i] = 0xFF000000u | (x8(c & 31u) << 16) | (x8((c >> 5) & 31u) << 8) | x8((c >> 10) & 31u);
    }
    // Index 0 is transparent on the DS: the top screen's panel colour shows
    // through it there (unexplored ground), (40,32,48).
    pal[0] = 0xFF282030u;
    for (int y = 0; y < 96; ++y)
        for (int x = 0; x < 96; ++x) {
            const uint32_t a = buf + (uint32_t)((y >> 3) * 0x200 + (x >> 3) * 0x20 + (y & 7) * 4 + ((x & 7) >> 1));
            const uint8_t b = bus_read_u8(a);
            out[y * 96 + x] = pal[(x & 1) ? (b >> 4) : (b & 15)];
        }
    return 1;
}

// ---- The selection and its blue commands (Sol batch 42 Q4) -------------------
// The selection (0x02158024 +4 refs, +8 count). For one unit: its blueprint id,
// health (e+0x1A0) and maximum (blueprint +0x62), and its owner's handle. The
// blue commands 614..623 the game offers it: read while the blue list is open
// (a closed list's flags are stale), kept for that selection.
struct LbHudSel {
    int n;
    int bp, hp, hp_max, owner;   // one unit; bp -1 otherwise
    int ship_loaded;             // a selected unit carries passengers
    unsigned offers;             // bit (id - 614); valid when offers_known
    int offers_known;
    int art[10];                 // each blue button's UIMgrData picture (widget record +0x24)
};
namespace {
uint32_t g_offer_sig = 0, g_offer_mask = 0;
}
extern "C" uint32_t lb_selection_sig(void);
// The dispatcher's view update calls this with the battle view (lb_patches).
extern "C" void coop_hud_note_offers(uint32_t view) {
    if (bus_read_u32(view + 0x26Cu) != 0u) return;   // the blue list is not the open one
    const uint32_t layout = bus_read_u32(view + 0x1Cu);
    if (!check_in_ram(layout)) return;
    uint32_t mask = 0;
    for (int id = 614; id <= 623; ++id) {
        const uint32_t w = quick_find_widget(layout, id);
        if (w && !quick_widget_ok(w)) mask |= 1u << (id - 614);
    }
    g_offer_sig = lb_selection_sig();
    g_offer_mask = mask;
}
extern "C" int lb_hud_selection(LbHudSel* s) {
    std::memset(s, 0, sizeof *s);
    s->bp = -1;
    const uint32_t h = bus_read_u32(0x02158024u + 4u), n = bus_read_u32(0x02158024u + 8u);
    if (n == 0u || n > 256u || !check_in_ram(h)) return 0;
    s->n = (int)n;
    for (uint32_t i = 0; i < n; ++i) {
        const uint32_t e = hud_entity_ref(bus_read_u16(h + 2u * i));
        if (e && bus_read_u32(e + 0x104u) > 0u && bus_read_u32(e + 0x104u) < 64u) s->ship_loaded = 1;
        if (n == 1u && e) {
            const uint32_t bp = unit_blueprint(e);
            if (bp) {
                s->bp = (int)bus_read_u16(bp + 4u);
                s->hp = (int)bus_read_u16(e + 0x1A0u);
                s->hp_max = (int)bus_read_u16(bp + 0x62u);
            }
            s->owner = bus_read_u8(e + 0xE4u);
        }
    }
    const uint32_t view = bus_read_u32(kViewSlot);
    const uint32_t layout = check_in_ram(view) ? bus_read_u32(view + 0x1Cu) : 0u;
    for (int i = 0; i < 10; ++i) {
        const uint32_t w = check_in_ram(layout) ? quick_find_widget(layout, 614 + i) : 0u;
        const uint32_t wr = w ? bus_read_u32(w + 4u) : 0u;
        s->art[i] = check_in_ram(wr) ? (int)bus_read_u16(wr + 0x24u) : -1;
    }
    // What the blue list offers this selection: its entries (view +0xCC, 9) that
    // are not hidden (record bit 1, set when the selection changes); whether each
    // is enabled is refreshed only while the list is open (g_offer_*).
    const uint32_t sig = lb_selection_sig();
    const uint32_t arr = check_in_ram(view) ? bus_read_u32(view + 0xCCu) : 0u;
    if (check_in_ram(arr)) {
        unsigned mask = 0;
        for (unsigned i = 0; i < 9u; ++i) {
            const uint32_t e = bus_read_u32(arr + 4u * i);
            const uint32_t w = check_in_ram(e) ? bus_read_u32(e) : 0u;
            const uint32_t wr = check_in_ram(w) ? bus_read_u32(w + 4u) : 0u;
            if (!check_in_ram(wr) || (bus_read_u8(wr) & 2u)) continue;
            const unsigned id = bus_read_u16(wr + 2u);
            if (id >= 614u && id <= 623u) mask |= 1u << (id - 614u);
        }
        s->offers = mask;
        s->offers_known = 1;
    } else {
        s->offers_known = sig != 0u && sig == g_offer_sig;
        s->offers = s->offers_known ? g_offer_mask : 0u;
    }
    return 1;
}

// ---- The builder's build list (the HUD's build panel) --------------------------
// While the red brick (606) is shown for the selection, its list 3 (view +0x15C,
// and the second row +0x18C) holds one entry per building: widget, payload
// ([payload+8] the blueprint record, u16 +4 its id). The entries are filled when
// the selection changes, so they are current while the list is shut; whether
// each can be built now (record bit 0) is refreshed only while it is open.
// state: 1 can build, 0 cannot, -1 not known (the list is shut).
extern "C" int lb_hud_build_items(int* bps, int* state, int* cost, int* is_unit, int cap) {
    const uint32_t view = bus_read_u32(kViewSlot);
    if (!check_in_ram(view) || bus_read_u32(view) != kViewVtable) return 0;
    const uint32_t layout = bus_read_u32(view + 0x1Cu);
    if (!check_in_ram(layout)) return 0;
    const uint32_t brick = quick_find_widget(layout, 606);
    if (!brick || quick_widget_ok(brick)) return 0;   // no red brick for this selection
    const bool open = quick_list_open(view, 3);
    int n = 0;
    for (const uint32_t off : {0x15Cu, 0x18Cu}) {
        const uint32_t arr = bus_read_u32(view + off);
        if (!check_in_ram(arr)) continue;
        for (unsigned i = 0; i < 20u && n < cap; ++i) {
            const uint32_t e = bus_read_u32(arr + 4u * i);
            if (!check_in_ram(e)) continue;
            const uint32_t w = bus_read_u32(e), pay = bus_read_u32(e + 4u);
            if (!check_in_ram(w) || !check_in_ram(pay)) continue;
            const uint32_t rec = bus_read_u32(pay + 8u), wr = bus_read_u32(w + 4u);
            if (!check_in_ram(rec) || !check_in_ram(wr)) continue;
            // An entry left over from an earlier selection is hidden (record bit 1),
            // which is current while the list is shut.
            if (bus_read_u8(wr) & 2u) continue;
            const int bp = (int)bus_read_u16(rec + 4u);
            bool dup = false;
            for (int k = 0; k < n; ++k) dup = dup || bps[k] == bp;
            if (dup) continue;
            bps[n] = bp;
            cost[n] = (int)bus_read_u16(rec + 0x5Eu);   // the blueprint's cost (docs/11)
            is_unit[n] = bus_read_u8(rec + 0x5Cu) < 7u ? 1 : 0;   // categories 0-6 are units
            state[n] = open ? ((bus_read_u8(wr) & 1u) ? 0 : 1) : -1;
            ++n;
        }
    }
    return n;
}

// ---- The second brick's other lists (the HUD's ability panel) ----------------
// For a hero the second brick (608) opens list 2 (view +0x12C, 31 entries):
// one shown button per ability, its payload the spell's record (0x14 bytes,
// the id its first byte), its picture the UIMgrData record at the widget
// record's +0x24 (resource 2, UI_MainCastle). Shown buttons: record bit 1
// clear (current while the list is shut); state as in lb_hud_build_items.
// Returns the list number (1 or 2) or 0, and fills up to `cap` items.
struct LbHudListItem { int widget, art, spell, state; };
extern "C" int lb_hud_list2_items(LbHudListItem* it, int cap, int* n_out) {
    *n_out = 0;
    const uint32_t view = bus_read_u32(kViewSlot);
    if (!check_in_ram(view) || bus_read_u32(view) != kViewVtable) return 0;
    const uint32_t layout = bus_read_u32(view + 0x1Cu);
    if (!check_in_ram(layout)) return 0;
    int g = 0;
    for (const int id : {608, 607}) {
        const uint32_t w = quick_find_widget(layout, id);
        if (w && !quick_widget_ok(w)) { g = quick_list_of(id); break; }
    }
    if (g != 1 && g != 2) return 0;
    const bool open = quick_list_open(view, g);
    const uint32_t arr = bus_read_u32(view + (g == 2 ? 0x12Cu : 0xFCu));
    const unsigned cnt = g == 2 ? 31u : 20u;
    int n = 0;
    for (unsigned i = 0; check_in_ram(arr) && i < cnt && n < cap; ++i) {
        const uint32_t e = bus_read_u32(arr + 4u * i);
        if (!check_in_ram(e)) continue;
        const uint32_t w = bus_read_u32(e);
        const uint32_t wr = check_in_ram(w) ? bus_read_u32(w + 4u) : 0u;
        if (!check_in_ram(wr) || (bus_read_u8(wr) & 2u)) continue;
        const uint32_t pay = bus_read_u32(e + 4u);
        it[n].widget = (int)bus_read_u16(wr + 2u);
        it[n].art = (int)bus_read_u16(wr + 0x24u);
        it[n].spell = check_in_ram(pay) ? (int)bus_read_u8(pay) : -1;
        it[n].state = open ? ((bus_read_u8(wr) & 1u) ? 0 : 1) : -1;
        ++n;
    }
    *n_out = n;
    return g;
}

// ---- A building's training queue (Sol batch 43 Q1) ---------------------------
// One selected building: its queue [e+0x200] (u32 count e+0x204, at most 3),
// slot i a holder whose [+8] is the unit's blueprint record (id u16 +4). The
// head's progress: the building's active command [e+0xF4], a
// ProduceUnitEntityCommand (vtable 0214A30C), whose action list (cmd+0x0C, next
// +4) holds a ConstructProgressAction (vtable 02148BC4) counting at +0x24 (and
// +0x28) towards max(1, record +0x60) -- 1 with the cheat [[02150A70]+0x13], halved
// above 1 with +0x14. pct -1 until that action exists.
struct LbHudQueue { int n; int bp[3]; int pct; int qidx[3]; };   // qidx: its place in [e+0x200], -1 none
extern "C" int lb_hud_queue(LbHudQueue* q) {
    std::memset(q, 0, sizeof *q);
    q->pct = -1;
    const uint32_t h = bus_read_u32(0x02158024u + 4u), n = bus_read_u32(0x02158024u + 8u);
    if (n != 1u || !check_in_ram(h)) return 0;
    const uint32_t e = hud_entity_ref(bus_read_u16(h));
    if (!e || bus_read_u8(e + 0xE4u) != bus_read_u8(hud_local_team() + 0x14u)) return 0;
    // The unit in training is the active ProduceUnitEntityCommand's (its holder at
    // cmd+0x20); the queue [e+0x200] (count e+0x204) holds the ones waiting
    // behind it (seen live 2026-12-08: one Builder in training, the queue empty).
    uint32_t head_rec = 0, head_holder = 0;
    const uint32_t cmd = bus_read_u32(e + 0xF4u);
    if (check_in_ram(cmd) && bus_read_u32(cmd) == 0x0214A30Cu) {
        const uint32_t holder = bus_read_u32(cmd + 0x20u);
        const uint32_t rec = check_in_ram(holder) ? bus_read_u32(holder + 8u) : 0u;
        if (check_in_ram(rec)) {
            head_rec = rec;
            head_holder = holder;
            q->qidx[q->n] = -1;
            q->bp[q->n++] = (int)bus_read_u16(rec + 4u);
            uint32_t a = bus_read_u32(cmd + 0x0Cu);
            for (int k = 0; check_in_ram(a) && k < 16; ++k, a = bus_read_u32(a + 4u)) {
                if (bus_read_u32(a) != 0x02148BC4u) continue;
                uint32_t dur = std::max<uint32_t>(1u, bus_read_u16(head_rec + 0x60u));
                const uint32_t cheats = bus_read_u32(0x02150A70u);
                if (check_in_ram(cheats) && bus_read_u8(cheats + 0x13u)) dur = 1u;
                else if (check_in_ram(cheats) && bus_read_u8(cheats + 0x14u) && dur > 1u) dur /= 2u;
                const uint32_t t = std::max(bus_read_u32(a + 0x24u), bus_read_u32(a + 0x28u));
                q->pct = (int)std::min<uint32_t>(100u, t * 100u / dur);
                break;
            }
        }
    }
    const uint32_t queue = bus_read_u32(e + 0x200u), cnt = bus_read_u32(e + 0x204u);
    for (uint32_t i = 0; check_in_ram(queue) && i < cnt && i < 3u && q->n < 3; ++i) {
        const uint32_t holder = bus_read_u32(queue + 4u * i);
        if (i == 0 && head_holder && holder == head_holder) { q->qidx[0] = 0; continue; }   // the one in training
        const uint32_t rec = check_in_ram(holder) ? bus_read_u32(holder + 8u) : 0u;
        if (check_in_ram(rec)) { q->qidx[q->n] = (int)i; q->bp[q->n++] = (int)bus_read_u16(rec + 4u); }
    }
    if (q->n == 0) return 0;
    return 1;
}

// ---- The mission's objectives (Sol batch 43 Q3) -------------------------------
// The mission [0x0215434C]: active objectives at [+0x0C] (next at node+4); a
// node's +0x10 is "done", +0x11 "not shown", u32 +0x14 its text (LOC id). Up to
// `cap`, text copied as printable ASCII.
struct LbHudObjective { int done; char text[192]; };
extern "C" int lb_hud_objectives(LbHudObjective* o, int cap) {
    const uint32_t mission = bus_read_u32(0x0215434Cu);
    if (!check_in_ram(mission)) return 0;
    int n = 0;
    uint32_t node = bus_read_u32(mission + 0x0Cu);
    for (int k = 0; check_in_ram(node) && k < 32 && n < cap; ++k, node = bus_read_u32(node + 4u)) {
        if (bus_read_u8(node + 0x11u)) continue;
        const uint32_t txt = loc_text_addr(bus_read_u32(node + 0x14u));
        if (!txt) continue;
        int j = 0;
        for (; j < 191; ++j) {
            const uint8_t c = bus_read_u8(txt + (uint32_t)j);
            if (!c) break;
            o[n].text[j] = (c == '\n' || c == '\r') ? ' ' : (c >= 0x20 && c < 0x7F) ? (char)c : '?';
        }
        o[n].text[j] = 0;
        o[n].done = bus_read_u8(node + 0x10u) ? 1 : 0;
        if (j) ++n;
    }
    return n;
}

// ---- Sail to the nearest shore, then unload (Sol batches 42 Q5 and 44 Q2) ------
// U with one loaded ship selected. Everything here only READS guest memory
// (Sol 44 Q2's formulas), on the emulation thread; the game acts only through
// one native Move order and the game's own Unload All (621).
//   * The ship: its placement anchor u8 [e+0x128]/[e+0x129] (the top-left tile
//     of its footprint), its movement record D = [[e+0xE0]+4]: footprint index
//     u8 D+0x1D (1..11, sizes below), and which terrain classes it may stand on:
//     D+0x16 / +0x19 / +0x17 / +0x18 nonzero for plane A classes 0 / 1 / 2 / 3
//     (4 and 5 never; anything else is refused here). Every stock transport is
//     2x2; Earth's and Alien's may stand on ground too.
//   * A spot (anchor) is legal when its whole footprint is in the map and in the
//     playable rectangle ([02152034] +0x154/+0x155 min, +0x15C/+0x15D max) on
//     allowed classes. Reachable: a breadth-first search over legal anchors from
//     the ship's own, 16 tiles at most (the region key of plane C is not enough:
//     on mp27 two separate waters share it).
//   * Unloading there works when every passenger lands by the game's own search
//     (0207FF44): rings d = 0 .. pw+2 around the ship's footprint, first along
//     the top and bottom edges, then the left and right ones, each candidate's
//     whole footprint in the map (x+pw < width, y+ph < height), on classes the
//     passenger may stand on, and free in the occupancy grid G = [02155224]
//     (row offsets u16 [[0207E188] + 2y], cells u8 [[G+0x70] + x + row], busy
//     when cell & u8 [02128018 + mask], mask = D+0x1A | D+0x1B?2 | D+0x1C?4); a
//     landed passenger's cells are taken in a scratch copy for the next one.
// The ship's own spot is tried first: if all can land there, Unload All runs
// now. Otherwise the nearest reachable spot where all can land gets the Move.
namespace {
struct Shore {
    int active = 0;
    uint32_t ref = 0;        // the ship's packed ref
    int bx = 0, by = 0;      // the berth (its anchor)
    int lastx = -1, lasty = -1, still = 0, moved = 0, ticks = 0;
    uint32_t sig = 0;        // the selection: the ship alone
} g_shore;
int g_shore_trust = 0;   // view updates left in which its Move may be admitted
void shore_hint(const char* s) { lb_hud_hint(s, 3000u); }
void shore_tile(uint32_t e, int* x, int* y) {   // the placement anchor
    *x = bus_read_u8(e + 0x128u);
    *y = bus_read_u8(e + 0x129u);
}
const uint8_t kFootW[11] = {1, 2, 3, 2, 2, 2, 3, 6, 9, 1, 4};
const uint8_t kFootH[11] = {1, 2, 3, 3, 6, 9, 2, 2, 2, 4, 1};
struct ShoreMap {
    uint32_t A = 0, C = 0;
    int w = 0, h = 0, minx = 0, miny = 0, maxx = 0, maxy = 0;
    uint32_t grid = 0, rows = 0;
    bool ok = false;
    int cls(int x, int y) const { return (x < 0 || y < 0 || x >= w || y >= h) ? 255 : (int)bus_read_u8(A + (uint32_t)(y * w + x)); }
};
ShoreMap shore_map() {
    ShoreMap m;
    const uint32_t M = bus_read_u32(0x02156CB0u);
    if (!check_in_ram(M)) return m;
    m.A = bus_read_u32(M + 0x2E8u);
    m.w = bus_read_u8(M + 0x14u);
    m.h = bus_read_u8(M + 0x15u);
    const uint32_t view = bus_read_u32(0x02152034u);
    m.minx = check_in_ram(view) ? bus_read_u8(view + 0x154u) : 0;
    m.miny = check_in_ram(view) ? bus_read_u8(view + 0x155u) : 0;
    m.maxx = check_in_ram(view) ? bus_read_u8(view + 0x15Cu) : m.w - 1;
    m.maxy = check_in_ram(view) ? bus_read_u8(view + 0x15Du) : m.h - 1;
    m.grid = bus_read_u32(0x02155224u);
    m.rows = bus_read_u32(0x0207E188u);
    m.ok = check_in_ram(m.A) && m.w > 4 && m.h > 4 && check_in_ram(m.grid) && check_in_ram(m.rows) &&
           check_in_ram(bus_read_u32(m.grid + 0x70u));
    return m;
}
struct Mover {   // what a movement record allows
    int fw = 1, fh = 1;
    bool cls[4] = {false, false, false, false};
    uint8_t mask = 0;
    bool ok = false;
    bool can(int c) const { return c >= 0 && c <= 3 && cls[c]; }
};
Mover shore_mover(uint32_t e) {
    Mover v;
    const uint32_t holder = bus_read_u32(e + 0xE0u);
    const uint32_t D = check_in_ram(holder) ? bus_read_u32(holder + 4u) : 0u;
    if (!check_in_ram(D)) return v;
    const unsigned fi = bus_read_u8(D + 0x1Du);
    if (fi < 1u || fi > 11u) return v;
    v.fw = kFootW[fi - 1u];
    v.fh = kFootH[fi - 1u];
    v.cls[0] = bus_read_u8(D + 0x16u) != 0;
    v.cls[1] = bus_read_u8(D + 0x19u) != 0;
    v.cls[2] = bus_read_u8(D + 0x17u) != 0;
    v.cls[3] = bus_read_u8(D + 0x18u) != 0;
    v.mask = (uint8_t)(bus_read_u8(D + 0x1Au) | (bus_read_u8(D + 0x1Bu) ? 2u : 0u) | (bus_read_u8(D + 0x1Cu) ? 4u : 0u));
    v.ok = v.mask <= 7u;
    return v;
}
// Can the ship's footprint stand with its top-left at (x, y)?
bool shore_fits(const ShoreMap& m, const Mover& v, int x, int y) {
    if (x < m.minx || y < m.miny || x + v.fw - 1 > m.maxx || y + v.fh - 1 > m.maxy) return false;
    if (x < 0 || y < 0 || x + v.fw > m.w || y + v.fh > m.h) return false;
    for (int dy = 0; dy < v.fh; ++dy)
        for (int dx = 0; dx < v.fw; ++dx)
            if (!v.can(m.cls(x + dx, y + dy))) return false;
    return true;
}
// Is cell (x, y) busy for this mask, in the game's grid or our scratch?
bool shore_busy(const ShoreMap& m, uint8_t mask, int x, int y, const std::vector<uint8_t>& taken) {
    if (x < 0 || y < 0 || x >= m.w || y >= m.h) return true;
    if (taken[(size_t)(y * m.w + x)]) return true;
    const uint32_t i = (uint32_t)x + bus_read_u16(m.rows + 2u * (uint32_t)y);
    const uint8_t used = bus_read_u8(bus_read_u32(m.grid + 0x70u) + i);
    return (used & bus_read_u8(0x02128018u + mask)) != 0;
}
bool shore_land_one(const ShoreMap& m, const Mover& p, int px, int py, std::vector<uint8_t>& taken) {
    if (px < 0 || py < 0 || px + p.fw >= m.w || py + p.fh >= m.h) return false;   // 020A42A0's stricter bound
    for (int dy = 0; dy < p.fh; ++dy)
        for (int dx = 0; dx < p.fw; ++dx) {
            const int x = px + dx, y = py + dy;
            if (!p.can(m.cls(x, y)) || shore_busy(m, p.mask, x, y, taken)) return false;
        }
    for (int dy = 0; dy < p.fh; ++dy)
        for (int dx = 0; dx < p.fw; ++dx) taken[(size_t)((py + dy) * m.w + px + dx)] = 1;
    return true;
}
// Do all passengers land with the ship's footprint at (sx, sy)? (0207FF44's order)
bool shore_all_land(const ShoreMap& m, const Mover& ship, int sx, int sy, const std::vector<Mover>& pax) {
    std::vector<uint8_t> taken((size_t)(m.w * m.h), 0);
    for (int dy = 0; dy < ship.fh; ++dy)
        for (int dx = 0; dx < ship.fw; ++dx) {
            const int x = sx + dx, y = sy + dy;
            if (x >= 0 && y >= 0 && x < m.w && y < m.h) taken[(size_t)(y * m.w + x)] = 1;
        }
    // Test aid: LB_TEST_SHORE_RINGS=N searches only rings 0..N-1 (a small lake
    // then makes the ship sail, so the path search and the arrival can be tried).
    static const int test_rings = [] { const char* v = std::getenv("LB_TEST_SHORE_RINGS"); return v ? std::atoi(v) : -1; }();
    for (const Mover& p : pax) {
        bool landed = false;
        const int last = test_rings >= 0 ? test_rings - 1 : p.fw + 2;
        for (int d = 0; d <= last && !landed; ++d) {
            for (int dx = -p.fw - d; dx <= ship.fw + d && !landed; ++dx)
                landed = shore_land_one(m, p, sx + dx, sy - p.fh - d, taken) ||
                         shore_land_one(m, p, sx + dx, sy + ship.fh + d, taken);
            for (int dy = 1 - p.fh - d; dy <= ship.fw + d - 2 && !landed; ++dy)
                landed = shore_land_one(m, p, sx - p.fw - d, sy + dy, taken) ||
                         shore_land_one(m, p, sx + ship.fw + d, sy + dy, taken);
        }
        if (!landed) return false;
    }
    return true;
}
}  // namespace

extern "C" int coop_shore_trusted(void) { return g_shore_trust > 0 ? 1 : 0; }

// ---- Chop the trees around the selected units (owner, 2026-12-09) -------------
// The hidden pickups of a story map can lie under forest (Sol batch 45 Q3), and
// clearing forest by hand is Attack + a tap on each tree. This does the taps.
// What the game does with them is its own (Sol 45 Q1/Q2, checked live on
// ck2_4 with LB_TREELOG): an AttackCommand (0x0F) with a null target and a
// TilePos becomes the unit's AttackEntityCommand (vtable 02149838); the unit
// walks next to the cell and its next eligible swing turns forest (class 1 of
// plane A, [[02156CB0]+0x2E8]) into ground; a mission can forbid it (gate 0x1F),
// and then nothing happens and the cell is skipped.
//   * Each selected unit that can attack (category 0 hero, 2 melee, 3 ranged,
//     4 mounted) gets its own tree: the nearest forest cell, within 10 cells of
//     where it stood when the button was pressed, with walkable ground (class
//     0/2) beside it, VISIBLE now (the fog record's visible grid,
//     [0x021569E4]+0x14), not taken by another chopper and not given up on.
//     Ties: nearest by steps, then top row, then left. No hidden information.
//   * One order per view update, through the attack aid (lb_patches.cpp, the
//     view update's carrier 0x020DD709, the guest admits it only while
//     coop_chop_trusted()). The unit moves on when its cell is ground; when its
//     Attack ended with the tree standing (or never arrived, 6 s) the cell is
//     skipped; any other order (the player's) takes the unit out.
//   * It ends when no unit has a tree left in reach, on the button again, or on
//     a new match. Only the ordering PC runs this; both PCs carry out the same
//     lockstep orders.
namespace {
// Per-tree and per-order lines only with LB_AIDLOG=1 (a test aid): a long
// session chopped 3,000 trees, three lines each (owner's log, 2026-12-09).
bool aid_log() {
    static const bool on = std::getenv("LB_AIDLOG") != nullptr;
    return on;
}
constexpr uint32_t kVtAttackEntityCmd = 0x02149838u;
struct ChopUnit {
    uint32_t ref = 0;
    int ox = 0, oy = 0;        // where it stood at the start
    int tx = -1, ty = -1;      // its tree
    int age = 0, seen = 0;     // view updates since the order; its Attack seen
    uint32_t old_act = 0, old_pend = 0;   // the unit's orders when ours was sent
};
struct Chop {
    int active = 0;
    uint32_t sim = 0;
    int w = 0, h = 0, cleared = 0;
    std::vector<ChopUnit> u;
    std::vector<uint8_t> skip;
} g_chop;
int g_chop_trust = 0;
void chop_hint(const char* s) { lb_hud_hint(s, 3000u); }
uint32_t chop_plane() {
    const uint32_t M = bus_read_u32(0x02156CB0u);
    return check_in_ram(M) ? bus_read_u32(M + 0x2E8u) : 0u;
}
int chop_cls(uint32_t A, int x, int y) {
    if (!check_in_ram(A) || x < 0 || y < 0 || x >= g_chop.w || y >= g_chop.h) return -1;
    return bus_read_u8(A + (uint32_t)(y * g_chop.w + x));
}
int chop_visible(int x, int y) {   // 1 visible, 0 not, -1 no fog record
    const uint32_t holder = bus_read_u32(0x021569E4u);
    const uint32_t desc = check_in_ram(holder) ? bus_read_u32(holder + 0x14u) : 0u;
    if (!check_in_ram(desc)) return -1;
    const int w = (int)bus_read_u32(desc + 8u), h = (int)bus_read_u32(desc + 0xCu);
    if (w <= 0 || h <= 0 || w > 1024 || h > 1024) return -1;
    if (x < 0 || y < 0 || x >= w || y >= h) return 0;
    const uint32_t rows = bus_read_u32(desc + 0x14u);
    const uint32_t row = check_in_ram(rows) ? bus_read_u32(rows + 4u * (uint32_t)y) : 0u;
    if (!check_in_ram(row)) return -1;
    return (bus_read_u8(row + (uint32_t)(x >> 3)) >> (x & 7)) & 1;
}
bool chop_can(uint32_t e) {
    const int c = hud_unit_cat(e);
    return c == 0 || c == 2 || c == 3 || c == 4;
}
bool chop_pick(uint32_t A, ChopUnit& cu, int ux, int uy) {
    constexpr int kReach = 10;
    int best = 1 << 30, bx = -1, by = -1;
    for (int y = cu.oy - kReach; y <= cu.oy + kReach; ++y)
        for (int x = cu.ox - kReach; x <= cu.ox + kReach; ++x) {
            if (chop_cls(A, x, y) != 1 || g_chop.skip[(size_t)(y * g_chop.w + x)]) continue;
            bool ground = false;
            static const int kSide[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
            for (const auto& d : kSide) {
                const int c = chop_cls(A, x + d[0], y + d[1]);
                if (c == 0 || c == 2) ground = true;
            }
            if (!ground || chop_visible(x, y) == 0) continue;
            bool taken = false;
            for (const ChopUnit& o : g_chop.u)
                if (&o != &cu && o.tx == x && o.ty == y) taken = true;
            if (taken) continue;
            const int d = std::abs(x - ux) + std::abs(y - uy);
            const int key = (d << 16) | (y << 8) | x;
            if (key < best) { best = key; bx = x; by = y; }
        }
    if (bx < 0) return false;
    cu.tx = bx;
    cu.ty = by;
    cu.age = 0;
    cu.seen = 0;
    return true;
}
void chop_end(const char* why) {
    g_chop.active = 0;
    std::fprintf(stderr, "[lb_chop] stopped: %s (%d trees cleared)\n", why, g_chop.cleared);
    std::fflush(stderr);
}
}  // namespace

extern "C" int coop_chop_trusted(void) { return g_chop_trust > 0 ? 1 : 0; }

// ---- Builders repair damaged buildings by themselves (owner, 2026-12-09) ------
// A setting (lb_overlay.cpp, auto_repair). A few times a second, each of the
// local player's IDLE builders (category 1, active order the game's
// IdleEngineerEntityCommand, vtable 02149D84, nothing pending) is sent to the
// nearest finished (+0x22E == 100), damaged (+0x1A0 below the blueprint's
// +0x62) building of its own army (categories 7..19), at most 15 cells away,
// with at most two builders per building: one native Repair order each
// (the repair aid, lb_patches.cpp), as a tap on the building with the builder
// selected would give. A busy builder is never touched, so the player's
// orders always win. Only the ordering PC runs this; the guest admits its own
// (020DD709, 0x1C) only while one is in flight.
namespace {
constexpr uint32_t kVtIdleEngineerCmd = 0x02149D84u;
int g_repair_trust = 0;
struct RepairJob { uint32_t building = 0, builder = 0; int ttl = 0; };
std::vector<RepairJob> g_repair_jobs;
}  // namespace
extern "C" int lb_setting_auto_repair(void);   // lb_overlay.cpp
extern "C" int coop_repair_trusted(void) { return g_repair_trust > 0 ? 1 : 0; }

extern "C" void coop_repair_tick(void) {
    if (g_repair_trust > 0) --g_repair_trust;
    for (size_t i = 0; i < g_repair_jobs.size();)
        if (--g_repair_jobs[i].ttl <= 0) g_repair_jobs.erase(g_repair_jobs.begin() + (long)i);
        else ++i;
    if (!lb_setting_auto_repair()) return;
    static int every = 0;
    if (++every % 20) return;   // three times a second
    if (g_move_pending.load() || g_attack_pending.load() || g_repair_pending.load()) return;
    const uint32_t t = hud_local_team();
    if (!t) return;
    const uint32_t refs = bus_read_u32(t + 0xF8u);
    const uint32_t n = std::min<uint32_t>(512u, bus_read_u32(t + 0xFCu));
    struct B { uint32_t ref, e; int x, y; };
    std::vector<B> idle, hurt;
    for (uint32_t i = 0; check_in_ram(refs) && i < n; ++i) {
        const uint32_t ref = bus_read_u16(refs + 2u * i);
        const uint32_t e = hud_entity_ref(ref);
        if (!e || !hud_unit_live(e)) continue;
        const int cat = hud_unit_cat(e);
        const int x = bus_read_u8(e + 0x128u), y = bus_read_u8(e + 0x129u);
        if (cat == 1) {
            const uint32_t act = bus_read_u32(e + 0xF4u);
            if (bus_read_u32(e + 0xF8u) == 0u && check_in_ram(act) && bus_read_u32(act) == kVtIdleEngineerCmd)
                idle.push_back({ref, e, x, y});
        } else if (cat >= 7 && cat <= 19 && bus_read_u8(e + 0x22Eu) == 100u) {
            const uint32_t bp = unit_blueprint(e);
            const uint32_t hp = bus_read_u16(e + 0x1A0u), mx = bp ? bus_read_u16(bp + 0x62u) : 0u;
            if (hp > 0u && hp < mx) hurt.push_back({ref, e, x, y});
        }
    }
    if (idle.empty() || hurt.empty()) return;
    for (const B& b : idle) {
        bool sent = false;
        for (const RepairJob& j : g_repair_jobs)
            if (j.builder == b.ref) sent = true;
        if (sent) continue;   // its order may not have arrived yet
        int best = 1 << 30;
        const B* pick = nullptr;
        for (const B& h : hurt) {
            int busy = 0;
            for (const RepairJob& j : g_repair_jobs)
                if (j.building == h.ref) ++busy;
            if (busy >= 2) continue;
            const int d = std::max(std::abs(h.x - b.x), std::abs(h.y - b.y));
            if (d > 15) continue;
            const int key = (d << 16) | (int)(h.ref & 0xFFFFu);
            if (key < best) { best = key; pick = &h; }
        }
        if (!pick) continue;
        g_repair.x = (int)(pick->ref & 0xFFu);          // the building's ref: slot,
        g_repair.y = (int)((pick->ref >> 8) & 0xFFu);   // generation (not a tile; 020728EC)
        g_repair.n = 1;
        g_repair.slot[0] = (int)(b.ref & 0xFFu);
        g_repair_pending.store(1);
        g_repair_trust = 60;
        g_repair_jobs.push_back({pick->ref, b.ref, 600});   // 10 s
        if (aid_log()) std::fprintf(stderr, "[lb_repair] builder %04X -> building %04X at %d,%d (hp %u)\n", b.ref, pick->ref,
                     pick->x, pick->y, (unsigned)bus_read_u16(pick->e + 0x1A0u));
        std::fflush(stderr);
        return;   // one order per update
    }
}

// The player gave an order from the game's UI (a known UI submit site, seen at
// the submit hook, lb_coop_story.inc): the selected units that were chopping
// stop chopping.
extern "C" void coop_chop_player_order(void) {
    if (!g_chop.active) return;
    const uint32_t h = bus_read_u32(0x02158024u + 4u), n = bus_read_u32(0x02158024u + 8u);
    for (size_t i = 0; i < g_chop.u.size();) {
        bool sel = false;
        for (uint32_t k = 0; check_in_ram(h) && k < n && k < 96u; ++k)
            if (bus_read_u16(h + 2u * k) == g_chop.u[i].ref) sel = true;
        if (sel) {
            if (aid_log()) std::fprintf(stderr, "[lb_chop] unit %04X: the player's order, out\n", g_chop.u[i].ref);
            g_chop.u.erase(g_chop.u.begin() + (long)i);
        } else {
            ++i;
        }
    }
    std::fflush(stderr);
    if (g_chop.u.empty()) chop_end("the player's order");
}
extern "C" int lb_chop_active(void) { return g_chop.active; }

extern "C" void coop_chop_toggle(void) {
    if (g_chop.active) {
        chop_end("the button");
        chop_hint("Stopped chopping trees");
        return;
    }
    const uint32_t M = bus_read_u32(0x02156CB0u);
    const uint32_t A = chop_plane();
    if (!check_in_ram(M) || !check_in_ram(A)) return;
    g_chop = Chop{};
    g_chop.w = bus_read_u8(M + 0x14u);
    g_chop.h = bus_read_u8(M + 0x15u);
    g_chop.skip.assign((size_t)(g_chop.w * g_chop.h), 0);
    g_chop.sim = bus_read_u32(0x021553D8u);
    const uint32_t h = bus_read_u32(0x02158024u + 4u), n = bus_read_u32(0x02158024u + 8u);
    for (uint32_t i = 0; check_in_ram(h) && i < n && i < 32u; ++i) {
        const uint32_t ref = bus_read_u16(h + 2u * i);
        const uint32_t e = hud_entity_ref(ref);
        if (!e || !hud_unit_live(e) || !chop_can(e)) continue;
        ChopUnit cu;
        cu.ref = ref;
        cu.ox = bus_read_u8(e + 0x128u);
        cu.oy = bus_read_u8(e + 0x129u);
        g_chop.u.push_back(cu);
    }
    if (g_chop.u.empty()) { chop_hint("Select units that can attack to chop trees"); return; }
    g_chop.active = 1;
    std::fprintf(stderr, "[lb_chop] started with %d unit(s)\n", (int)g_chop.u.size());
    std::fflush(stderr);
    chop_hint("Chopping the trees around the selected units");
}

// Each battle view update.
extern "C" void coop_chop_tick(void) {
    if (g_chop_trust > 0) --g_chop_trust;
    if (!g_chop.active) return;
    if (bus_read_u32(0x021553D8u) != g_chop.sim) { chop_end("a new match"); return; }
    const uint32_t A = chop_plane();
    if (!check_in_ram(A)) return;
    bool issued = false;
    for (size_t i = 0; i < g_chop.u.size();) {
        ChopUnit& cu = g_chop.u[i];
        const uint32_t e = hud_entity_ref(cu.ref);
        if (!e || !hud_unit_live(e)) { g_chop.u.erase(g_chop.u.begin() + (long)i); continue; }
        const uint32_t act = bus_read_u32(e + 0xF4u), pend = bus_read_u32(e + 0xF8u);
        const uint32_t vt = check_in_ram(act) ? bus_read_u32(act) : 0u;
        const uint32_t pvt = check_in_ram(pend) ? bus_read_u32(pend) : 0u;
        if (cu.tx >= 0) {
            ++cu.age;
            // ours: an Attack order object that was not there when it was sent
            // (the previous tree's may still be running for a moment).
            if ((vt == kVtAttackEntityCmd && act != cu.old_act) || (pvt == kVtAttackEntityCmd && pend != cu.old_pend))
                cu.seen = 1;
            const bool idle = !pend && vt != kVtAttackEntityCmd;
            if (chop_cls(A, cu.tx, cu.ty) != 1) {
                ++g_chop.cleared;
                if (aid_log()) std::fprintf(stderr, "[lb_chop] unit %04X cleared %d,%d\n", cu.ref, cu.tx, cu.ty);
                cu.tx = -1;
            } else if (cu.seen && idle) {
                // its Attack ended with the tree standing: refused (gate 0x1F),
                // unreachable, or interrupted by the game (a fight). Skip it.
                // (The player's own orders are seen at the submit instead:
                // coop_chop_player_order.)
                g_chop.skip[(size_t)(cu.ty * g_chop.w + cu.tx)] = 1;
                std::fprintf(stderr, "[lb_chop] unit %04X gave up on %d,%d (now vt %08X)\n", cu.ref, cu.tx, cu.ty, vt);
                cu.tx = -1;
            } else if (!cu.seen && cu.age > 360) {   // the order never arrived (6 s)
                g_chop.skip[(size_t)(cu.ty * g_chop.w + cu.tx)] = 1;
                cu.tx = -1;
            }
        }
        if (cu.tx < 0 && !issued && !g_attack_pending.load()) {
            if (!chop_pick(A, cu, bus_read_u8(e + 0x128u), bus_read_u8(e + 0x129u))) {
                if (aid_log()) std::fprintf(stderr, "[lb_chop] unit %04X: no tree left in reach\n", cu.ref);
                g_chop.u.erase(g_chop.u.begin() + (long)i);
                continue;
            }
            g_attack.x = cu.tx;
            g_attack.y = cu.ty;
            g_attack.n = 1;
            g_attack.slot[0] = (int)(cu.ref & 0xFFu);
            cu.old_act = act;
            cu.old_pend = pend;
            g_attack_pending.store(1);
            g_chop_trust = 60;
            issued = true;
            if (aid_log()) std::fprintf(stderr, "[lb_chop] unit %04X -> tree %d,%d\n", cu.ref, cu.tx, cu.ty);
        }
        ++i;
    }
    std::fflush(stderr);
    if (g_chop.u.empty()) {
        char msg[96];
        std::snprintf(msg, sizeof msg, "Done chopping: %d tree%s cleared", g_chop.cleared, g_chop.cleared == 1 ? "" : "s");
        chop_end("no trees left in reach");
        chop_hint(msg);
    }
}

// Returns: 1 unload now (the caller presses 621), 2 a Move was queued, 0 refused.
extern "C" int coop_shore_start(void) {
    g_shore.active = 0;
    const uint32_t h = bus_read_u32(0x02158024u + 4u), n = bus_read_u32(0x02158024u + 8u);
    if (n != 1u || !check_in_ram(h)) { shore_hint("Select one loaded ship or transport"); return 0; }
    const uint32_t ref = bus_read_u16(h);
    const uint32_t e = hud_entity_ref(ref);
    const uint32_t cargo = e ? bus_read_u32(e + 0x104u) : 0u;
    if (!e || cargo == 0u || cargo > 32u) { shore_hint("Nothing on board to unload"); return 0; }
    const ShoreMap m = shore_map();
    const Mover ship = shore_mover(e);
    std::vector<Mover> pax;
    const uint32_t refs = bus_read_u32(e + 0x100u);
    for (uint32_t i = 0; check_in_ram(refs) && i < cargo; ++i) {
        const uint32_t pe = hud_entity_ref(bus_read_u16(refs + 2u * i));
        if (!pe || bus_read_u8(pe + 0x114u) != (ref & 0xFFu) || bus_read_u8(pe + 0x115u) != ((ref >> 8) & 0xFFu)) continue;
        const Mover pv = shore_mover(pe);
        if (pv.ok) pax.push_back(pv);
    }
    if (!m.ok || !ship.ok || pax.empty()) return 1;   // nothing to plan with: the game's own Unload All
    int sx = 0, sy = 0;
    shore_tile(e, &sx, &sy);
    if (shore_all_land(m, ship, sx, sy, pax)) return 1;   // all land from here
    // Breadth-first over reachable legal anchors, nearest first (y, then x, on ties).
    constexpr int R = 16, D = 2 * R + 1;
    std::vector<int> dist(D * D, -1);
    auto at = [&](int x, int y) -> int& { return dist[(y - sy + R) * D + (x - sx + R)]; };
    std::vector<std::pair<int, int>> q;
    q.push_back({sx, sy});
    at(sx, sy) = 0;
    int best = -1, bx = 0, by = 0;
    for (size_t i = 0; i < q.size(); ++i) {
        const int x = q[i].first, y = q[i].second, d = at(x, y);
        if (best >= 0 && d > best) break;
        if (d > 0 && shore_all_land(m, ship, x, y, pax)) {
            if (best < 0 || y < by || (y == by && x < bx)) { best = d; bx = x; by = y; }
            continue;
        }
        static const int kD[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto& st : kD) {
            const int nx = x + st[0], ny = y + st[1];
            if (std::abs(nx - sx) > R || std::abs(ny - sy) > R || at(nx, ny) >= 0) continue;
            if (!shore_fits(m, ship, nx, ny)) continue;
            at(nx, ny) = d + 1;
            q.push_back({nx, ny});
        }
    }
    if (best < 0) { shore_hint("No shore within reach where everyone can land"); return 0; }
    g_move = MoveReq{};
    g_move.x = bx;
    g_move.y = by;
    g_move.n = 1;
    g_move.slot[0] = (int)(ref & 0xFFu);
    g_move_pending.store(1);
    g_shore_trust = 30;
    g_shore = Shore{};
    g_shore.active = 1;
    g_shore.ref = ref;
    g_shore.bx = bx;
    g_shore.by = by;
    g_shore.sig = lb_selection_sig();
    std::fprintf(stderr, "[lb_shore] ship (%dx%d) at %d,%d with %d aboard: sailing to %d,%d, then unloading\n",
                 ship.fw, ship.fh, sx, sy, (int)pax.size(), bx, by);
    std::fflush(stderr);
    shore_hint("Sailing to the nearest shore, then unloading");
    return 2;
}

// Each battle view update. Returns 1 when the ship has arrived: the caller
// presses Unload All (621) for it.
extern "C" int coop_shore_tick(void) {
    if (g_shore_trust > 0) --g_shore_trust;
    if (!g_shore.active) return 0;
    const uint32_t e = hud_entity_ref(g_shore.ref);
    auto stop = [&](const char* why) {
        g_shore.active = 0;
        std::fprintf(stderr, "[lb_shore] cancelled: %s\n", why);
        std::fflush(stderr);
        if (why[0]) shore_hint(why);
        return 0;
    };
    if (!e || !hud_unit_live(e)) return stop("Shore unload cancelled: the ship is gone");
    if (lb_selection_sig() != g_shore.sig) return stop("Shore unload cancelled: the selection changed");
    if (bus_read_u32(e + 0x104u) == 0u) return stop("");
    if (++g_shore.ticks > 1200) return stop("Shore unload cancelled: the ship did not get there");
    int x = 0, y = 0;
    shore_tile(e, &x, &y);
    if (x == g_shore.lastx && y == g_shore.lasty) ++g_shore.still;
    else { g_shore.still = 0; if (g_shore.lastx >= 0) g_shore.moved = 1; }
    g_shore.lastx = x;
    g_shore.lasty = y;
    const int far = std::max(std::abs(x - g_shore.bx), std::abs(y - g_shore.by));
    if ((g_shore.moved || far <= 2) && g_shore.still >= 20) {
        g_shore.active = 0;
        std::fprintf(stderr, "[lb_shore] arrived at %d,%d (berth %d,%d): unloading\n", x, y, g_shore.bx, g_shore.by);
        std::fflush(stderr);
        return 1;
    }
    return 0;
}

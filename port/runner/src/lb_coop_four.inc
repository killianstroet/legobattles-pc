// ---- Four players in versus (ROADMAP §9; Sol batch 21; HANDOVER 2026-11-29) --
//
// The simulation already seats four (stage-2 builder 0x02083144 loops to 4; the
// command queues are four wide), but the native lobby and the data-sharing
// delivery stop at three, and two of their buffers have other data right after
// them, so a fourth record would overwrite it:
//   - the lobby records, 3 x 0x2C at 0x0215B814 (the packet 0x0215B898 follows);
//   - the received blocks, 3 x 0x8C at 0x0215BBC0, backing cleared as 0x200
//     (the join list 0x0215BDC0 follows).
// Both move to 0x023F9520..0x023F97FF, the unused stretch of the zero run above
// the heap between kModelExt's end (0x023F9520) and the teal block (0x023F9800),
// measured all zero during a 1v1v1 match (sweep/rb/run3/top-host.bin). It is
// claimed only while all zero, as the teal block is.
//
// The lifted code reads its literal-pool words from guest RAM at run time, so
// moving a buffer is rewriting those words (every pool word holding the old
// address, found by scripts/litusers.py over a RAM image). The loop bounds,
// clear sizes and the admission count are instruction immediates; a function
// whose bytes no longer match the lifted bank runs in the interpreter, which
// for menu/lobby code costs nothing that matters.
//
// Every word is checked against its stock value first; if any differs (another
// build, a mod), nothing is written. On by default; LB_FOUR=0 turns it off.
//
// NOT DONE HERE (stage 3): the lobby screens' rows. ClientLobby/HostLobby keep
// three 0x30-byte row objects inside the screen objects (row loops 0x020B5A16,
// 0x020B6742, 0x020BA446, 0x020BAFB4 stay at 3), so a fourth player is in the
// lobby and the match without a row on the lobby screen.
namespace {
constexpr uint32_t kFourBase = 0x023F9520u;
constexpr uint32_t kFourRecs = kFourBase;                  // 4 x 0x2C = 0xB0
constexpr uint32_t kFourBlocks = kFourBase + 0xB0u;        // 4 x 0x8C = 0x230
constexpr uint32_t kFourEnd = kFourBlocks + 0x230u;        // = 0x023F9800, the teal block
static_assert(kFourEnd == 0x023F9800u, "the four-player block must end at the teal block");
constexpr uint32_t kOldRecs = 0x0215B814u, kOldBlocks = 0x0215BBC0u;

struct FourWord { uint32_t addr, stock, want; uint8_t size; };
// Instruction immediates: 3 -> 4 (loop bounds), 0x84 -> 0xB0 (record clears),
// 0x200 -> 0x230 (block clear), 2 -> 3 (children admitted by the host).
const FourWord kFourCode[] = {
    // native lobby/data-sharing (ARM)
    {0x020F4800u, 0xE35C0003u, 0xE35C0004u, 4},   // present count
    {0x020F499Cu, 0xE3520003u, 0xE3520004u, 4},   // colour collision
    {0x020F4FB8u, 0xE3540003u, 0xE3540004u, 4},   // colour taken?
    {0x020F501Cu, 0xE3560003u, 0xE3560004u, 4},   // colour choice
    {0x020F4E74u, 0xE3550003u, 0xE3550004u, 4},   // dataset receive
    {0x020F4F60u, 0xE3540003u, 0xE3540004u, 4},   // presence
    {0x020F5900u, 0xE35A0003u, 0xE35A0004u, 4},   // block delivery
    {0x020F5948u, 0xE3560003u, 0xE3560004u, 4},   // block reset
    {0x020F5990u, 0xE3560003u, 0xE3560004u, 4},   // block reset
    {0x020F530Cu, 0xE3580003u, 0xE3580004u, 4},   // start packet: receive
    {0x020F5B6Cu, 0xE35A0003u, 0xE35A0004u, 4},   // start packet: build
    {0x020F4628u, 0xE3A02084u, 0xE3A020B0u, 4},   // record clear 0x84 -> 0xB0
    {0x020F5FDCu, 0xE3A02084u, 0xE3A020B0u, 4},
    {0x020F653Cu, 0xE3A02084u, 0xE3A020B0u, 4},
    {0x020F65C0u, 0xE3A02C02u, 0xE3A02E23u, 4},   // block clear 0x200 -> 0x230
    // lobby screens' record loops (Thumb): records 1.. (or 0..) up to the count.
    // NOT 0x020BA688/0x020BA6FA: that function (Continue, 0x020BA65C) is hooked by
    // the port, which runs its lifted body; see coop_four_host_continue.
    {0x020B9052u, 0x2803u, 0x2804u, 2},
    {0x020B92EEu, 0x2803u, 0x2804u, 2},
    {0x020BB048u, 0x2803u, 0x2804u, 2},
    // match load with four armies (Sol batch 23): the game's sheet-object and
    // request-record heaps (constructors 0x02031ABC / 0x02031B04, made once at
    // boot by 0x020F683C): 45 -> 96 objects of 0xA0, 64 -> 512 records of 0x0C.
    // With fewer than four free objects the port's overflow path reuses slot 0
    // without a completion (0x020352B4 skips the callback), and loading waits forever.
    {0x02031AD8u, 0xE3A0102Du, 0xE3A01060u, 4},
    {0x02031B20u, 0xE3A01040u, 0xE3A01C02u, 4},   // 512 (128+10 ran out just after the first tick)
    // the Join screen lists/accepts a game while the host's game info byte 0x0B
    // (players connected - 1, written at 0x020F5F70) is <= 1; <= 2 for a fourth
    {0x020BB8DAu, 0x2801u, 0x2802u, 2},
    {0x020BB90Eu, 0x2801u, 0x2802u, 2},
    // the ordinary host route's children (0x020F5FC0 -> byte 0x0214FE48)
    {0x020C74F2u, 0x2002u, 0x2003u, 2},
    // The pause ScoreScreen's fourth row (Sol batch 35 Q2; 2026-12-02). Its three
    // 0x30-byte rows sat at +0x40..+0xCF with the count/time/header fields at
    // +0xD0..+0xDF; a fourth at +0xD0 would overlap them, and Thumb cannot reach
    // +0x100 in one instruction. So the ROWS move: four at +0xE0..+0x19F, the
    // tail fields stay. Every row base is one "adds Rd,#0x40" (now #0xE0); the
    // allocation (0x0204C6E4 reads only r0) is 0xD0 << 1. Patched functions run
    // in the interpreter (none of them is hooked by the port).
    {0x020D757Cu, 0x3040u, 0x30E0u, 2},   // constructor: rows at +0xE0
    {0x020D757Eu, 0x2103u, 0x2104u, 2},   // .. four of them
    {0x020D75E8u, 0x20E0u, 0x20D0u, 2},   // factory: movs r0,#0xD0
    {0x020D75EAu, 0x2230u, 0x0040u, 2},   // .. lsls r0,r0,#1: 0x1A0 (r2 unused by the allocator)
    {0x020D7854u, 0x3042u, 0x30E2u, 2},   // init: each row's +2
    {0x020D785Cu, 0x2A03u, 0x2A04u, 2},   // .. four rows
    {0x020D7968u, 0x3040u, 0x30E0u, 2},   // fill: row base
    {0x020D7984u, 0x1828u, 0x1838u, 2},   // fill: row i's +0x10 from r7 = screen+0xD0 ..
    {0x020D7986u, 0x6D00u, 0x6A00u, 2},   // .. ldr r0,[r0,#0x20] (was [screen+0x30i+0x50])
    {0x020D79A6u, 0x1828u, 0x1838u, 2},   // the same, second read
    {0x020D79A8u, 0x6D00u, 0x6A00u, 2},
    {0x020D7C94u, 0x3440u, 0x34E0u, 2},   // binding: row base
    // binding: names 0x11E..0x121 and ranks 0x32D..0x330 (were ..0x120/..0x32F);
    // row = ID - first, as before (0x020D7D28/0x020D7D48)
    {0x020D7CC0u, 0x4288u, 0x3101u, 2},   // adds r1,#1   (0x121)
    {0x020D7CC2u, 0xDC50u, 0x4288u, 2},   // cmp r0,r1
    {0x020D7CC4u, 0x1E89u, 0xDC4Fu, 2},   // bgt -> 0x020D7D66 (not a row)
    {0x020D7CC6u, 0x4288u, 0x3903u, 2},   // subs r1,#3   (0x11E)
    {0x020D7CC8u, 0xDB4Du, 0x4288u, 2},   // cmp r0,r1
    {0x020D7CCAu, 0x4938u, 0xDB4Cu, 2},   // blt -> 0x020D7D66
    {0x020D7CCCu, 0x4288u, 0xE02Cu, 2},   // b -> 0x020D7D28 (name row)
    {0x020D7CF2u, 0x4288u, 0x3101u, 2},   // adds r1,#1   (0x330)
    {0x020D7CF4u, 0xDC37u, 0x4288u, 2},   // cmp r0,r1
    {0x020D7CF6u, 0x1E89u, 0xDC36u, 2},   // bgt -> 0x020D7D66
    {0x020D7CF8u, 0x4288u, 0x3903u, 2},   // subs r1,#3   (0x32D)
    {0x020D7CFAu, 0xDB34u, 0x4288u, 2},   // cmp r0,r1
    {0x020D7CFCu, 0x492Du, 0xDB33u, 2},   // blt -> 0x020D7D66
    {0x020D7CFEu, 0x4288u, 0xE023u, 2},   // b -> 0x020D7D48 (rank row)
    {0x020D7E6Au, 0x3640u, 0x36E0u, 2},   // per-frame update: row base
    {0x020D7F46u, 0x3040u, 0x30E0u, 2},   // destructor: rows ..
    {0x020D7F48u, 0x2103u, 0x2104u, 2},   // .. four
    {0x020D7F6Au, 0x3040u, 0x30E0u, 2},   // deleting destructor: rows ..
    {0x020D7F6Cu, 0x2103u, 0x2104u, 2},   // .. four
};
// The fourth row's two TextWidgets (rank 0x330, name 0x121) are added to
// UI/Game/ScoreScreen.bin in the cartridge image (lb_mods.cpp, before boot);
// without them row 3 has no widgets and the count stays capped at 3.
int g_score4_layout = 0;
// Literal-pool words holding the moved buffers' addresses (RAM image of a test
// copy at the title, 0x02000000..0x0214A000; 2026-11-29).
struct FourLit { uint32_t addr, stock; };
const FourLit kFourLits[] = {   // 44 words: every pool word the code loads, = every such word in 0x02000000..0x0214A000; no overlay holds one
    {0x020B60F4u, 0x0215B814u}, {0x020B62E8u, 0x0215B814u}, {0x020B67B4u, 0x0215B814u},
    {0x020B69F0u, 0x0215B814u}, {0x020B9114u, 0x0215B814u}, {0x020B9358u, 0x0215B814u},
    {0x020BA400u, 0x0215B814u}, {0x020BA784u, 0x0215B814u}, {0x020BB090u, 0x0215B814u},
    {0x020BB180u, 0x0215B814u}, {0x020F4764u, 0x0215B814u}, {0x020F480Cu, 0x0215B814u},
    {0x020F4838u, 0x0215B814u}, {0x020F49E0u, 0x0215B814u}, {0x020F4AF4u, 0x0215B814u},
    {0x020F4FC8u, 0x0215B814u}, {0x020F5044u, 0x0215B814u}, {0x020F5704u, 0x0215B814u},
    {0x020F57B8u, 0x0215B814u}, {0x020F5D74u, 0x0215B814u}, {0x020F6094u, 0x0215B814u},
    {0x020F65ECu, 0x0215B814u},
    {0x020B60FCu, 0x0215B820u}, {0x020B62F0u, 0x0215B820u}, {0x020B69F8u, 0x0215B820u},
    {0x020B911Cu, 0x0215B820u}, {0x020BA7A0u, 0x0215B820u}, {0x020BB188u, 0x0215B820u},
    {0x020F49ECu, 0x0215B820u}, {0x020F4AFCu, 0x0215B820u}, {0x020F5720u, 0x0215B820u},
    {0x020F60A0u, 0x0215B820u},
    {0x020B6100u, 0x0215B834u}, {0x020B62F4u, 0x0215B834u}, {0x020B69FCu, 0x0215B834u},
    {0x020B9120u, 0x0215B834u}, {0x020BA7A4u, 0x0215B834u}, {0x020BB18Cu, 0x0215B834u},
    {0x020B9124u, 0x0215B840u}, {0x020BA788u, 0x0215B840u},
    {0x020F4774u, 0x0215BBC0u}, {0x020F59ACu, 0x0215BBC0u}, {0x020F5DA4u, 0x0215BBC0u},
    {0x020F65FCu, 0x0215BBC0u},
};
// The model-completion array: 12 u32 at 0x02152000, live view globals right after
// (0x02152030/34). Sixteen models (four armies x four) write past it (0x0203669C..
// 0x020366B8: [0x02152000 + 4*remaining], no bound) and the cleanup 0x020366D8
// walks them all. Both literals that name it (0x020366D4, 0x02036728; no overlay
// holds the address) move to 24 entries at 0x023F9B00, the free stretch between
// the mines extension (0x023F9A00 + 22*8 = 0x023F9AB0) and the map-mark copy
// (0x023F9C00); measured zero in a match (sweep/rb/run3/top-host.bin).
constexpr uint32_t kFourModelDone = 0x023F9B00u, kFourModelDoneEnd = 0x023F9B60u;
const FourLit kFourModelLits[] = {{0x020366D4u, 0x02152000u}, {0x02036728u, 0x02152000u}};
// The pause menu's ScoreScreen (Sol batch 27) has three embedded rows (0x020D75E8,
// allocation 0xE0) but its fill loop 0x020D786C (0x020D795C..0x020D79EA) runs to the
// result count, byte +0x12 of 0x021571E4: with four players it reads [screen+0xE0],
// past the object. Both loads take that base from ONE pool word, 0x020D79FC (no other
// code uses it); it is pointed at a port copy whose count the tick keeps at
// min(count, 3). The final results screen (SkirmishScore) has four rows and keeps
// reading the real count.
constexpr uint32_t kFourScoreLit = 0x020D79FCu, kFourScoreHdr = 0x023F9B60u;   // .. +0x20, zero

uint32_t four_moved(uint32_t old) {
    return old >= kOldBlocks ? kFourBlocks + (old - kOldBlocks) : kFourRecs + (old - kOldRecs);
}
int g_four_state = 0;   // 0 not yet, 1 on, -1 refused
}  // namespace

extern "C" int coop_four_on(void) { return g_four_state == 1; }

// The players a lobby this PC hosts now takes, this PC included: 2 while a story
// mission is armed for co-op (story co-op has one partner: Sol batch 33 Q2), else 4
// with four players on, else the stock 3. Read when hosting starts (the admission
// in lb_vwh.cpp) and when the lobby is listed (lb_net.cpp).
extern "C" int lb_lobby_seats(void) {
    if (coop_story_want() >= 0) return 2;
    return g_four_state == 1 ? 4 : 3;
}

namespace { void four_art_tick(); void four_fog_tick(); }
extern "C" int coop_four_pairing_frozen(void);
extern "C" void coop_four_tick(void) {
    if (g_four_state == 1) {   // the pause ScoreScreen's copy of the result count: 4 rows with the layout's fourth
        const uint32_t n = bus_read_u8(0x021571E4u + 0x12u);
        const uint32_t cap = g_score4_layout ? 4u : 3u;
        bus_write_u8(kFourScoreHdr + 0x12u, (uint8_t)(n > cap ? cap : n));
        four_art_tick();
        four_fog_tick();
        {   // part 1 nopped it with a pairing; the final ranks (batch 32) replace that: stock
            const uint16_t cur = (uint16_t)bus_read_u16(0x020C58DAu);
            if (cur == 0x46C0u) bus_write_u16(0x020C58DAu, 0xD107u);
        }
        return;
    }
    if (g_four_state != 0) return;
    // On by default since v6 (owner, 2026-12-01: one build for story and versus);
    // LB_FOUR=0 turns it off (the stock three-player lobby, for comparison runs).
    static const bool want = [] {
        const char* v = std::getenv("LB_FOUR");
        return !(v && v[0] == '0' && v[1] == 0);
    }();
    if (!want) { g_four_state = -1; return; }
    // The ARM9 image is in once its LOWEST patched word holds its stock value: the
    // boot unpacks the image from the top down (2026-11-29: at the first tick
    // 0x020B60F4 was in but 0x020366D4 was not), so wait for 0x02031AD8 too.
    if (bus_read_u32(kFourLits[0].addr) != kFourLits[0].stock) return;
    if (bus_read_u32(0x02031AD8u) != 0xE3A0102Du || bus_read_u32(0x020366D4u) != 0x02152000u) return;
    const char* why = nullptr;
    for (uint32_t a = kFourBase; a < kFourEnd && !why; a += 4u)
        if (bus_read_u32(a) != 0u) why = "the block 0x023F9520..0x023F97FF is not all zero";
    for (uint32_t a = kFourModelDone; a < kFourModelDoneEnd && !why; a += 4u)
        if (bus_read_u32(a) != 0u) why = "the block 0x023F9B00..0x023F9B5F is not all zero";
    for (uint32_t a = kFourScoreHdr; a < kFourScoreHdr + 0x20u && !why; a += 4u)
        if (bus_read_u32(a) != 0u) why = "the block 0x023F9B60..0x023F9B7F is not all zero";
    if (!why && bus_read_u32(kFourScoreLit) != 0x021571E4u) why = "the ScoreScreen literal is not the stock one";
    for (const FourLit& l : kFourModelLits) {
        if (why) break;
        if (bus_read_u32(l.addr) != l.stock) why = "a model-array literal is not the stock one";
    }
    for (const FourWord& w : kFourCode) {
        if (why) break;
        const uint32_t cur = w.size == 4 ? bus_read_u32(w.addr) : bus_read_u16(w.addr);
        if (cur != w.stock) why = "an instruction is not the stock one";
    }
    for (const FourLit& l : kFourLits) {
        if (why) break;
        if (bus_read_u32(l.addr) != l.stock) why = "a literal is not the stock one";
    }
    if (why) {
        g_four_state = -1;
        std::fprintf(stderr, "[lb_coop_four] four players NOT enabled: %s\n", why);
        std::fflush(stderr);
        return;
    }
    for (const FourWord& w : kFourCode) {
        if (w.size == 4) bus_write_u32(w.addr, w.want);
        else bus_write_u16(w.addr, (uint16_t)w.want);
    }
    for (const FourLit& l : kFourLits) bus_write_u32(l.addr, four_moved(l.stock));
    for (const FourLit& l : kFourModelLits) bus_write_u32(l.addr, kFourModelDone);
    bus_write_u32(kFourScoreLit, kFourScoreHdr);
    std::fprintf(stderr, "[lb_coop_four] model-completion array -> %08X (24 entries); sheet heaps "
                 "%s at patch time (%08X)", kFourModelDone,
                 bus_read_u32(0x02151EB8u) ? "ALREADY BUILT: the 96/512 counts come too late"
                                           : "not built yet: they are built with 96/512",
                 bus_read_u32(0x02151EB8u));
    std::fputc('\n', stderr);
    g_four_state = 1;
    std::fprintf(stderr, "[lb_coop_four] four players: %d instructions patched, %d literals moved "
                 "(lobby records -> %08X, received blocks -> %08X)\n",
                 (int)(sizeof kFourCode / sizeof kFourCode[0]), (int)(sizeof kFourLits / sizeof kFourLits[0]),
                 kFourRecs, kFourBlocks);
    std::fflush(stderr);
}

// ---- The fourth player's army record (Sol batch 22) ---------------------------
// Versus seating (0x020F538C loop) takes each player's custom faction object by
// id 0x84 + ordinal (0x020F53B4: add r10,r8,#0x84) and also stores r10 as that
// player's faction (0x020F5470 -> 0x02045670). The custom registry holds five
// objects, ids 0x82..0x86 (0x02002838; 0x02002A14 accepts 0x82 <= id < 0x87);
// 0x87 is the NO-FACTION sentinel (0x02002D58, 0x02009FA4, 0x02045694/5708,
// 0x020A58CA), so ordinal 3 cannot be 0x87. 0x82 ("CustomWiFiPlayerA") is a
// complete custom object that versus never seats: ordinal 3 takes it, both in
// r0 (the lookup) and r10 (the stored faction). Menu/profile choices are left
// alone (they are saved-choice indices, not seats).
extern "C" void coop_four_faction_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020029DCu);
    if (g_four_state == 1 && g_cpu.R[14] == 0x020F53C0u && g_cpu.R[0] == 0x87u &&
        g_cpu.R[10] == 0x87u) {
        g_cpu.R[0] = 0x82u;
        g_cpu.R[10] = 0x82u;
        static int said = 0;
        if (said++ < 4) {
            std::fprintf(stderr, "[lb_coop_four] seating: the fourth player's army is custom "
                         "faction 0x82 (0x87 is the no-faction sentinel)");
            std::fputc('\n', stderr);
            std::fflush(stderr);
        }
    }
    if (original) original();
}

// The port's roster hooks read a player number as faction id - 0x84.
extern "C" int coop_four_player_of(unsigned id) {
    if (g_four_state == 1 && id == 0x82u) return 3;
    return (int)id - 0x84;
}

// ---- Two patched functions that the port already hooks -------------------------
// A port hook reaches the original through lb_dispatch_original, i.e. the LIFTED
// body, which skips the byte validation, so instruction patches inside these two
// functions never run (2026-11-29: the Continue check counted 2 joiners against 3
// connected on every press). Their four-player parts are done here instead.
//
// 1. The host lobby's Continue (0x020BA65C, hooked by coop_host_start_override):
//    its lifted loop counts ready joiners in records 1..2 only (0x020BA688) and
//    compares that with the connected count (0x020F6684 at 0x020BA690); its colour
//    loop copies records 0..2 to setup+0xDC (0x020BA6FA). Here: the real check over
//    records 1..3 first (every present record ready, present count = connected
//    joiners); declined like the native not-ready path when it fails; otherwise
//    record 3's colour is written, and the lifted compare is let through.
namespace { bool g_four_continue_ok = false; }

extern "C" int coop_four_host_continue(uint32_t lobby) {
    g_four_continue_ok = false;
    if (g_four_state != 1) return 0;
    int present = 0;
    for (uint32_t i = 1; i < 4u; ++i) {
        const uint32_t rec = kFourRecs + 0x2Cu * i;
        if (!(bus_read_u8(rec + 0x21u) & 1u)) continue;
        ++present;
        if (!(bus_read_u8(rec + 0x20u) & 1u)) return 1;     // a joiner not ready
    }
    const uint32_t joiners = bus_read_u16(0x02158AEAu) & ~1u;   // WH bitmap, the host's members
    int connected = 0;
    for (uint32_t b = joiners; b; b &= b - 1u) ++connected;
    if (present == 0 || present != connected) return 1;
    const uint32_t setup = bus_read_u32(lobby + 0x4Cu);
    const uint32_t rec3 = kFourRecs + 0x2Cu * 3u;
    if (guest_ptr(setup) && (bus_read_u8(rec3 + 0x21u) & 1u))
        bus_write_u32(setup + 0xDCu + 4u * 3u, (bus_read_u8(rec3 + 0x20u) >> 2) & 7u);
    g_four_continue_ok = true;
    std::fprintf(stderr, "[lb_coop_four] Continue: %d joiners present and ready, %d connected\n",
                 present, connected);
    std::fflush(stderr);
    return 0;
}

// The lifted compare at 0x020BA694 counts records 1..2 (stock bound, either
// tier) against popcount(WM_GetConnectedAIDs) from 0x020F6684 (its call returns
// to 0x020F6690). With three joiners and the check above passed, the bridge's
// answer to that one query is the two record-1..2 joiners (lb_vwh.cpp).
extern "C" uint32_t coop_four_connected(uint32_t bits) {
    if (!g_four_continue_ok || g_cpu.R[14] != 0x020F6690u) return bits;
    g_four_continue_ok = false;
    int n = 0;
    for (uint32_t b = bits; b; b &= b - 1u) ++n;
    return n == 3 ? (bits & 0x6u) : bits;
}

// 2. The network reset (0x020F6520, hooked by coop_net_reset_override) clears the
//    records as 0x84 bytes (0x020F653C) and the blocks as 0x200 (0x020F65C0)
//    whichever tier runs it (those two patches stay for the interpreted case): the
//    rest of the four-wide blocks is cleared here, BEFORE the original (a hook's
//    original is a tail call that can return before the body has run).
extern "C" void coop_four_after_net_reset(void) {
    if (g_four_state != 1) return;
    for (uint32_t a = kFourRecs + 0x84u; a < kFourRecs + 0xB0u; a += 4u) bus_write_u32(a, 0u);
    for (uint32_t a = kFourBlocks + 0x200u; a < kFourBlocks + 0x230u; a += 4u) bus_write_u32(a, 0u);
}

// ---- A sheet reload by slot number, for the extension slots -------------------
// 0x0202E3B4 (manager r0, slot r1) reloads the sheet [manager + 4 + 4*slot]
// (0x0202E3C0/3C4) and, for slot < 33, rewrites its hash. The port's sprite-pool
// extension (lb_patches.cpp, kSprExt) puts sheets that find no native slot at
// indices 51.. of its own table, and redirected only Unit_BuildBillboard's read;
// with a fourth army those indices reach this reload in the first match ticks and
// it read past the manager's 51 slots into its other fields (2026-11-29: a sheet
// "object" 0x1A000000, then writes over the ITCM). For slot >= 51 while the
// extension is live, the manager argument becomes kSprExt - 4, so the read is
// kSprExt[slot]; the manager is not used again for slot >= 33 (0x0202E3E4).
extern "C" void coop_four_sheet_reload_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x0202E3B4u);
    const uint32_t slot = g_cpu.R[1];
    if (g_four_state == 1 && slot >= (uint32_t)kSprMgrSlots &&
        (!spr_ext_is_live() || slot >= (uint32_t)kSprExtMax || !bus_read_u32(kSprExt + 4u * slot))) {
        lb_override_return();   // an extension slot with no sheet: nothing to reload (Sol batch 28)
        return;
    }
    if (spr_ext_is_live() && slot >= (uint32_t)kSprMgrSlots && slot < (uint32_t)kSprExtMax &&
        g_cpu.R[0] == bus_read_u32(kSprMgr)) {
        g_cpu.R[0] = kSprExt - 4u;
        static int said = 0;
        if (said++ < 4) {
            std::fprintf(stderr, "[lb_coop_four] sheet reload of extension slot %u: read from the "
                         "extension table", slot);
            std::fputc('\n', stderr);
            std::fflush(stderr);
        }
    }
    if (original) original();
}

// ---- The fourth army's hero sheet (Sol batch 24) --------------------------------
// 0x0202DE70 returns a team's hero sheet slot as u32 0x0214415C[handle] = [0,11,22];
// handle 3 reads the next word, the pointer 0x02144158, which the billboard masks
// to slot 0x58 = 88 (0x0203AD24/AD38) and the hero animation/reload producers
// (0x0205A764/0x0205A900 -> event+0x1C -> 0x02031764) carry as-is. The fourth
// army's hero sheet is in an extension slot (the first kind-0 sheet that found no
// native slot; 61 in run4-four-sync): handle 3 answers that slot.
namespace { int g_four_hero_slot = -1; }
void coop_four_pend_clear();
extern "C" void coop_four_hero_reset(void) { g_four_hero_slot = -1; coop_four_pend_clear(); }

extern "C" void coop_four_note_ext_sheet(unsigned kind, int idx) {
    if (g_four_state == 1 && kind == 0u && idx >= kSprMgrSlots) g_four_hero_slot = idx;
}

extern "C" void coop_four_hero_slot_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x0202DE70u);
    if (g_four_state == 1 && g_cpu.R[1] == 3u) {
        // Live: the hero's extension slot. Otherwise (the pause unloads every army
        // sheet, Sol batch 28) slot 0, empty while unloaded, so the update is skipped
        // as for teams 0..2; never the native table's word 0x02144158.
        const bool live = g_four_hero_slot >= kSprMgrSlots && spr_ext_is_live();
        g_cpu.R[0] = live ? (uint32_t)g_four_hero_slot : 0u;
        static int said = 0;
        if (said++ < 2) {
            std::fprintf(stderr, "[lb_coop_four] the fourth army's hero sheet: %s %d "
                         "(the table at 0x0214415C has three)", live ? "extension slot" : "unloaded, slot",
                         (int)g_cpu.R[0]);
            std::fputc(10, stderr);
            std::fflush(stderr);
        }
        lb_override_return();
        return;
    }
    if (original) original();
}

// ---- One building atlas per army for the armies beyond three (Sol batch 25) ------
// The native allocator 0x0202DD18 gives an army's building sheets (categories 7..16,
// kind 4) ONE slot: same file-name hash ([0x02151E04+slot] = CRC-32 of the name,
// 0x020EF5E0) -> the occupied slot is returned (0x0202DDD8..0x0202DE0C), and the
// mounted unit finds that sheet through the exact lookup 0x0202DE80. An army past
// the native 33 slots (ordinal 3) misses both, and the port's overflow path gave each
// request its own extension slot: ten building copies + one mounted copy of the same
// 32 KiB atlas, ~680 KiB of army sprite textures against the 512 KiB pool, whose
// allocator returns key 0 when full (0x020F9BDC) -> uploads to texture address 0
// (the owner's yellow 2x2 brick pickup drawn as red stripes, 2026-11-29). Here the
// overflow path reuses one extension slot per (army, name hash) for building
// categories, and the exact lookup finds it for the mounted unit.
namespace {
struct FourShared { uint32_t army, hash; int idx; };
FourShared g_four_shared[32];
int g_four_shared_n = 0;
bool four_building(uint32_t cat) { return cat >= 7u && cat <= 16u; }
int four_shared_find(uint32_t army, uint32_t hash) {
    for (int i = 0; i < g_four_shared_n; ++i)
        if (g_four_shared[i].army == army && g_four_shared[i].hash == hash) return g_four_shared[i].idx;
    return -1;
}
}  // namespace

// CRC-32 of a guest String's characters, as 0x020EF5E0 computes it: init ~0, table
// at [0x0215867C], per char crc = T[(crc ^ c) & 0xFF] ^ (crc >> 8), result ~crc.
extern "C" uint32_t coop_four_name_hash(uint32_t str) {
    // The String is usually on the stack, in DTCM (Sol batch 26): check_in_ram, not guest_ptr.
    if (g_four_state != 1 || !check_in_ram(str)) return 0u;   // 0 = unreadable or empty: never shared
    const uint32_t chars = bus_read_u32(str + 8u), table = bus_read_u32(0x0215867Cu);
    if (!check_in_ram(chars) || !guest_ptr(table)) return 0u;
    uint32_t crc = 0xFFFFFFFFu;
    for (uint32_t i = 0; i < 256u; ++i) {
        const int8_t c = (int8_t)bus_read_u8(chars + i);
        if (!c) break;
        crc = bus_read_u32(table + 4u * ((crc ^ (uint32_t)(uint8_t)c) & 0xFFu)) ^ (crc >> 8);
    }
    return ~crc;
}

extern "C" void coop_four_shared_reset(void) {
    g_four_shared_n = 0;
    coop_four_hero_reset();   // a new sprite load: the fourth hero's slot is found again
}

// The overflow path, before it creates an extension slot: an existing loaded slot
// for this army's building file, or -1.
extern "C" int coop_four_shared_slot(uint32_t army, uint32_t cat, uint32_t hash) {
    if (g_four_state != 1 || !four_building(cat) || !hash) return -1;
    const int idx = four_shared_find(army, hash);
    if (idx < kSprMgrSlots || !bus_read_u32(kSprExt + 4u * (uint32_t)idx)) return -1;
    static int said = 0;
    if (said++ < 4) {
        std::fprintf(stderr, "[lb_coop_four] army %u's building sheet (hash %08X) shares extension "
                     "slot %d", army, hash, idx);
        std::fputc(10, stderr);
        std::fflush(stderr);
    }
    return idx;
}
extern "C" void coop_four_note_shared(uint32_t army, uint32_t cat, uint32_t hash, int idx) {
    if (g_four_state != 1 || !four_building(cat) || !hash || four_shared_find(army, hash) >= 0) return;
    if (g_four_shared_n < 32) g_four_shared[g_four_shared_n++] = {army, hash, idx};
}

// The mounted unit's exact lookup 0x0202DE80 (manager r0, army r1, category r2,
// name r3, out = [sp]): for an army whose building sheet is shared above, the same
// sheet, as the native hit does (0x0202DF28..0x0202DF40: *out = sheet, return 1).
// The mounted loader then skips its pending increment and load (0x020351D4).
extern "C" void coop_four_exact_lookup_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x0202DE80u);
    const uint32_t army = g_cpu.R[1], cat = g_cpu.R[2];
    if (g_four_state == 1 && army >= 3u && (cat == 4u || four_building(cat))) {
        const int idx = four_shared_find(army, coop_four_name_hash(g_cpu.R[3]));
        const uint32_t sheet = idx >= kSprMgrSlots ? bus_read_u32(kSprExt + 4u * (uint32_t)idx) : 0u;
        const uint32_t out = bus_read_u32(g_cpu.R[13]);
        if (sheet && check_in_ram(out)) {   // out is on the stack (DTCM)
            bus_write_u32(out, sheet);
            g_cpu.R[0] = 1u;
            std::fprintf(stderr, "[lb_coop_four] army %u's mounted sheet: the shared building sheet "
                         "(extension slot %d)", army, idx);
            std::fputc(10, stderr);
            std::fflush(stderr);
            lb_override_return();
            return;
        }
    }
    if (original) original();
}

// ---- Where a lobby record is, for the port's own readers ------------------------
// Player p's native lobby record (0x2C bytes: name +0, colour/ready +0x20, presence
// +0x21): the moved four-record block while four players is on, else the stock
// three; 0 when p has no record. (lb_matchpic.cpp's names/colours used the stock
// base and three players; Sol batch 27.)
extern "C" uint32_t coop_four_lobby_rec(int p) {
    if (g_four_state == 1) return p >= 0 && p < 4 ? kFourRecs + 0x2Cu * (uint32_t)p : 0u;
    return p >= 0 && p < 3 ? 0x0215B814u + 0x2Cu * (uint32_t)p : 0u;
}

// ---- Player 4 in the lobby, as a port-drawn line (Sol batch 27 Q1, option c) ------
// The lobby screens embed three 0x30-byte rows with live fields right after them
// (ClientLobby 0x104 bytes, HostLobby 0x108), so there is no native fourth row. The
// overlay draws player 4's name, colour and ready state from moved record 3 while a
// lobby screen is the one updating (screen_update_override -> coop_four_note_screen).
namespace { uint32_t g_four_frames = 0, g_four_lobby_seen = 0xFFFFFFF0u; }

extern "C" void coop_four_note_screen(uint32_t screen) {
    if (g_four_state != 1) return;
    ++g_four_frames;
    const uint32_t vt = guest_ptr(screen) ? bus_read_u32(screen) : 0u;
    if (vt == 0x0214CA84u || vt == 0x0214C454u) g_four_lobby_seen = g_four_frames;   // Host/ClientLobby
}

// 1 when a lobby screen is showing and player 4 is present: name (up to 11 chars),
// colour index (record +0x20 bits 2..4), ready (bit 0).
extern "C" int coop_four_lobby_line(char* name, int cap, int* colour, int* ready) {
    if (g_four_state != 1 || g_four_frames - g_four_lobby_seen > 4u || cap < 12) return 0;
    const uint32_t rec = kFourRecs + 0x2Cu * 3u;
    if (!(bus_read_u8(rec + 0x21u) & 1u)) return 0;
    int n = 0;
    for (; n < 11; ++n) {
        const uint8_t c = bus_read_u8(rec + (uint32_t)n);
        if (c < 0x20 || c > 0x7E) break;
        name[n] = (char)c;
    }
    name[n] = 0;
    const uint8_t f = bus_read_u8(rec + 0x20u);
    *colour = (f >> 2) & 7;
    *ready = f & 1;
    return 1;
}

// ---- Hero animation updates for extension slots (Sol batch 28 Q3) -------------------
// 0x02031764 (manager r0, slot r2): reads [manager+4+4*slot] and its busy byte +0x89
// before the reload 0x0202E3B4; a busy sheet's request goes to the manager's three
// pending buckets +0xD0..+0xD8 (0x02031738 maps 0/11/22). For an extension slot: no
// sheet (unloaded, e.g. during the pause) -> skip, as for an empty native cell; busy ->
// drop this one update (no fourth bucket exists; +0xDC is the suspension flag); ready
// -> the manager argument becomes kSprExt - 4, so the cell read is kSprExt[slot]. The
// ready path passes it only to 0x020316E8 (ignores it) and the reload 0x0202E3B4 (reads
// the same cell; slot >= 33 touches nothing else).
namespace {
struct FourPend { bool on; uint32_t slot, a, b, c; };
struct FourReplay { bool on; uint32_t mgr, lr, sp; };
FourPend g_four_pend{};
FourReplay g_four_replay{};
}  // namespace

extern "C" void coop_four_hero_update_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x02031764u);
    const uint32_t slot = g_cpu.R[2];
    if (g_four_state == 1 && slot >= (uint32_t)kSprMgrSlots && g_cpu.R[0] == bus_read_u32(kSprMgr)) {
        const uint32_t sheet = spr_ext_is_live() && slot < (uint32_t)kSprExtMax
                                   ? bus_read_u32(kSprExt + 4u * slot) : 0u;
        if (!guest_ptr(sheet) || bus_read_u8(sheet + 0x89u)) {
            // Sol batch 30 Q3: a busy sheet's update is kept (the latest only, as a
            // native bucket keeps it) and replayed by the ready drain below; with
            // no sheet it is dropped, as for an empty native cell.
            if (guest_ptr(sheet))
                g_four_pend = FourPend{true, slot, g_cpu.R[1], g_cpu.R[3], bus_read_u32(g_cpu.R[13])};
            else
                g_four_pend.on = false;
            static int said = 0;
            if (said++ < 4) {
                std::fprintf(stderr, "[lb_coop_four] hero update for extension slot %u %s",
                             slot, guest_ptr(sheet) ? "kept (sheet busy)" : "skipped (not loaded)");
                std::fputc(10, stderr);
                std::fflush(stderr);
            }
            lb_override_return();
            return;
        }
        g_cpu.R[0] = kSprExt - 4u;
    }
    if (original) original();
}

void coop_four_pend_clear() { g_four_pend.on = false; g_four_replay.on = false; }

// ---- The kept hero update, replayed when its sheet is ready (Sol batch 30 Q3) ------
// 0x0202E418 (manager r0) is the ready drain: unless suspended (+0xDC) it replays each
// native bucket whose sheet is loaded and idle through 0x02031764(manager, a, slot, b,
// [sp] c), then frees it. The extension slot has no bucket, so the replay is a guest
// jump: 0x02031764 with lr = 0x0202E418 and the fifth argument pushed, as a native
// caller would; when it returns here, the stack, manager and real lr are put back and
// the drain runs as usual. No call is made from C++, so a slice yield inside the update
// is the runtime's ordinary case. Presentation only: the sheet's picture, no orders.
extern "C" void coop_four_drain_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x0202E418u);
    if (g_four_replay.on) {
        g_four_replay.on = false;
        if (g_cpu.R[13] == g_four_replay.sp - 8u) {   // back from the replayed update
            g_cpu.R[13] = g_four_replay.sp;
            g_cpu.R[0] = g_four_replay.mgr;
            g_cpu.R[14] = g_four_replay.lr;
        }
    } else if (g_four_state == 1 && g_four_pend.on && g_cpu.R[0] == bus_read_u32(kSprMgr) &&
               !bus_read_u8(g_cpu.R[0] + 0xDCu)) {
        const uint32_t slot = g_four_pend.slot;
        const uint32_t sheet = spr_ext_is_live() && slot < (uint32_t)kSprExtMax
                                   ? bus_read_u32(kSprExt + 4u * slot) : 0u;
        if (!guest_ptr(sheet)) {
            g_four_pend.on = false;
        } else if (!bus_read_u8(sheet + 0x89u)) {
            g_four_pend.on = false;
            g_four_replay = FourReplay{true, g_cpu.R[0], g_cpu.R[14], g_cpu.R[13]};
            const uint32_t sp = g_cpu.R[13] - 8u;
            bus_write_u32(sp, g_four_pend.c);
            g_cpu.R[13] = sp;
            g_cpu.R[1] = g_four_pend.a;
            g_cpu.R[2] = slot;
            g_cpu.R[3] = g_four_pend.b;
            g_cpu.R[14] = 0x0202E418u;
            static int said = 0;
            if (said++ < 4) {
                std::fprintf(stderr, "[lb_coop_four] kept hero update for extension slot %u replayed", slot);
                std::fputc(10, stderr);
                std::fflush(stderr);
            }
            g_cpu.R[15] = 0x02031764u;
            if (runtime_call_should_return(g_cpu.R[15])) return;
            runtime_dispatch_with_exchange(0x02031764u);
            return;
        }
    }
    if (original) original();
}

// ---- Player 4's walls and bridges (Sol batches 29 and 30) --------------------------
// Walls and bridges are drawn in their owner's colour from three tinted copies of
// their tiles; team 3 had none (walls showed neighbouring shapes, bridges blank).
//  * Tiles: 33 atlas IDs 0x3A7..0x3C7 are outside every tile the twelve stock
//    four-start maps can show, in all three tilesets (Sol batch 30, the full
//    closure: plane E, every retile output, all of table B, the wall region
//    0x3C8..0x3FF, the bridge records, 0x000..0x04F). 0x3A7..0x3B2 take the 12
//    coloured wall tiles (team 0's, 0x3C8 + f), 0x3B3.. the bridges' coloured
//    tiles (team 0's tiles whose cell differs from team 1's). Pixels 0x37..0x39
//    (team 0's tint) become three free palette entries: 0x31..0x33 (King, Mars) or
//    0x97..0x99 (Pirate), which no pixel of that world's atlas uses.
//  * The atlas is reloaded at the match start and on Resume, so the tiles are
//    checked and rewritten every few frames in BG1's character block (VRAM is
//    presentation only).
//  * Colours: the terrain palette's RAM copy, in 0x02034D84's pre-hook, which runs
//    after every NCLR load; the original then marks the palette dirty itself.
//  * Walls: 0x02034B44 stamps team 3 at base 0x3CB (the team table's fourth word),
//    into shapes of other teams. The decoder calls the bridge stamp 0x0200D8A8 next
//    on the same six cells, so its pre-hook replaces those exact values with ours.
//    lb_widemap's replica does the same.
//  * Bridges: 0x0200D8A8 reads table A's records D0/D1/D5/DA + 15*team; team 3's
//    (FD, FE, 102, 107) are blank and appear in no stock map's plane E, so they are
//    rewritten with team 0's compositions on our tiles -- only while the map's plane
//    E does not use them.
extern "C" void lb_widemap_terrain_changed(void);   /* src/lb_widemap.cpp */
namespace {
constexpr uint32_t kFourMapPtr = 0x02156CB0u;
constexpr uint32_t kFourP4First = 0x3A7u, kFourP4Bridge = 0x3B3u;
constexpr uint8_t kFourWallF[12] = {0x01, 0x05, 0x11, 0x15, 0x19, 0x1D, 0x21, 0x25, 0x29, 0x2D, 0x31, 0x35};
constexpr uint32_t kFourBridgeBase[4] = {0xD0u, 0xD1u, 0xD5u, 0xDAu};
struct FourArt {
    uint32_t map = 0, A = 0;
    bool bridges = false;       // table A's team-3 records may be rewritten
    int nb = 0;                 // coloured bridge tiles
    uint16_t bsrc[21] = {};     // team 0's tile for each
    uint16_t brec[4][6] = {};   // team 3's compositions
    bool ok = false;            // tiles written for this atlas
    unsigned frame = 0;
};
FourArt g_four_art;

uint8_t four_pal_base() { return lb_level_world() == 1 ? 0x97u : 0x31u; }

// BG1's character block (engine A): DISPCNT's 64 KiB step plus BG1CNT's 16 KiB step.
bool four_bg1_chars(uint32_t* base) {
    const uint32_t disp = nds_io_debug_read(9, 0x04000000u, 32);
    const uint32_t cnt = nds_io_debug_read(9, 0x0400000Au, 16);
    if (!(cnt & 0x80u)) return false;   // terrain is 256-colour
    *base = ((disp >> 24) & 7u) * 0x10000u + ((cnt >> 2) & 0xFu) * 0x4000u;
    return true;
}

// Copy one 8bpp tile with team 0's tint indices moved to p..p+2; true if VRAM changed.
bool four_put_tile(uint32_t base, uint32_t src, uint32_t dst, uint8_t p) {
    bool changed = false;
    for (uint32_t o = 0; o < 64u; o += 4u) {
        const uint32_t v = nds_vram_read_bg(0, base + src * 64u + o, 4);
        uint32_t w = 0;
        for (int k = 0; k < 4; ++k) {
            uint8_t b = (uint8_t)(v >> (8 * k));
            if (b >= 0x37u && b <= 0x39u) b = (uint8_t)(p + (b - 0x37u));
            w |= (uint32_t)b << (8 * k);
        }
        if (nds_vram_read_bg(0, base + dst * 64u + o, 4) != w) {
            bus_write_u32(0x06000000u + base + dst * 64u + o, w);
            changed = true;
        }
    }
    return changed;
}

bool four_tile_has_tint(uint32_t base, uint32_t t) {
    for (uint32_t o = 0; o < 64u; ++o) {
        const uint32_t b = nds_vram_read_bg(0, base + t * 64u + o, 1) & 0xFFu;
        if (b >= 0x37u && b <= 0x39u) return true;
    }
    return false;
}

void four_art_setup(uint32_t map, uint32_t A) {
    FourArt& fa = g_four_art;
    fa = FourArt{};
    fa.map = map;
    fa.A = A;
    const int w = bus_read_u8(map + 0x14u), h = bus_read_u8(map + 0x15u);
    const uint32_t E = bus_read_u32(map + 0x30u);
    bool used = !guest_ptr(E) || w <= 0 || h <= 0;
    for (int i = 0; !used && i < w * h; ++i) {
        const uint32_t v = bus_read_u16(E + 2u * (uint32_t)i);
        for (uint32_t b : kFourBridgeBase)
            if (v == b + 45u) used = true;
    }
    int nb = 0;
    bool fits = true;
    for (int bi = 0; bi < 4 && fits; ++bi) {
        const uint32_t r0 = A + 2u + 12u * kFourBridgeBase[bi];
        const uint32_t r1 = A + 2u + 12u * (kFourBridgeBase[bi] + 15u);
        for (int c = 0; c < 6; ++c) {
            const uint16_t v0 = bus_read_u16(r0 + 2u * (uint32_t)c);
            const uint16_t v1 = bus_read_u16(r1 + 2u * (uint32_t)c);
            uint16_t out = v0;
            if ((v0 & 0x3FFu) != (v1 & 0x3FFu)) {
                int k = 0;
                while (k < nb && fa.bsrc[k] != (v0 & 0x3FFu)) ++k;
                if (k == nb) {
                    if (nb >= 21) { fits = false; break; }
                    fa.bsrc[nb++] = (uint16_t)(v0 & 0x3FFu);
                }
                out = (uint16_t)((v0 & ~0x3FFu) | (kFourP4Bridge + (uint32_t)k));
            }
            fa.brec[bi][c] = out;
        }
    }
    fa.nb = nb;
    fa.bridges = !used && fits;
    std::fprintf(stderr, "[lb_coop_four] player 4 walls: tiles 0x%03X..0x%03X; bridges: %s "
                 "(%d coloured tiles from 0x%03X), palette 0x%02X",
                 kFourP4First, kFourP4Bridge - 1u,
                 fa.bridges ? "on" : (used ? "off, the map uses their records" : "off, too many tiles"),
                 nb, kFourP4Bridge, four_pal_base());
    std::fputc(10, stderr);
    std::fflush(stderr);
}

void four_art_tick() {
    FourArt& fa = g_four_art;
    const uint32_t map = bus_read_u32(kFourMapPtr);
    const uint32_t A = guest_ptr(map) ? bus_read_u32(map + 0x338u) : 0u;
    if (!guest_ptr(map) || !guest_ptr(A) || bus_read_u16(A) != 5120u || lb_level_world() < 0) {
        fa.ok = false;
        fa.map = 0;
        return;
    }
    if (fa.map != map || fa.A != A) four_art_setup(map, A);
    if ((++fa.frame & 3u) != 0u && fa.ok) return;
    uint32_t base = 0;
    // The atlas is ours once team 0's first coloured wall tile carries its tint.
    if (!four_bg1_chars(&base) || !four_tile_has_tint(base, 0x3C8u + kFourWallF[0])) {
        fa.ok = false;
        return;
    }
    const uint8_t p = four_pal_base();
    bool changed = false;
    for (int i = 0; i < 12; ++i)
        changed |= four_put_tile(base, 0x3C8u + kFourWallF[i], kFourP4First + (uint32_t)i, p);
    if (fa.bridges) {
        for (int k = 0; k < fa.nb; ++k)
            changed |= four_put_tile(base, fa.bsrc[k], kFourP4Bridge + (uint32_t)k, p);
        for (int bi = 0; bi < 4; ++bi) {
            const uint32_t r3 = fa.A + 2u + 12u * (kFourBridgeBase[bi] + 45u);
            for (int c = 0; c < 6; ++c)
                if (bus_read_u16(r3 + 2u * (uint32_t)c) != fa.brec[bi][c]) {
                    bus_write_u16(r3 + 2u * (uint32_t)c, fa.brec[bi][c]);
                    changed = true;
                }
        }
    }
    if (changed) lb_widemap_terrain_changed();
    if (!fa.ok) {
        std::fprintf(stderr, "[lb_coop_four] player 4 wall/bridge tiles written (chars 0x%05X)", base);
        std::fputc(10, stderr);
        std::fflush(stderr);
    }
    fa.ok = true;
}
}  // namespace

// Team 3's wall tile for a pattern byte + state offset f (odd pattern bytes only), or -1.
extern "C" int coop_four_wall_tile(unsigned f) {
    if (g_four_state != 1 || !g_four_art.ok) return -1;
    for (int i = 0; i < 12; ++i)
        if (kFourWallF[i] == f) return (int)(kFourP4First + (uint32_t)i);
    return -1;
}

// 0x02034D84 (palette r0, colours of teams 0..2 in r1..r3): team 3's three shades too,
// from the shade table the original reads (its literal 0x02034DE8, which teal moves).
extern "C" void coop_four_bg_palette_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x02034D84u);
    const uint32_t pal = g_cpu.R[0];
    const uint32_t setup = bus_read_u32(0x02154080u);
    if (g_four_state == 1 && guest_ptr(pal) && guest_ptr(setup) && lb_level_world() >= 0 &&
        !bus_read_u8(pal + 1u)) {
        const uint32_t res = bus_read_u32(pal + 0x34u);
        const uint32_t data = guest_ptr(res) ? bus_read_u32(res + 0xCu) : 0u;
        const uint32_t c3 = bus_read_u32(setup + 0xDCu + 12u);
        const uint32_t src = bus_read_u32(0x02034DE8u) + 6u * c3;
        if (guest_ptr(data) && c3 < 8u && guest_ptr(src)) {
            const uint32_t p = four_pal_base();
            for (uint32_t k = 0; k < 3u; ++k)
                bus_write_u16(data + 2u * (p + k), bus_read_u16(src + 2u * k));
            static int said = 0;
            if (said++ < 4) {
                std::fprintf(stderr, "[lb_coop_four] player 4 terrain colours: colour %u at entries 0x%02X..",
                             c3, p);
                std::fputc(10, stderr);
                std::fflush(stderr);
            }
        }
    }
    if (original) original();
}

// 0x0200D8A8 (cell r0: x +4, y +5; top cells r1, bottom cells r2): runs right after the
// wall stamp 0x02034B44 on the same cells. A team-3 wall's coloured cells hold
// 0x3CB + pattern + state; exactly those values become our tiles.
extern "C" int lb_widemap_wall_info(int x, int y, uint32_t* team, uint8_t pat[6], uint16_t* off);
extern "C" void coop_four_bridge_stamp_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x0200D8A8u);
    if (g_four_state == 1 && g_four_art.ok && guest_ptr(g_cpu.R[0])) {
        uint32_t team = 0;
        uint8_t pat[6];
        uint16_t off = 0;
        if (lb_widemap_wall_info(bus_read_u8(g_cpu.R[0] + 4u), bus_read_u8(g_cpu.R[0] + 5u),
                                 &team, pat, &off) && team == 3u) {
            const uint16_t tb = bus_read_u16(0x02127DB4u + 6u);
            for (uint32_t i = 0; i < 6u; ++i) {
                if (pat[i] == 0xFFu || !(pat[i] & 1u)) continue;
                const uint32_t cell = i < 3u ? g_cpu.R[1] + 2u * i : g_cpu.R[2] + 2u * (i - 3u);
                const uint16_t raw = (uint16_t)(off + (uint16_t)(pat[i] + tb));
                const int p4 = coop_four_wall_tile((unsigned)(pat[i] + off));
                if (p4 >= 0 && check_in_ram(cell) && bus_read_u16(cell) == raw)
                    bus_write_u16(cell, (uint16_t)p4);
            }
        }
    }
    if (original) original();
}

// ---- 2v2: the pairing and its alliances (Sol batch 31 Q1) --------------------------
// The host picks a pairing in the lobby (the overlay's Teams box; test aid LB_TEAMS=0..3
// sets the host's default): 0 free for all, 1 = players 1+2 vs 3+4, 2 = 1+3 vs 2+4,
// 3 = 1+4 vs 2+3 (players by lobby order, numeric player id 0..3). It travels in the
// host's rules message ('T' page, lb_teams.cpp) and is frozen at the multiplayer start
// on every PC (the hook that also reseeds the AI). On the first released simulation
// turn of the match (0x0208331C, the turn hook's chain, as the computer player's
// alliances), each pair is allied both ways with 0x02085CC8 (team, &handle byte), in
// one canonical order, on every PC. Alliances share vision; the native win check
// already ends the match once only mutual allies remain (0x02075DCC).
extern "C" int lb_rules_host_teams(void);   /* lb_teams.cpp: -1 unless joined */
namespace {
int g_four_pairing_host = -1;     // this machine's choice as host; -1 = not set yet
int g_four_pairing_frozen = 0;    // this match's, from the start
uint32_t g_four_teams_done = 0;   // the team array the alliances were made in
const int kFourPairs[4][2][2] = {{{-1, -1}, {-1, -1}}, {{0, 1}, {2, 3}}, {{0, 2}, {1, 3}}, {{0, 3}, {1, 2}}};
uint32_t four_team_of_player(uint32_t id) {
    const uint32_t pool = bus_read_u32(0x0215540Cu);
    if (!guest_ptr(pool)) return 0u;
    const uint32_t arr = bus_read_u32(pool + 8u), cnt = bus_read_u32(pool + 0xCu);
    if (!guest_ptr(arr) || cnt > 8u) return 0u;
    for (uint32_t k = 0; k < cnt; ++k) {
        const uint32_t t = bus_read_u32(arr + 4u * k);
        if (guest_ptr(t) && bus_read_u32(t + 0x10u) == id) return t;
    }
    return 0u;
}
bool four_allied(uint32_t team, uint32_t other) {
    const uint32_t data = bus_read_u32(team + 0x50u), n = bus_read_u32(team + 0x54u);
    if (!guest_ptr(data) || n > 16u) return false;
    const uint8_t h = bus_read_u8(other + 0x14u);
    for (uint32_t i = 0; i < n; ++i)
        if (bus_read_u8(data + i) == h) return true;
    return false;
}
}  // namespace

extern "C" int coop_four_pairing_setting(void) {
    if (g_four_pairing_host < 0) {
        const char* v = std::getenv("LB_TEAMS");
        const int d = v ? std::atoi(v) : 0;
        g_four_pairing_host = d >= 0 && d <= 3 ? d : 0;
    }
    return g_four_pairing_host;
}
extern "C" void coop_four_pairing_set(int p) {
    if (p >= 0 && p <= 3) g_four_pairing_host = p;
}
// The pairing this machine will play: the host's when joined, its own when hosting.
extern "C" int coop_four_pairing_live(void) {
    if (g_four_state != 1) return 0;
    const int host = lb_rules_host_teams();
    if (host >= 0) return host;
    return lb_net_is_hosting_state() ? coop_four_pairing_setting() : 0;
}
void coop_four_ranks_reset();
extern "C" void coop_four_teams_freeze(void) {
    g_four_pairing_frozen = coop_four_pairing_live();
    g_four_teams_done = 0;
    coop_four_ranks_reset();
    std::fprintf(stderr, "[lb_coop_four] teams for this match: pairing %d%s", g_four_pairing_frozen,
                 g_four_pairing_frozen ? "" : " (free for all)");
    std::fputc(10, stderr);
    std::fflush(stderr);
}
extern "C" int coop_four_pairing_frozen(void) { return g_four_state == 1 ? g_four_pairing_frozen : 0; }

namespace {
bool coop_four_teams_turn_prepare(CpuoChain& c) {
    if (g_four_state != 1 || g_four_pairing_frozen <= 0 || g_four_pairing_frozen > 3) return false;
    const uint32_t pool = bus_read_u32(0x0215540Cu);
    const uint32_t arr = guest_ptr(pool) ? bus_read_u32(pool + 8u) : 0u;
    if (!guest_ptr(arr) || g_four_teams_done == arr) return false;
    uint32_t team[4];
    for (uint32_t id = 0; id < 4u; ++id)
        if (!(team[id] = four_team_of_player(id))) return false;   // not all four yet
    g_four_teams_done = arr;
    c.qn = 0;
    for (int s = 0; s < 2; ++s) {
        const uint32_t a = team[kFourPairs[g_four_pairing_frozen][s][0]];
        const uint32_t b = team[kFourPairs[g_four_pairing_frozen][s][1]];
        if (!four_allied(a, b)) c.q[c.qn++] = {kAddAlly, {a, b + 0x14u, 0, 0}};
        if (!four_allied(b, a)) c.q[c.qn++] = {kAddAlly, {b, a + 0x14u, 0, 0}};
    }
    std::fprintf(stderr, "[lb_coop_four] 2v2: players %d+%d vs %d+%d allied (%d calls)",
                 kFourPairs[g_four_pairing_frozen][0][0] + 1, kFourPairs[g_four_pairing_frozen][0][1] + 1,
                 kFourPairs[g_four_pairing_frozen][1][0] + 1, kFourPairs[g_four_pairing_frozen][1][1] + 1, c.qn);
    std::fputc(10, stderr);
    std::fflush(stderr);
    return c.qn > 0;
}
}  // namespace

// ---- 2v2: the side wins together (Sol batch 31 Q1.3) --------------------------------
// 0x02075CEC is the match-over award: every Team whose result (+0x9C) is still 0 gets 2
// through the setter 0x02086770 (which posts the result event the score and the local
// outcome read). The elimination finish (0x02075DCC) calls it once no hostile pair is
// left, so a player beaten earlier keeps result 1 even when their partner wins. With a
// 2v2 pairing, a pre-hook makes such a player (result 1, allied both ways with a still
// undecided player) undecided again, so the original awards both. Every PC runs it at
// the same turn with the same state. Free for all is untouched.
extern "C" void coop_four_award_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x02075CECu);
    if (g_four_state == 1 && g_four_pairing_frozen > 0) {
        const uint32_t pool = bus_read_u32(0x0215540Cu);
        const uint32_t arr = guest_ptr(pool) ? bus_read_u32(pool + 8u) : 0u;
        const uint32_t cnt = guest_ptr(pool) ? bus_read_u32(pool + 0xCu) : 0u;
        if (guest_ptr(arr) && cnt <= 8u) {
            for (uint32_t i = 0; i < cnt; ++i) {
                const uint32_t t = bus_read_u32(arr + 4u * i);
                if (!guest_ptr(t) || bus_read_u32(t + 0x9Cu) != 1u) continue;
                for (uint32_t j = 0; j < cnt; ++j) {
                    const uint32_t u = bus_read_u32(arr + 4u * j);
                    if (j == i || !guest_ptr(u) || bus_read_u32(u + 0x9Cu) != 0u) continue;
                    if (!four_allied(t, u) || !four_allied(u, t)) continue;
                    bus_write_u32(t + 0x9Cu, 0u);
                    std::fprintf(stderr, "[lb_coop_four] 2v2: player %u was beaten, partner %u wins: "
                                 "both get the win", bus_read_u32(t + 0x10u) + 1u, bus_read_u32(u + 0x10u) + 1u);
                    std::fputc(10, stderr);
                    std::fflush(stderr);
                    break;
                }
            }
        }
    }
    if (original) original();
}

// TEST AID: LB_TEST_ELIM=<player>@<tick>[,<player>@<tick>...] (players 1..4, the sim
// tick at game+0x8B4): at that turn every PC gives that player result 1 through the
// native setter 0x02086770 (the call the elimination rule makes), so a 2v2 can be
// finished without playing it. Same turn, same call on every PC: lockstep-safe.
namespace {
bool coop_four_test_elim_prepare(CpuoChain& c) {
    static const char* spec = std::getenv("LB_TEST_ELIM");
    if (!spec || g_four_state != 1) return false;
    const uint32_t game = bus_read_u32(kGameObjPtr);
    if (!guest_ptr(game)) return false;
    const uint32_t tick = bus_read_u32(game + 0x8B4u);
    c.qn = 0;
    for (const char* p = spec; *p && c.qn < 4;) {
        const int who = std::atoi(p);
        const char* at = std::strchr(p, '@');
        if (!at) break;
        const uint32_t when = (uint32_t)std::atoi(at + 1);
        const uint32_t t = who >= 1 && who <= 4 ? four_team_of_player((uint32_t)(who - 1)) : 0u;
        if (t && tick >= when && bus_read_u32(t + 0x9Cu) == 0u) {
            c.q[c.qn++] = {0x02086770u, {t, 1u, 0, 0}};
            std::fprintf(stderr, "[lb_coop_four] TEST: player %d eliminated at tick %u", who, tick);
            std::fputc(10, stderr);
            std::fflush(stderr);
        }
        const char* n = std::strchr(at, ',');
        if (!n) break;
        p = n + 1;
    }
    return c.qn > 0;
}
}  // namespace

// ---- 2v2 part 2 (Sol batch 32) ------------------------------------------------------
namespace {
constexpr uint32_t kFourSession = 0x02156A24u;   // +0x64 local numeric id, +0x70 online
bool g_four_ranks_done = false;
int g_four_win_mask = -1;   // players (bits by id) with result 2/4 at match over; -1 none yet
uint32_t four_team_result(uint32_t t) { return bus_read_u32(t + 0x9Cu); }
bool four_won(uint32_t t) { const uint32_t r = four_team_result(t); return r == 2u || r == 4u; }
}  // namespace
void coop_four_ranks_reset() { g_four_ranks_done = false; g_four_win_mask = -1; }

// 0x02075D94: match over (the rules object's finished byte +0x20 still 0), after every
// award and before event 3F; the Teams still exist here (the score screen comes after
// they are gone). Each PC records the same winner set.
extern "C" void coop_four_match_over_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x02075D94u);
    if (g_four_state == 1 && g_four_pairing_frozen > 0 && guest_ptr(g_cpu.R[0]) &&
        !bus_read_u8(g_cpu.R[0] + 0x20u)) {
        int mask = 0;
        for (uint32_t id = 0; id < 4u; ++id) {
            const uint32_t t = four_team_of_player(id);
            if (t && four_won(t)) mask |= 1 << id;
        }
        g_four_win_mask = mask;
        std::fprintf(stderr, "[lb_coop_four] 2v2 match over: winners mask %X", (unsigned)mask);
        std::fputc(10, stderr);
        std::fflush(stderr);
    }
    if (original) original();
}

// Final ranks (batch 32 Q1/Q2). Result records 0x021571FC + 0xA4*id, rank byte +0x10
// (read as 0x0215720C + 0xA4*id), header 0x021571E4 (+0x10 wins, +0x11 losses). A
// teammate beaten first keeps its loss rank on its own PC (the listener's first-decision
// latch) and collides with another row elsewhere; and the end picture (0x020C6414), the
// bottom title (0x020C58DA), the online win counter (0x020A6C9E) and the profile commit
// (0x020A8640) all want local rank 1 with the win flag (0x02157484+0x14). So at teardown
// (DestroyGameEvent stage 3, 0x020A6FE8 from 0x020A6B4D, before the score and the
// saves) the ranks are rewritten on each PC: this PC's player first if its side won,
// then the other winners by id, then the losers in their finishing order (their native
// ranks, which no award rewrote). Unique ranks, every rank-1 test passes for each local
// winner. Ranks are each PC's own result display, not simulation. Mission+0x159 (the
// mission's "won" byte, snapshot into +0x13 by the original) follows the local result.
// Run from SkirmishScore's factory (0x020C5618, called at the frontend completion,
// 0x020A205C/206A): the score screen is built before the teardown, so that is the first
// common point; the teardown hook below repeats it for a match that shows no score.
namespace {
void four_finalize_ranks() {
    if (g_four_state != 1 || g_four_pairing_frozen <= 0 || g_four_ranks_done || g_four_win_mask < 0) return;
    const uint32_t local = bus_read_u32(kFourSession + 0x64u);
    if (local >= 4u) return;
    g_four_ranks_done = true;
    auto won = [](uint32_t id) { return ((g_four_win_mask >> id) & 1) != 0; };
    int order[4], n = 0;
    if (won(local)) order[n++] = (int)local;
    for (uint32_t id = 0; id < 4u; ++id)
        if (id != local && won(id)) order[n++] = (int)id;
    const int wins = n;
    int lose[4], nl = 0;
    for (uint32_t id = 0; id < 4u; ++id)
        if (!won(id)) lose[nl++] = (int)id;
    for (int x = 0; x < nl; ++x)   // by native rank, then id
        for (int y = x + 1; y < nl; ++y) {
            const uint8_t ra = bus_read_u8(0x0215720Cu + 0xA4u * (uint32_t)lose[x]);
            const uint8_t rb = bus_read_u8(0x0215720Cu + 0xA4u * (uint32_t)lose[y]);
            if (rb < ra || (rb == ra && lose[y] < lose[x])) std::swap(lose[x], lose[y]);
        }
    for (int x = 0; x < nl; ++x) order[n++] = lose[x];
    if (wins <= 0) return;
    for (int r = 0; r < n; ++r) bus_write_u8(0x0215720Cu + 0xA4u * (uint32_t)order[r], (uint8_t)(r + 1));
    bus_write_u8(0x021571E4u + 0x10u, (uint8_t)wins);
    bus_write_u8(0x021571E4u + 0x11u, (uint8_t)(n - wins));
    const uint32_t mission = bus_read_u32(0x02154080u);
    if (guest_ptr(mission)) bus_write_u8(mission + 0x159u, won(local) ? 1u : 0u);
    std::fprintf(stderr, "[lb_coop_four] 2v2 final ranks (this PC, player %u): %d %d %d %d "
                 "(players, first to last); %d winner(s)", local + 1, order[0] + 1, order[1] + 1,
                 order[2] + 1, order[3] + 1, wins);
    std::fputc(10, stderr);
    std::fflush(stderr);
}
}  // namespace
extern "C" void coop_four_score_screen_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020C5618u);
    four_finalize_ranks();
    if (original) original();
}
extern "C" void coop_four_destroy_snapshot_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020A6FE8u);
    if ((g_cpu.R[14] & ~1u) == 0x020A6B4Cu) four_finalize_ranks();
    if (original) original();
}

// A beaten player whose partner still plays sees only the team's vision (batch 32 Q3).
// 0x020A223C answers "observer" (full reveal) when the local player has no active Team;
// its eight callers then drop fog for drawing, the minimap, wall stamps, placement and
// the context menu. With a pairing, a decided local player (result 1) whose mutual ally
// is still undecided gets "not an observer": the native fog already includes allied
// vision (0x020A6194), and command checks (0x020875F0) still refuse a decided Team.
// lb_widemap's mirror of the test (gate_open) asks the same question here.
extern "C" int coop_four_limited_observer(void) {
    if (g_four_state != 1 || g_four_pairing_frozen <= 0 || !bus_read_u8(kFourSession + 0x70u)) return 0;
    const uint32_t local = bus_read_u32(kFourSession + 0x64u);
    if (local >= 4u) return 0;
    const uint32_t me = four_team_of_player(local);
    if (!me || four_team_result(me) != 1u) return 0;
    for (uint32_t id = 0; id < 4u; ++id) {
        const uint32_t u = id == local ? 0u : four_team_of_player(id);
        if (u && four_team_result(u) == 0u && four_allied(me, u) && four_allied(u, me)) return 1;
    }
    return 0;
}
extern "C" void coop_four_observer_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x020A223Cu);
    if (coop_four_limited_observer()) {
        g_cpu.R[0] = 0u;
        lb_override_return();
        return;
    }
    if (original) original();
}

// Gold Rush (0x02075BBC) and the explicit winner (0x02075C10) award one player result 2,
// then 0x02075D40 gives every still-undecided player result 3 -- the winner's partner
// too (batch 32 Q5). With a pairing, a pre-hook gives each mutual ally of a winner the
// win first: result 2 written directly (an undecided partner, or one beaten earlier),
// so the original leaves it alone. Same state, same order, on every PC. The final ranks
// and the local win flag (0x020D9F80 reads Team+0x9C) follow from it; no result event
// is posted for the partner (the match is over at this point). Untested in play.
extern "C" void coop_four_defeat_rest_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x02075D40u);
    if (g_four_state == 1 && g_four_pairing_frozen > 0) {
        uint32_t team[4];
        bool all = true;
        for (uint32_t id = 0; id < 4u; ++id) all &= (team[id] = four_team_of_player(id)) != 0u;
        for (uint32_t w = 0; all && w < 4u; ++w) {
            if (!four_won(team[w])) continue;
            for (uint32_t id = 0; id < 4u; ++id) {
                if (id == w || four_won(team[id])) continue;
                if (!four_allied(team[w], team[id]) || !four_allied(team[id], team[w])) continue;
                bus_write_u32(team[id] + 0x9Cu, 2u);
                std::fprintf(stderr, "[lb_coop_four] 2v2: player %u won (single-winner rule): partner %u "
                             "wins too", w + 1, id + 1);
                std::fputc(10, stderr);
                std::fflush(stderr);
            }
        }
    }
    if (original) original();
}

// The beaten player's terrain fog (Sol, overnight Part B). The local-defeat branch of
// 0x02075970 (local id compare 0x02075A34..40) turns BG2, the fog layer, off with one
// write to DISPCNT (0x02075ADC clears plane bit 2 of 0x1F00, stored at 0x02075AE4) and
// never turns it back on; the observer answer at 0x020A223C does not reach it. With a
// pairing and a living mutual ally (coop_four_limited_observer), the bit is put back
// once, right after: the vision grids and the BG2 cloud map are already the team's.
// Presentation only; every other DISPCNT bit, menus and pause are left alone.
namespace {
bool g_four_fog_watch = false;  // a paired local defeat happened this match
uint32_t g_four_fog_before = 0; // DISPCNT just before 0x02075970, BG2 on
void four_fog_tick() {
    if (!g_four_fog_watch) return;
    if (!coop_four_limited_observer()) {   // partner gone, match over or a new match
        if (bus_read_u32(kFourMapPtr) == 0u) g_four_fog_watch = false;
        return;
    }
    // Something rewrites DISPCNT after the single restore (measured: 0x12B08 again
    // 45 s later), so the bit is kept on while the beaten player has a living
    // teammate -- only while every other bit is what it was before the loss, so a
    // menu or pause layout is never touched.
    const uint32_t disp = bus_read_u32(0x04000000u);
    if ((disp & 0x400u) || (disp | 0x400u) != g_four_fog_before) return;
    bus_write_u32(0x04000000u, disp | 0x400u);
    static int said = 0;
    if (said++ < 4) {
        std::fprintf(stderr, "[lb_coop_four] 2v2: beaten with a living teammate: fog layer (BG2) back on");
        std::fputc(10, stderr);
        std::fflush(stderr);
    }
}
}  // namespace
extern "C" void coop_four_local_defeat_override(void) {
    void (*original)(void) = lb_dispatch_original(0, 0x02075970u);
    if (g_four_state == 1 && g_four_pairing_frozen > 0) {
        const uint32_t disp = bus_read_u32(0x04000000u);
        if (disp & 0x400u) { g_four_fog_before = disp; g_four_fog_watch = true; }
    }
    if (original) original();
}

// ---- The pause ScoreScreen's layout with a fourth row (Sol batch 35 Q2) -------
// UI/Game/ScoreScreen.bin (368 bytes: header 04 0A 0A 58, ten widget offsets, a
// BackgroundWidget and nine 32-byte TextWidgets; header byte 1 equals the count in
// all 132 layouts) gets two more TextWidgets, cloned from row 2's rank (0x32F)
// and name (0x120) one band lower (+0x18: y 122..146, above the footer at 164):
// rank 0x330 and name 0x121, records 10 and 11. 440 bytes. The cartridge leaves
// 512 bytes for the file (the next starts 0x200 later), so it grows in place.
// Returns the new length, or 0 (anything not the stock file is left alone).
extern "C" unsigned coop_four_score_layout(unsigned char* f, unsigned len, unsigned room) {
    const char* v = std::getenv("LB_FOUR");
    if (v && v[0] == '0' && v[1] == 0) return 0;
    if (len != 368u || room < 440u || f[0] != 4u || f[1] != 10u || f[2] != 10u || f[3] != 0x58u) return 0;
    auto rd16 = [&](unsigned o) { return (unsigned)(f[o] | (f[o + 1] << 8)); };
    const unsigned base_old = 12u + 4u * 10u;   // 0x34
    const unsigned rank2 = base_old + 0xBCu, name2 = base_old + 0x11Cu;   // records 6 and 9
    if (rd16(rank2 + 2u) != 0x32Fu || rd16(name2 + 2u) != 0x120u) return 0;
    unsigned char out[440];
    std::memcpy(out, f, 12u);
    out[1] = out[2] = 12u;
    std::memcpy(out + 12u, f + 12u, 40u);          // offsets are from the records' base
    const unsigned extra[2] = {0x13Cu, 0x15Cu};   // after the BackgroundWidget (0x1C) and nine 0x20 records
    for (int i = 0; i < 2; ++i)
        for (int b = 0; b < 4; ++b) out[52u + 4u * i + b] = (unsigned char)(extra[i] >> (8 * b));
    const unsigned base = 12u + 4u * 12u;         // 0x3C
    std::memcpy(out + base, f + base_old, 368u - base_old);
    auto clone = [&](unsigned from, unsigned at, unsigned idx, unsigned id) {
        std::memcpy(out + at, f + from, 32u);
        out[at + 1u] = (unsigned char)idx;
        out[at + 2u] = (unsigned char)id;
        out[at + 3u] = (unsigned char)(id >> 8);
        for (unsigned o : {4u, 8u}) {             // y1, y2 one band lower
            const unsigned y = (unsigned)(out[at + o] | (out[at + o + 1u] << 8)) + 0x18u;
            out[at + o] = (unsigned char)y;
            out[at + o + 1u] = (unsigned char)(y >> 8);
        }
    };
    static_assert(0x3Cu + 0x15Cu + 0x20u == 440u, "the two records end the file");
    clone(rank2, base + 0x13Cu, 10u, 0x330u);
    clone(name2, base + 0x15Cu, 11u, 0x121u);
    std::memcpy(f, out, 440u);
    g_score4_layout = 1;
    return 440u;
}

// ---- The fourth army's minimap colour (Sol batch 38 Q5) ------------------------
// FUN_02025F50 copies the world's 16 minimap colours to 0x021518BC, writes
// entries 11+i for the first min(teams, 3) teams (the clamp at 0x02025FF4/FF8)
// from the dot table row in r10 (0x02127A68 + world * stride; teal and custom
// colours move that table) at the player's setup colour (setup +0xDC + 4*id),
// then hands the bank to FUN_02028E38 (bank 9). The dots are drawn with colour
// 11 + Team[+0x14] (0x02026E0C..18), so the fourth team (handle 3) draws with
// 14: stock white, which the cartridge's own white marks also use
// (0x02025300, the camera border). Here, in a match of the multiplayer kind
// (versus online and Free Play; never a story mission, whose fourth team keeps
// the stock white) with four teams: entry 15 (stock black, used by no stock
// minimap picture: Sol 38 Q5) gets the fourth team's dot colour the same way,
// and the three dot calls pass 15 instead of 14. Presentation only: palette
// RAM and a draw argument; nothing the simulation reads. LB_P4MINI=0 turns it off.
namespace {
constexpr uint32_t kMiniBank = 0x02028E38u, kMiniBankRet = 0x02026054u;
constexpr uint32_t kMiniDotA = 0x02025B44u, kMiniDotB = 0x02025C14u;
constexpr uint32_t kMiniPal = 0x021518BCu;
bool p4mini_on() {
    static const bool off = [] { const char* v = std::getenv("LB_P4MINI"); return v && v[0] == '0'; }();
    return !off && free_play_mission();
}
int g_p4mini_live = 0;   // entry 15 holds the fourth team's colour (set at the bank's upload)
}  // namespace

extern "C" void coop_four_minibank_override(void) {
    if (g_cpu.R[14] == kMiniBankRet && g_cpu.R[0] == kMiniPal && g_cpu.R[1] == 9u) {
        g_p4mini_live = 0;
        const uint32_t teams = g_cpu.R[7], setup = g_cpu.R[8], row = g_cpu.R[10];
        if (p4mini_on() && check_in_ram(teams) && check_in_ram(setup) && check_in_ram(row) &&
            bus_read_u32(teams + 0xCu) >= 4u) {
            const uint32_t list = bus_read_u32(teams + 8u);
            const uint32_t team = check_in_ram(list) ? bus_read_u32(list + 12u) : 0u;
            const uint32_t id = check_in_ram(team) ? bus_read_u32(team + 0x10u) : 99u;
            const uint32_t colour = id < 8u ? bus_read_u32(setup + 0xDCu + 4u * id) : 99u;
            if (colour <= 6u) {
                const uint16_t c = (uint16_t)bus_read_u16(row + 2u * colour);
                bus_write_u16(kMiniPal + 2u * 15u, c);
                g_p4mini_live = 1;
                static int said = 0;
                if (said++ < 4) {
                    std::fprintf(stderr, "[lb_coop_four] minimap: the fourth army (player %u, colour %u) "
                                 "draws with entry 15 = %04X\n", (unsigned)id, (unsigned)colour, (unsigned)c);
                    std::fflush(stderr);
                }
            }
        }
    }
    void (*original)(void) = lb_dispatch_original(0, kMiniBank);
    if (original) original();
}

namespace {
void p4mini_dot(uint32_t fn) {
    const uint32_t lr = g_cpu.R[14];
    if (g_p4mini_live && g_cpu.R[2] == 14u &&
        (lr == 0x02026E38u || lr == 0x02026E68u || lr == 0x02026E7Cu) && p4mini_on())
        g_cpu.R[2] = 15u;
    void (*original)(void) = lb_dispatch_original(0, fn);
    if (original) original();
}
}  // namespace
extern "C" void coop_four_minidot_a_override(void) { p4mini_dot(kMiniDotA); }
extern "C" void coop_four_minidot_b_override(void) { p4mini_dot(kMiniDotB); }
extern "C" int coop_four_minimap_entry15_live(void) { return g_p4mini_live; }

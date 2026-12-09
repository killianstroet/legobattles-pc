// Build with lb_texture_store.cpp, LB_TEXTURE_STORE_SELFTEST and section GC.
// Exercises the production version factory/queue leases with delayed readers.
#include "src/lb_texture_store.h"
#include <cstdlib>
extern "C" {
#include "runtime_arm.h"
ArmCpuState g_cpu{};
NdsCpu g_nds_active=NDS_ARM9;
uint32_t g_runtime_deep_trace=1;
NdsBusFastWin g_busf_main{},g_busf_wram_lo[2]{},g_busf_wram_hi[2]{},g_busf_itcm{},g_busf_dtcm{};
uint32_t g_busf_itcm_limit=0,g_busf_dtcm_base=0,g_busf_dtcm_limit=0;
// The lifetime test uses no emulated CPU or bus. Abort if it accidentally
// crosses that boundary; these are link stubs, not a simulated game instance.
uint32_t bus_read_u32_slow(uint32_t) {std::abort();}
uint16_t bus_read_u16_slow(uint32_t) {std::abort();}
uint8_t bus_read_u8_slow(uint32_t) {std::abort();}
void bus_write_u32_slow(uint32_t,uint32_t) {std::abort();}
void bus_write_u16_slow(uint32_t,uint16_t) {std::abort();}
void bus_write_u8_slow(uint32_t,uint8_t) {std::abort();}
void runtime_note_code_write() {std::abort();}
void runtime_dispatch_with_exchange(uint32_t) {std::abort();}
bool lb_vwh_override_return() {std::abort();}
void (*lb_dispatch_original(int,unsigned))(void) {std::abort();}
}
void nds_gpu3d_use_soft_renderer(bool) {std::abort();}
bool nds_gpu3d_use_compute_renderer() {std::abort();}
int main() {return lb_texture_run_selftest();}

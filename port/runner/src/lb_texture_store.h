// Experimental, presentation-only texture store. LB_TEXSTORE=1 enables it.
#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>

struct LbTextureImage;
extern const bool lb_texture_active;

struct LbTextureView {
    const uint8_t* bytes = nullptr;
    uint32_t size = 0, id = 0, version = 0, token = 0;
    std::shared_ptr<const LbTextureImage> pin;
    bool suppressed = false;
    void retire() {
        bytes=nullptr; size=0; token=0; suppressed=id!=0; pin.reset();
    }
};
inline bool lb_texture_same(const LbTextureView& a, const LbTextureView& b) {
    return a.id == b.id && a.version == b.version;
}
// The polygon pins the bytes. Pixel sampling copies only this raw view,
// avoiding an atomic shared_ptr operation for every sampled texel.
struct LbTextureReader { const uint8_t* bytes=nullptr; uint32_t size=0; };
extern thread_local LbTextureReader lb_texture_reader;
struct LbTextureReadScope {
    LbTextureReader previous;
    bool active=false;
    explicit LbTextureReadScope(const LbTextureView& view) {
        if(lb_texture_active) {previous=lb_texture_reader;lb_texture_reader={view.bytes,view.size};active=true;}
    }
    ~LbTextureReadScope() { if(active)lb_texture_reader = previous; }
};
template<typename T> inline T lb_texture_read(uint32_t addr) {
    T value{};
    if (addr <= lb_texture_reader.size && sizeof(T) <= lb_texture_reader.size - addr)
        std::memcpy(&value, lb_texture_reader.bytes + addr, sizeof(T));
    return value;
}
inline bool lb_texture_enabled() {return lb_texture_active;}
bool lb_texture_register_hook(uint32_t address);
extern "C" void lb_texture_test_armies_override();
std::string lb_texture_debug_status();
std::string lb_texture_debug_backend_request(const std::string& target);
bool lb_texture_backend_change_allowed(const char* target);
uint64_t lb_texture_generation();
LbTextureView lb_texture_take_binding();
LbTextureView lb_texture_view(uint32_t token);
bool lb_texture_token_live(uint32_t token);
void lb_texture_collect();
bool lb_texture_drain_requested();
void lb_texture_render_drained();
void lb_texture_gpu_reset();
void lb_texture_palette_trace(const LbTextureView& view,uint32_t palette);
void lb_texture_queue_trace(const char* stage, const LbTextureView& view, uint32_t parameter);
void lb_texture_polygon_trace(const LbTextureView& view, uint32_t parameter, uint32_t palette);
void lb_texture_sample_trace(const char* renderer, const LbTextureView& view, uint32_t parameter);
void lb_texture_fastpath_trace(const LbTextureView& before, const LbTextureView& after, uint32_t parameter);
void lb_texture_decode_trace(const LbTextureView& view, uint32_t layer, const uint32_t* pixels, uint32_t count);
void lb_texture_pixel_trace(const LbTextureView& view, uint16_t color, uint8_t alpha);

extern "C" {
void lb_texture_alloc_override();
void lb_texture_transfer_override();
void lb_texture_upload_override();
void lb_texture_complete_override();
void lb_texture_free_override();
void lb_texture_quad_override();
void lb_texture_sdk_override();
void lb_texture_note_transfer(uint32_t job, uint32_t proxy, uint32_t name);
void lb_texture_native_alloc_override();
}

#ifdef LB_TEXTURE_STORE_SELFTEST
int lb_texture_run_selftest();
#endif

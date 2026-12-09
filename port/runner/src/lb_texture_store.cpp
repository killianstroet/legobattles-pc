#include "lb_texture_store.h"
extern "C" {
#include "runtime_arm.h"
bool lb_vwh_override_return();
void (*lb_dispatch_original(int cpu, unsigned addr))(void);
}
#include "bus.h"
#include <algorithm>
#include <array>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>
#include <limits>
#include <thread>

void nds_gpu3d_use_soft_renderer(bool threaded);
bool nds_gpu3d_use_compute_renderer();

thread_local LbTextureReader lb_texture_reader;
const bool lb_texture_active=[] {const char* s=std::getenv("LB_TEXSTORE");return s && s[0]=='1';}();
namespace { void release_pixels(size_t bytes); }
struct LbTextureImage {
    uint32_t id=0, version=0, token=0, checksum=0;
    size_t charge=0;
    std::vector<uint8_t> bytes;
    ~LbTextureImage() { if(charge) release_pixels(charge); }
};
namespace {
constexpr uint32_t kAlloc=0x020328C4u, kTransfer=0x0204EB40u, kUpload=0x0210D1B0u;
constexpr uint32_t kComplete=0x0203190Cu, kFree=0x02031CCCu;
constexpr uint32_t kQuad=0x0204C210u, kSdk=0x020FA324u;
constexpr uint32_t kNativeAlloc=0x020F9B84u;
constexpr uint32_t kTestArmySeat=0x020F512Cu;
bool ram(uint32_t p) { return p>=0x02000000u && p<0x02400000u; }
bool graphics_data(uint32_t p) {
    return ram(p) || (p>=0x027E0000u && p<0x027E4000u); // native DTCM stack
}
using Image=LbTextureImage;
using ImagePtr=std::shared_ptr<const Image>;
struct Owner {
    uint32_t sheet=0,slot=0,id=0,version=0,size=0,lastDraw=UINT32_MAX;
    bool failed=false,retiring=false;
    ImagePtr current;
};
struct Queued { LbTextureView view; uint32_t refs=0; };
struct Store {
    std::unordered_map<uint32_t,std::unique_ptr<Owner>> owners;
    std::unordered_map<uint32_t,Owner*> proxies;
    std::unordered_map<uint32_t,std::weak_ptr<const Image>> versions;
    std::unordered_map<uint32_t,Queued> queued;
    std::unordered_map<uint32_t,uint32_t> palettes;
    std::atomic<size_t> resident{0},peak{0},live{0},retired{0};
    size_t limit=5u*1024u*1024u;
    uint32_t nextId=1,nextToken=1;
    uint64_t uploads=0,partials=0,failed=0,skipped=0,enqueued=0,consumed=0;
    uint64_t sdkCalls=0,sdkHosted=0,quadHosted=0;
    bool drain=false;
    bool backendLocked=false;
    uint32_t backendRefusals=0;
    Store() {
        if(const char* p=std::getenv("LB_TEXSTORE_LIMIT_BYTES")) {
            char* end=nullptr; auto n=std::strtoull(p,&end,10);
            if(end!=p && !*end && n<=512u*1024u*1024u) limit=size_t(n);
        }
    }
};
// Accounting outlives render-worker destruction; image bytes themselves are
// reference-counted and are released as soon as the last reader finishes.
Store& store=*new Store;
auto& owners=store.owners;
auto& proxies=store.proxies;
std::atomic<uint64_t> generation{0};
std::atomic<uint32_t> nativePackedParameter{0};
LbTextureView pending;
std::mutex traceMutex;
uint32_t hash(const Image& image) {
    uint32_t h=2166136261u;
    for (uint8_t b:image.bytes) h=(h^b)*16777619u;
    return h;
}
void release_pixels(size_t bytes) {
    store.resident.fetch_sub(bytes,std::memory_order_relaxed);
    store.live.fetch_sub(1,std::memory_order_relaxed);
    store.retired.fetch_add(1,std::memory_order_relaxed);
}
LbTextureView view(ImagePtr p) {
    if(!p)return {};
    return {p->bytes.data(),uint32_t(p->bytes.size()),p->id,p->version,p->token,std::move(p),false};
}
LbTextureView view(Owner* p) {return p?view(p->current):LbTextureView{};}
ImagePtr make_image(Owner& owner,uint32_t offset,uint32_t count,const uint8_t* data) {
    if(store.nextToken>0xFFFFFFu)return {};
    size_t n=store.resident.load(std::memory_order_relaxed);
    do {
        if(owner.size>store.limit || n>store.limit-owner.size)return {};
    } while(!store.resident.compare_exchange_weak(n,n+owner.size));
    std::shared_ptr<Image> image;
    try {image=std::make_shared<Image>();image->bytes.resize(owner.size);}
    catch(const std::bad_alloc&) {store.resident.fetch_sub(owner.size);return {};}
    image->charge=owner.size;store.live.fetch_add(1);
    size_t peak=store.peak.load();
    while(peak<n+owner.size && !store.peak.compare_exchange_weak(peak,n+owner.size)){}
    image->id=owner.id;image->version=++owner.version;image->token=store.nextToken++;
    if(owner.current && owner.current->bytes.size()==owner.size)
        std::copy(owner.current->bytes.begin(),owner.current->bytes.end(),image->bytes.begin());
    if(count)std::memcpy(image->bytes.data()+offset,data,count);
    image->checksum=hash(*image);
    store.versions[image->token]=image;
    return image;
}
Owner& register_owner(uint32_t sheet) {
    auto i=owners.find(sheet);
    if(i!=owners.end())return *i->second;
    auto p=std::make_unique<Owner>();p->sheet=sheet;p->id=store.nextId++;
    store.backendLocked=true;
    auto* raw=p.get();owners[sheet]=std::move(p);proxies[sheet+0x10u]=raw;
    return *raw;
}
void fail(Owner& owner,const char* why) {
    owner.failed=true;owner.current.reset();++owner.version;++store.failed;
    generation.fetch_add(1,std::memory_order_release);
    std::fprintf(stderr,"[lb_texstore] failed sheet=%08X slot=%u id=%u reason=%s; upload suppressed, native job continues\n",owner.sheet,owner.slot,owner.id,why);
}
int slot_of(uint32_t sheet) {
    const uint32_t mgr=bus_read_u32(0x02151DD8u);
    if (!ram(mgr)) return -1;
    for (int i=0;i<51;++i) if (bus_read_u32(mgr+4u+4u*i)==sheet) return i;
    for (int i=51;i<250;++i) if (bus_read_u32(0x023FB000u+4u*i)==sheet) return i;
    return -1;
}
bool selected(int slot) {
    static const std::string mode=std::getenv("LB_TEXSTORE_SLOTS")?std::getenv("LB_TEXSTORE_SLOTS"):"armies";
    // Native armies: 3 x 11 slots. Fixed/common/UI sheets are 33..50.
    // The fourth army and its shared building atlas live in the extension.
    if(mode=="armies")return slot>=0 && slot<250 && (slot<33 || slot>=51);
    static const std::string slots=","+mode+",";
    return slot>=0 && slot<250 && slots.find(","+std::to_string(slot)+",")!=std::string::npos;
}
bool probe() { static const bool on=std::getenv("LB_TEXSTORE_PROBE")!=nullptr; return on; }
void original(uint32_t at) { if(auto f=lb_dispatch_original(0,at)) f(); }

// Same resumable call discipline as lb_patches.cpp's CallWrap, with at most
// four register arguments; no wrapper here accepts stack arguments.
struct Wrap {
    bool active=false, calling=false;
    uint32_t sp=0, callsp=0, lr=0;
    int stage=0;
    uint32_t object=0, position=0;
    std::array<uint32_t,4> args{};
    std::array<uint32_t,13> result{};
    uint32_t flags=0;
    LbTextureView binding, second;
};
void dispatch(Wrap& w,uint32_t at) {
    w.calling=true;
    g_cpu.R[13]=w.callsp;g_cpu.R[14]=at;g_cpu.R[15]=at;
    runtime_dispatch_with_exchange(at);
}
void begin(Wrap& w,uint32_t at,uint32_t reserve=8u) {
    w.sp=g_cpu.R[13];w.lr=g_cpu.R[14];w.callsp=(w.sp-reserve)&~7u;w.active=true;
    dispatch(w,at);
}
int state(Wrap& w,uint32_t at) {
    if(!w.active) return 0;
    if(g_cpu.R[13]!=w.callsp) { original(at);return 1; }
    if(w.calling) {w.calling=false;original(at);return 1;}
    return 2;
}
void finish(Wrap& w) {
    w.binding={};w.second={};
    g_cpu.R[13]=w.sp;g_cpu.R[14]=w.lr;w.active=false;
    lb_vwh_override_return();
}
Wrap transferWrap,completeWrap,quadWrap,sdkWrap,allocWrap,freeWrap;
uint32_t activeTransfer=0;

LbTextureView proxy_view(uint32_t p) {
    auto it=proxies.find(p);
    return it==proxies.end()?LbTextureView{}:view(it->second);
}
LbTextureView other_image(uint32_t proxy, LbTextureView a) {
    // Pick another real army sheet with the same format/dimensions, so the
    // diagnostic duplicate emits exactly the same native texture parameter.
    for(auto& item:owners) {
        Owner* b=item.second.get();
        if(!b->current || b->id==a.id || b->size!=a.size) continue;
        bool same=true;
        for(uint32_t off=0xCu;off<=0x1Cu;off+=4u)
            if(bus_read_u32(proxy+off)!=bus_read_u32(b->sheet+0x10u+off)) same=false;
        if(same && std::memcmp(a.bytes,b->current->bytes.data(),a.size)!=0) return view(b);
    }
    return {};
}
void draw(Wrap& w,uint32_t at,bool sdk) {
    if(!lb_texture_enabled()) {original(at);return;}
    const int st=state(w,at);
    if(st==1) return;
    if(st==2) {
        pending={};
        if(w.stage==1) {
            for(int i=0;i<13;++i) w.result[i]=g_cpu.R[i];
            w.flags=g_cpu.cpsr;
            w.stage=2;
            // Repeat a private GRAPHICS command on our DTCM frame. The
            // original can be embedded in a unit: never write to that object.
            // Both native callers load identity before 0204C210. Its first
            // draw leaves a translate/scale behind, so reset that matrix
            // before repeating (otherwise the duplicate compounds it).
            bus_write_u32(0x04000454u,0); // MTX_IDENTITY, same active mode
            const uint32_t scratch=w.callsp+0x10u;
            for(uint32_t i=0;i<0x60u;++i) bus_write_u8(scratch+i,bus_read_u8(w.object+i));
            bus_write_u16(scratch+8u,uint16_t(w.position+40u));
            for(int i=0;i<4;++i) g_cpu.R[i]=w.args[i];
            g_cpu.R[0]=scratch;
            pending=w.second;
            dispatch(w,at);return;
        }
        if(w.stage==2) {
            for(int i=0;i<13;++i) g_cpu.R[i]=w.result[i];
            g_cpu.cpsr=w.flags;
        }
        finish(w);return;
    }
    if(sdk)++store.sdkCalls;
    uint32_t p=0;
    if(!sdk && graphics_data(g_cpu.R[0])) {
        // 0204C3E8 uses cmd+14 as the attribute pointer, not cmd+0.
        const uint32_t attrs=bus_read_u32(g_cpu.R[0]+0x14u);
        if(ram(attrs)) p=attrs-0xCu;
    }
    if(sdk && graphics_data(g_cpu.R[1])) {
        const uint32_t attrs=bus_read_u32(g_cpu.R[1]+0xCu);
        if(ram(attrs)) p=attrs-0xCu;
    }
    auto binding=proxy_view(p);
    if(auto i=proxies.find(p);i!=proxies.end() &&
       (i->second->failed || i->second->retiring || !binding.pin)) {
        if(++store.skipped<=32)
            std::fprintf(stderr,"[lb_texstore] skip picture sheet=%08X id=%u version=%u failed=%u\n",i->second->sheet,i->second->id,i->second->version,i->second->failed);
        lb_vwh_override_return();return;
    }
    if(!binding.id && !owners.empty()) {
        static std::vector<uint32_t> observed;
        const uint32_t key=p?p:g_cpu.R[0];
        if(observed.size()<32 && std::find(observed.begin(),observed.end(),key)==observed.end()) {
            observed.push_back(key);
            std::fprintf(stderr,"[lb_texstore] native emitter=%08X command=%08X proxy=%08X manager_slot=%d\n",at,g_cpu.R[0],p,slot_of(p-0x10u));
        }
    }
    if(!binding.id) {original(at);return;}
    if(sdk)++store.sdkHosted;else ++store.quadHosted;
    if(proxies[p]->lastDraw!=binding.version) {
        proxies[p]->lastDraw=binding.version;
        const uint32_t sh=proxies[p]->sheet;
        std::fprintf(stderr,"[lb_texstore] draw-ready sheet=%08X proxy=%08X id=%u version=%u loaded=%u busy=%u/%u/%u job=%08X emitter=%08X\n",sh,p,binding.id,binding.version,bus_read_u8(sh+8u),bus_read_u8(sh+0x89u),bus_read_u8(sh+0x8Au),bus_read_u8(sh+0x8Bu),bus_read_u32(sh+0x8Cu),at);
    }
    w.binding=binding;w.stage=0;w.object=g_cpu.R[0];
    for(int i=0;i<4;++i) w.args[i]=g_cpu.R[i];
    w.second=(!sdk && probe())?other_image(p,binding):LbTextureView{};
    if(w.second.id) {
        w.stage=1;w.position=bus_read_u16(w.object+8u);
        static unsigned logged=0;
        if(logged++<8) std::fprintf(stderr,"[lb_texstore] probe real army images %u/v%u -> %u/v%u; same native proxy/parameter, second graphics quad offset40\n",binding.id,binding.version,w.second.id,w.second.version);
    }
    pending=binding;begin(w,at,w.second.id?0x80u:8u);
}
} // namespace

bool lb_texture_register_hook(uint32_t address) {
    if(address==kTestArmySeat)return std::getenv("LB_TEST_ARMIES")!=nullptr;
    if(lb_texture_enabled())return true;
    switch(address) {
    case kAlloc:case kTransfer:case kUpload:case kComplete:case kFree:
    case kQuad:case kSdk:case kNativeAlloc:return false;
    default:return true;
    }
}
// Test aid only: the army screen refreshes the records every frame. Write at
// its native start boundary, before 020F5398 reads each record's choice byte.
// All test copies receive the same explicit stock choices. No roster, Team,
// command or RNG is patched; native seating performs the stock initialization.
extern "C" void lb_texture_test_armies_override() {
    static const char* spec=std::getenv("LB_TEST_ARMIES");
    int a[4]{};
    if(spec && (g_cpu.R[14]&~1u)==0x020F5398u &&
       std::sscanf(spec,"%d,%d,%d,%d",a,a+1,a+2,a+3)==4 &&
       std::all_of(a,a+4,[](int v){return v>=124 && v<=129;})) {
        for(unsigned i=0;i<4;++i)bus_write_u8(0x023F9520u+0x2Cu*i+0x23u,uint8_t(a[i]));
        std::fprintf(stderr,"[lb_texstore_test] native seating ordinal %u: lobby army choices %d,%d,%d,%d\n",g_cpu.R[8],a[0],a[1],a[2],a[3]);
    }
    original(kTestArmySeat);
}
bool lb_texture_backend_change_allowed(const char* target) {
    if(!lb_texture_active || !store.backendLocked)return true;
    if(++store.backendRefusals<=4)
        std::fprintf(stderr,"[lb_texstore] refused backend change to %s: host textures used; select NDS_3D_RENDERER and restart\n",target);
    return false;
}
std::string lb_texture_debug_status() {
    size_t current=0,leases=0;
    for(const auto& p:owners)if(p.second->current)current+=p.second->current->bytes.size();
    for(const auto& p:store.queued)leases+=p.second.refs;
    std::string s="{\"enabled\":"+std::string(lb_texture_active?"true":"false")+
        ",\"owners\":"+std::to_string(owners.size())+",\"raw\":"+std::to_string(store.resident.load())+
        ",\"current_bytes\":"+std::to_string(current)+",\"peak\":"+std::to_string(store.peak.load())+
        ",\"live\":"+std::to_string(store.live.load())+",\"versions\":"+std::to_string(store.versions.size())+
        ",\"leases\":"+std::to_string(leases)+",\"retired\":"+std::to_string(store.retired.load())+
        ",\"failed\":"+std::to_string(store.failed)+",\"backend_locked\":"+(store.backendLocked?"true":"false")+
        ",\"uploads\":"+std::to_string(store.uploads)+",\"partials\":"+std::to_string(store.partials)+
        ",\"sdk_calls\":"+std::to_string(store.sdkCalls)+",\"sdk_hosted\":"+std::to_string(store.sdkHosted)+
        ",\"quad_hosted\":"+std::to_string(store.quadHosted)+
        ",\"backend_refusals\":"+std::to_string(store.backendRefusals)+",\"sheets\":[";
    std::vector<const Owner*> ordered;
    for(const auto& p:owners)ordered.push_back(p.second.get());
    std::sort(ordered.begin(),ordered.end(),[](auto a,auto b){return a->slot<b->slot;});
    for(const auto* p:ordered) {
        if(s.back()!='[')s+=',';
        s+="{\"sheet\":"+std::to_string(p->sheet)+",\"slot\":"+std::to_string(p->slot)+
            ",\"id\":"+std::to_string(p->id)+",\"version\":"+std::to_string(p->version)+
            ",\"size\":"+std::to_string(p->size)+",\"failed\":"+(p->failed?"true":"false")+"}";
    }
    return s+"]}";
}
std::string lb_texture_debug_backend_request(const std::string& target) {
    if(target!="soft" && target!="compute")return "{\"error\":\"renderer must be soft or compute\"}";
    if(!lb_texture_backend_change_allowed(target.c_str()))
        return "{\"ok\":false,\"refused\":true,\"reason\":\"host textures used; set NDS_3D_RENDERER and restart\"}";
    if(target=="soft") {nds_gpu3d_use_soft_renderer(true);return "{\"ok\":true}";}
    return nds_gpu3d_use_compute_renderer()?"{\"ok\":true}":"{\"ok\":false,\"reason\":\"compute unavailable\"}";
}
uint64_t lb_texture_generation() {return generation.load(std::memory_order_acquire);}
LbTextureView lb_texture_take_binding() {
    auto b=std::move(pending);pending={};
    if(b.pin) {
        auto& q=store.queued[b.token];q.view=b;++q.refs;++store.enqueued;
    }
    return b;
}
LbTextureView lb_texture_view(uint32_t token) {
    if(!lb_texture_enabled() || !token)return {};
    auto i=store.queued.find(token);
    if(i!=store.queued.end()) {
        auto b=i->second.view;
        if(!--i->second.refs)store.queued.erase(i);
        ++store.consumed;return b;
    }
    // A token must have been leased when the FIFO entry was constructed.
    // Never turn an invalid host token into an address-zero native binding.
    std::fprintf(stderr,"[lb_texstore] ERROR host FIFO token %u has no lease\n",token);
    LbTextureView failed;failed.id=UINT32_MAX;failed.suppressed=true;return failed;
}
bool lb_texture_token_live(uint32_t token) {
    auto i=store.versions.find(token);
    return i!=store.versions.end() && !i->second.expired();
}
void lb_texture_collect() {
    if(!lb_texture_enabled())return;
    for(auto i=store.versions.begin();i!=store.versions.end();)
        if(i->second.expired())i=store.versions.erase(i);else ++i;
    static uint32_t frames=0;static size_t last=SIZE_MAX;
    const size_t raw=store.resident.load();
    if((++frames%120)==0 || (raw==0 && last!=0)) {
        std::fprintf(stderr,"[lb_texstore] lifetime owners=%zu queued=%zu versions=%zu live=%zu raw=%zu peak=%zu retired=%zu uploads=%llu partial=%llu failed=%llu skipped=%llu\n",
            owners.size(),store.queued.size(),store.versions.size(),store.live.load(),
            raw,store.peak.load(),store.retired.load(),(unsigned long long)store.uploads,
            (unsigned long long)store.partials,(unsigned long long)store.failed,
            (unsigned long long)store.skipped);
    }
    last=raw;
}
bool lb_texture_drain_requested() {
    return lb_texture_enabled() && store.drain && owners.empty() && store.queued.empty();
}
void lb_texture_render_drained() {store.drain=false;generation.fetch_add(1,std::memory_order_release);}
void lb_texture_gpu_reset() {pending={};store.queued.clear();}

extern "C" void lb_texture_alloc_override() {
    if(!lb_texture_enabled()) {original(kAlloc);return;}
    const int st=state(allocWrap,kAlloc);
    if(st==1)return;
    if(st==2) {
        const uint32_t sh=allocWrap.object;
        if(bus_read_u32(sh+0x58u)==0) {
            auto& owner=register_owner(sh);
            owner.size=bus_read_u32(sh+0x60u);owner.slot=slot_of(sh);
            fail(owner,"native-allocation-key-zero");
        }
        finish(allocWrap);return;
    }
    const uint32_t sh=g_cpu.R[0];
    if(!ram(sh) || bus_read_u32(sh+0xCu)!=2u) {original(kAlloc);return;}
    const int slot=slot_of(sh);
    if(!selected(slot)) {allocWrap.object=sh;begin(allocWrap,kAlloc);return;}
    auto& owner=register_owner(sh);owner.slot=slot;owner.size=bus_read_u32(sh+0x60u);
    owner.failed=false;owner.retiring=false;
    bus_write_u32(sh+0x58u,0);bus_write_u32(sh+0x5Cu,0);
    if(!owner.size || owner.size>0x80000u)fail(owner,"unsupported-size");
    else if(owner.size>store.limit)fail(owner,"host-budget");
    std::fprintf(stderr,"[lb_texstore] allocate slot=%u sheet=%08X proxy=%08X id=%u version=%u bytes=%u native_key=0 native_address=0 limit=%zu\n",
        owner.slot,sh,sh+0x10u,owner.id,owner.version,owner.size,store.limit);
    lb_vwh_override_return();
}
extern "C" void lb_texture_native_alloc_override() {
    if(lb_texture_enabled() && allocWrap.active) {
        static const int slot=[] {const char* s=std::getenv("LB_TEXSTORE_TEST_NATIVE_FAIL_SLOT");return s?std::atoi(s):-1;}();
        if(slot>=0 && slot_of(allocWrap.object)==slot) {
            // Test-only: exercise the real allocator's oversize rejection.
            // The sheet/descriptor retain their actual size and normal job.
            g_cpu.R[0]=0x80000u;
            std::fprintf(stderr,"[lb_texstore] force real native allocator failure slot=%d\n",slot);
        }
    }
    original(kNativeAlloc);
}
extern "C" void lb_texture_transfer_override() {
    if(!lb_texture_enabled()) {original(kTransfer);return;}
    const int st=state(transferWrap,kTransfer);
    if(st==1)return;
    if(st==2){activeTransfer=0;finish(transferWrap);return;}
    activeTransfer=g_cpu.R[1];begin(transferWrap,kTransfer);
}
namespace {
bool source_span(uint32_t p,uint32_t n) {
    return (ram(p) && n<=0x02400000u-p) ||
           (p>=0x027E0000u && p<0x027E4000u && n<=0x027E4000u-p);
}
bool publish(Owner& owner,uint32_t offset,const uint8_t* src,uint32_t bytes) {
    auto image=make_image(owner,offset,bytes,src);
    if(!image) {fail(owner,"host-budget-or-allocation");return false;}
    owner.current=std::move(image);owner.failed=false;
    ++store.uploads;if(offset || bytes!=owner.size)++store.partials;
    generation.fetch_add(1,std::memory_order_release);
    return true;
}
}
extern "C" void lb_texture_upload_override() {
    if(!lb_texture_enabled() || !ram(activeTransfer) || bus_read_u32(activeTransfer+0x10u)!=11u) {original(kUpload);return;}
    const uint32_t proxy=bus_read_u32(activeTransfer+0x30u);
    auto it=proxies.find(proxy);
    if(it==proxies.end()) {original(kUpload);return;}
    Owner& owner=*it->second;
    const uint32_t offset=g_cpu.R[1],bytes=g_cpu.R[2],src=g_cpu.R[0];
    if(owner.retiring || owner.failed) {lb_vwh_override_return();return;}
    if(offset>owner.size || bytes>owner.size-offset || !source_span(src,bytes)) {
        fail(owner,"invalid-upload-range");lb_vwh_override_return();return;
    }
    try {
        std::vector<uint8_t> data(bytes);
        for(uint32_t i=0;i<bytes;++i)data[i]=bus_read_u8(src+i);
        static const bool split=std::getenv("LB_TEXSTORE_TEST_SPLIT")!=nullptr;
        const uint32_t first=split && bytes>1?bytes/2:bytes;
        bool ok=publish(owner,offset,data.data(),first);
        if(ok && first<bytes)ok=publish(owner,offset+first,data.data()+first,bytes-first);
        if(ok)std::fprintf(stderr,"[lb_texstore] upload sheet=%08X proxy=%08X id=%u version=%u offset=%u bytes=%u hash=%08X native-copy=suppressed busy=%u/%u/%u split=%u raw=%zu\n",
            owner.sheet,proxy,owner.id,owner.version,offset,bytes,owner.current->checksum,
            bus_read_u8(owner.sheet+0x89u),bus_read_u8(owner.sheet+0x8Au),bus_read_u8(owner.sheet+0x8Bu),
            first<bytes,store.resident.load());
    } catch(const std::bad_alloc&) {fail(owner,"host-staging-allocation");}
    lb_vwh_override_return();
}
extern "C" void lb_texture_complete_override() {
    if(!lb_texture_enabled()) {original(kComplete);return;}
    const int st=state(completeWrap,kComplete);
    if(st==1)return;
    if(st==2){
        const uint32_t sh=completeWrap.object;
        if(auto i=owners.find(sh);i!=owners.end()) {
            const auto& owner=*i->second;
            std::fprintf(stderr,"[lb_texstore] complete sheet=%08X proxy=%08X id=%u version=%u loaded=%u busy=%u/%u/%u job=%08X failed=%u\n",
                sh,sh+0x10u,owner.id,owner.version,bus_read_u8(sh+8u),bus_read_u8(sh+0x89u),bus_read_u8(sh+0x8Au),
                bus_read_u8(sh+0x8Bu),bus_read_u32(sh+0x8Cu),owner.failed);
        }
        proxies.erase(completeWrap.args[0]);
        finish(completeWrap);return;
    }
    const uint32_t job=g_cpu.R[0];completeWrap.object=ram(job)?bus_read_u32(job+0xCu):0;
    completeWrap.args[0]=ram(job)?bus_read_u32(job+0x10u):0;
    begin(completeWrap,kComplete);
}
extern "C" void lb_texture_free_override() {
    if(!lb_texture_enabled()) {original(kFree);return;}
    const int st=state(freeWrap,kFree);
    if(st==1)return;
    if(st==2) {
        const uint32_t sh=freeWrap.object;
        if(auto i=owners.find(sh);i!=owners.end()) {
            const uint32_t id=i->second->id;
            for(auto p=proxies.begin();p!=proxies.end();)
                if(p->second==i->second.get())p=proxies.erase(p);else ++p;
            owners.erase(i);store.palettes.erase(id);store.drain=owners.empty();
            generation.fetch_add(1,std::memory_order_release);
            std::fprintf(stderr,"[lb_texstore] detach sheet=%08X id=%u; remaining readers own their versions\n",sh,id);
        }
        finish(freeWrap);return;
    }
    const uint32_t sh=g_cpu.R[0];
    if(auto i=owners.find(sh);i!=owners.end()) {
        i->second->retiring=true;freeWrap.object=sh;begin(freeWrap,kFree);
    } else original(kFree);
}
extern "C" void lb_texture_quad_override(){draw(quadWrap,kQuad,false);}
extern "C" void lb_texture_sdk_override(){draw(sdkWrap,kSdk,true);}

// Called before the native image-transfer enqueue. This is the only hook in
// the existing image_xfer_override; it leaves portrait/UI processing intact.
extern "C" void lb_texture_note_transfer(uint32_t job,uint32_t proxy,uint32_t name) {
    if(!lb_texture_enabled() || !ram(job) || bus_read_u32(job)!=0x021449C0u)return;
    const uint32_t sh=bus_read_u32(job+0xCu);auto i=owners.find(sh);
    if(i!=owners.end()) {
        proxies[proxy]=i->second.get();
        char asset[192]{};
        for(unsigned n=0;n+1<sizeof(asset) && ram(name+n);++n) {
            asset[n]=char(bus_read_u8(name+n));if(!asset[n])break;
        }
        std::fprintf(stderr,"[lb_texstore] enqueue slot=%u sheet=%08X temporary_proxy=%08X id=%u asset=%s\n",i->second->slot,sh,proxy,i->second->id,asset);
    }
}

void lb_texture_queue_trace(const char* stage,const LbTextureView& b,uint32_t param) {
    if(!b.id) {
        if(lb_texture_enabled() && std::strcmp(stage,"native packed")==0 && ((param>>26)&7u)) {
            uint32_t empty=0;
            if(nativePackedParameter.compare_exchange_strong(empty,param))
                std::fprintf(stderr,"[lb_texstore] native packed/model binding token=0 parameter=%08X\n",param);
        }
        return;
    }
    std::lock_guard<std::mutex> lock(traceMutex);static unsigned n=0;
    if(n++<48)std::fprintf(stderr,"[lb_texstore] %s id=%u version=%u native=%08X bytes=%u\n",stage,b.id,b.version,param,b.size);
}
void lb_texture_polygon_trace(const LbTextureView& b,uint32_t param,uint32_t pal) {
    if(!lb_texture_enabled())return;
    static uint32_t id=0,v=0,checksum=0,pp=0,pl=0;static unsigned n=0;
    const uint32_t h=b.pin?b.pin->checksum:0;
    if(b.id && id && b.id!=id && param==pp && pal==pl && n++<16)
        std::fprintf(stderr,"[lb_texstore] adjacent polygons ids=%u/v%u,%u/v%u identical_native=%08X palette=%08X different_pixels=%d\n",id,v,b.id,b.version,param,pal,h!=checksum);
    id=b.id;v=b.version;checksum=h;pp=param;pl=pal;
}
void lb_texture_palette_trace(const LbTextureView& b,uint32_t palette) {
    if(!b.id)return;
    auto i=store.palettes.find(b.id);
    if(i==store.palettes.end() || i->second!=palette) {
        store.palettes[b.id]=palette;
        std::fprintf(stderr,"[lb_texstore] palette id=%u version=%u base=%08X\n",b.id,b.version,palette);
    }
}
void lb_texture_sample_trace(const char* renderer,const LbTextureView& b,uint32_t param) {
    if(!lb_texture_enabled())return;
    static std::atomic<uint64_t> seen[2]{};static std::atomic<bool> resumed[2]{}, nativeModel[2]{};
    const unsigned k=renderer[0]=='s'?0:1;
    if(b.id && b.id<64) {
        const uint64_t bit=1ull<<b.id;
        if(seen[k].load(std::memory_order_relaxed)&bit)return;
        if(!(seen[k].fetch_or(bit)&bit))std::fprintf(stderr,"[lb_texstore] sample %s id=%u version=%u native=%08X bytes=%u\n",renderer,b.id,b.version,param,b.size);
    } else if(!b.id && seen[k].load(std::memory_order_relaxed)) {
        if(!resumed[k].exchange(true))
            std::fprintf(stderr,"[lb_texstore] %s native texture resumed parameter=%08X\n",renderer,param);
        if(param==nativePackedParameter.load(std::memory_order_relaxed) && !nativeModel[k].exchange(true))
            std::fprintf(stderr,"[lb_texstore] %s native packed/model sampled after host parameter=%08X\n",renderer,param);
    }
}
void lb_texture_fastpath_trace(const LbTextureView& a,const LbTextureView& b,uint32_t p) {
    if(!a.id || !b.id || lb_texture_same(a,b))return;
    std::lock_guard<std::mutex> lock(traceMutex);static unsigned n=0;
    if(a.id && b.id && !lb_texture_same(a,b) && n++<16)std::fprintf(stderr,"[lb_texstore] compute fastpath rejected identical_native=%08X different ids=%u/v%u,%u/v%u\n",p,a.id,a.version,b.id,b.version);
}
void lb_texture_decode_trace(const LbTextureView& b,uint32_t layer,const uint32_t* pixels,uint32_t count) {
    if(!b.id)return;
    static unsigned n=0;if(n++>=16)return;
    uint32_t h=2166136261u;
    const auto* bytes=reinterpret_cast<const uint8_t*>(pixels);
    for(uint32_t i=0;i<count*4u;++i)h=(h^bytes[i])*16777619u;
    std::fprintf(stderr,"[lb_texstore] decoded compute id=%u version=%u layer=%u pixels=%u rgba_hash=%08X\n",b.id,b.version,layer,count,h);
}
void lb_texture_pixel_trace(const LbTextureView& b,uint16_t color,uint8_t alpha) {
    if(!b.id || b.id>=64 || !alpha)return;
    static std::atomic<uint64_t> seen{0};const uint64_t bit=1ull<<b.id;
    if(seen.load(std::memory_order_relaxed)&bit)return;
    if(!(seen.fetch_or(bit)&bit))std::fprintf(stderr,"[lb_texstore] opaque soft pixel id=%u version=%u color=%04X alpha=%u\n",b.id,b.version,color,alpha);
}

#ifdef LB_TEXTURE_STORE_SELFTEST
int lb_texture_run_selftest() {
    if(!lb_texture_enabled())return 90;
    store.limit=24u*1024u;
    Owner owner;owner.id=1;owner.size=4096;
    std::vector<uint8_t> pixels(owner.size);
    for(size_t i=0;i<pixels.size();++i)pixels[i]=uint8_t(i*13u+7u);
    if(!publish(owner,0,pixels.data(),uint32_t(pixels.size())))return 1;
    auto first=view(owner.current);
    const uint32_t originalHash=owner.current->checksum;
    pending=first;
    auto queueCopy=lb_texture_take_binding();
    const uint32_t token=queueCopy.token;
    first={};queueCopy={};owner.current.reset();
    if(store.live!=1 || store.queued.size()!=1)return 2;
    auto latched=lb_texture_view(token);
    if(!latched.pin || !store.queued.empty())return 3;
    std::atomic<bool> stop{false};std::atomic<unsigned> errors{0},reads{0};
    std::array<std::thread,3> readers;
    for(auto& t:readers)t=std::thread([snapshot=latched,&stop,&errors,&reads,originalHash] {
        while(!stop.load()) {
            if(hash(*snapshot.pin)!=originalHash)++errors;
            LbTextureReadScope scope(snapshot);
            if(lb_texture_read<uint8_t>(17)!=uint8_t(17*13+7))++errors;
            ++reads;std::this_thread::yield();
        }
    });
    owner.current=latched.pin;
    auto expected=pixels;
    std::array<LbTextureView,2> banks;
    bool ok=true;
    for(unsigned n=0;n<1000;++n) {
        std::array<uint8_t,64> piece;piece.fill(uint8_t(n));
        const uint32_t offset=(n*64u)%(owner.size-64u);
        if(!publish(owner,offset,piece.data(),uint32_t(piece.size()))) {ok=false;break;}
        banks[n%2]=view(owner.current);
        std::copy(piece.begin(),piece.end(),expected.begin()+offset);
        if(owner.current->bytes!=expected)++errors; // unchanged cropped regions survive
        if((n%32)==0)lb_texture_collect();
    }
    stop=true;for(auto& t:readers)t.join();
    if(!ok || errors || !reads)return 4;
    owner.current.reset();latched={};banks={};lb_texture_collect();
    if(store.resident || store.live || !store.versions.empty() || !store.queued.empty())return 5;
    store.limit=0;
    if(publish(owner,0,pixels.data(),uint32_t(pixels.size())) || !owner.failed || store.resident)return 6;
    std::fprintf(stderr,"[lb_texstore_test] PASS: 1000 partial versions; three delayed readers; %u snapshot reads; peak=%zu <=24576; final raw/live/queued/versions=0; budget failure suppressed\n",reads.load(),store.peak.load());
    return 0;
}
#endif

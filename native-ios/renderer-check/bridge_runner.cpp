// 実際の上流PTR32、GXTexObj、物理アドレス変換を動的MEM1へ接続して実行する。
#include "renderer_namespace.h"
#include "guest_bridge.h"
#include "gx_internal.h"
#include <dolphin/gx.h>
#include "sms_gx/gx_pc.h"
#include <cstdio>
#include <cstring>
#include <pthread.h>
#include <type_traits>
static int checks;
#define CHECK(x) do { ++checks; if(!(x)) { std::fprintf(stderr,"検査失敗 %d: %s\n",__LINE__,#x); return 1; } } while(0)
struct Layout { u32 tag; PTR32(u8) data; u32 end; };
static_assert(sizeof(Layout)==12 && offsetof(Layout,end)==8,"32bit配置を維持する");
static void *wrong_thread(void *result) { *static_cast<int*>(result)=orre_renderer_memory_release(); return nullptr; }
static int run(bool invalid) {
    OrreGuestWindow window{};
    CHECK(!orre_renderer_memory_acquire(nullptr));
    CHECK(!orre_renderer_memory_release());
    CHECK(orre_guest_window_open(&window));
    if(invalid) {
        port_ptr32<u8> pointer{};
        pointer=reinterpret_cast<u8*>((orre_guest_base+(UINT64_C(1)<<32))|UINT64_C(0x80000080));
        return 99; // trapしなければ失敗。
    }
    CHECK((orre_guest_base & UINT64_C(0xffffffff))==0);
    CHECK(orre_renderer_memory_acquire(&window));
    CHECK(orre_renderer_memory_active() && window.runtime_users==1);
    CHECK(!orre_renderer_memory_acquire(&window));
    orre_guest_window_close(&window);
    CHECK(window.reservation && orre_guest_base);
    port_ptr32<u8> pointer{};
    pointer=window.mem1+128;
    CHECK(pointer.raw==0x80000080u && static_cast<u8*>(pointer)==window.mem1+128);
    pointer+=32;
    CHECK(pointer.raw==0x800000a0u && static_cast<u8*>(pointer)==window.mem1+160);
    pointer-=32;
    CHECK(static_cast<u8*>(pointer)==window.mem1+128);
    pointer=nullptr;
    CHECK(pointer.raw==0 && static_cast<u8*>(pointer)==nullptr);
    pointer=reinterpret_cast<u8*>(7);
    CHECK(pointer.raw==7 && static_cast<u8*>(pointer)==reinterpret_cast<u8*>(7));
    GXTexObj texture{};
    GXInitTexObj(&texture,window.mem1+256,4,4,GX_TF_RGBA8,GX_CLAMP,GX_CLAMP,0);
    CHECK(sizeof(texture)==32 && GXGetTexObjData(&texture)==window.mem1+256);
    GXInitTexObjUserData(&texture,window.mem1+512);
    CHECK(GXGetTexObjUserData(&texture)==window.mem1+512);
    CHECK(GXPC_PtrToPhys(window.mem1+256)==256);
    CHECK(GXPC_PhysToPtr(256)==window.mem1+256);
    CHECK(GXPC_PhysToPtr(0x80000100u)==window.mem1+256);
    if(window.mem1_uncached) {
        auto *cached=window.mem1+256;
        auto *uncached=window.mem1_uncached+256;
        CHECK(uncached!=cached);
        CHECK(GXPC_PtrToPhys(uncached)==256 && GXPC_PhysToPtr(0xc0000100u)==cached);
        CHECK(!GXPC_PhysToPtr(0xc0000000u+ORRE_MAIN_SIZE));
        pointer=uncached;
        CHECK(pointer.raw==0xc0000100u && static_cast<u8*>(pointer)==uncached);
        const auto before=gx::writeClock();
        uncached[0]=0x5a;
        CHECK(cached[0]==0x5a);
        GXPC_InvalidateRange(uncached,32);
        CHECK(!gx::unwrittenSince(cached,32,before) && !gx::unwrittenSince(uncached,32,before));
    }
    CHECK(GXPC_PhysToPtr(ORRE_MAIN_SIZE-1)==window.mem1+ORRE_MAIN_SIZE-1);
    CHECK(!GXPC_PhysToPtr(ORRE_MAIN_SIZE));
    CHECK(!GXPC_PhysToPtr(0));
    int wrong=-1; pthread_t thread;
    CHECK(pthread_create(&thread,nullptr,wrong_thread,&wrong)==0);
    CHECK(pthread_join(thread,nullptr)==0 && wrong==0 && window.runtime_users==1);
    CHECK(orre_renderer_memory_release());
    CHECK(!orre_renderer_memory_active() && window.runtime_users==0);
    CHECK(!GXPC_PhysToPtr(256));
    orre_guest_window_close(&window);
    CHECK(!orre_guest_base && !window.reservation);
    return 0;
}
int main(int argc,char **argv) {
    if(argc==2 && !std::strcmp(argv[1],"--bad-pointer")) return run(true);
    if(run(false) || run(false)) return 1;
    std::printf("動的メモリー接続：%d項目成功。再初期化・解放と上流GXの32bitポインターを実行確認。GPU実行ではありません。\n",checks);
    return 0;
}

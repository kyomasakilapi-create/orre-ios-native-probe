#include "gx_abi_compat.h"
#include "gx_internal.h"
#include "sms_gx/gx_pc.h"
extern "C" {
#include "guest_stack.h"
#include "extra_image.h"
extern const OrreExtraImage orre_gx_abi_extra;
u32 orre_gx_abi_probe(u32);
void orre_gx_abi_tail(u32);
void orre_abi_pos(const void *,u32),orre_abi_tex(const void *,u32,u32),orre_abi_get_projection(void *);
}
#include <cmath>
#include <pthread.h>
static int checks;
#define CHECK(x) do {++checks; if(!(x)){std::fprintf(stderr,"GX ABI検査失敗 %d: %s\n",__LINE__,#x);return 1;}}while(0)
static u32 bits(float f) {u32 value; std::memcpy(&value,&f,4);return value;}
struct Run {u32 mode,result;};
static void *body(void *p) {auto *r=static_cast<Run*>(p);r->result=orre_gx_abi_probe(r->mode);return p;}
static void *tail(void *p) {orre_gx_abi_tail(*static_cast<u32*>(p));return p;}
static void *foreign(void *) {orre_abi_pos(reinterpret_cast<void*>(0x80001000u),0);return nullptr;}
static int cycle(const char *bad) {
    OrreGuestWindow window{}; char error[512]{}; void *returned=nullptr; OrreExtraState state{};
    CHECK(orre_guest_window_open(&window)); CHECK(orre_renderer_memory_acquire(&window));
    CHECK(orre_renderer_memory_window()==&window);
    CHECK(orre_extra_load(&window,&orre_gx_abi_extra,&state,error,sizeof(error)));
    CHECK(orre_extra_initialize(&state,error,sizeof(error)));
    if(bad) {
        if(!std::strcmp(bad,"range")) orre_abi_pos(window.mem1+ORRE_MAIN_SIZE-44,0);
        if(!std::strcmp(bad,"align")) orre_abi_pos(window.mem1+1,0);
        if(!std::strcmp(bad,"type")) orre_abi_tex(window.mem1,30,2);
        if(!std::strcmp(bad,"output")) orre_abi_get_projection(window.mem1+ORRE_MAIN_SIZE-24);
        if(!std::strcmp(bad,"stale")) {orre_renderer_memory_release();orre_abi_pos(window.mem1,0);}
        if(!std::strcmp(bad,"thread")) {pthread_t t;pthread_create(&t,nullptr,foreign,nullptr);pthread_join(t,nullptr);}
        return 99;
    }
    gx::resetState();
    auto run=[&](u32 mode) {Run r{mode,999};return orre_guest_stack_call(&window,body,&r,&returned,error,sizeof(error)) && returned==&r && r.result==0;};
    CHECK(run(0));
    for(int i=0;i<12;++i) CHECK(gx::g.xfMem[24+i]==bits((i+1)*0.25f));
    CHECK(run(1));
    for(int row=0;row<3;++row) for(int col=0;col<3;++col) CHECK(gx::g.xfMem[0x400+27+row*3+col]==bits((row*4+col+1)*0.25f));
    gx::g.xfMem[128]=0xdeadbeef; CHECK(run(2));
    for(int i=0;i<8;++i) CHECK(gx::g.xfMem[120+i]==bits((i+1)*0.25f));
    CHECK(gx::g.xfMem[128]==0xdeadbeef);
    CHECK(run(3));for(int i=0;i<12;++i) CHECK(gx::g.xfMem[0x500+i]==bits((i+1)*0.25f));
    CHECK(run(4));
    const float orthographic[7]={1,0.25f,1,1.5f,2,2.75f,3};
    for(int i=0;i<7;++i) CHECK(gx::g.projection[i]==orthographic[i]);
    for(int i=0;i<6;++i) CHECK(gx::g.xfReg[gx::XFR_PROJ+i]==bits(orthographic[i+1]));
    CHECK(gx::g.xfReg[gx::XFR_PROJ+6]==1);
    CHECK(run(5));
    const float perspective[7]={0,0.25f,0.75f,1.5f,1.75f,2.75f,3};
    for(int i=0;i<7;++i) CHECK(gx::g.projection[i]==perspective[i]);
    for(int i=0;i<6;++i) CHECK(gx::g.xfReg[gx::XFR_PROJ+i]==bits(perspective[i+1]));
    CHECK(gx::g.xfReg[gx::XFR_PROJ+6]==0);
    std::memset(window.mem1+0xffc,0xa5,36);CHECK(run(6));
    for(int i=0;i<7;++i) CHECK(orre_read_be32(window.mem1+0x1000+i*4)==bits(perspective[i]));
    CHECK(window.mem1[0xfff]==0xa5 && window.mem1[0x101c]==0xa5);
    CHECK(run(7));
    const float projected[3]={685,-890,7.25f};
    for(int i=0;i<3;++i) CHECK(orre_read_be32(window.mem1+0x1100+i*4)==bits(projected[i]));
    u32 address=ORRE_MEM1_BASE+ORRE_MAIN_SIZE-32;
    for(int i=0;i<8;++i) orre_write_be32(window.mem1+ORRE_MAIN_SIZE-32+i*4,bits((i+1)*0.5f));
    gx::g.xfMem[128]=0xcafebabe;
    CHECK(orre_guest_stack_call(&window,tail,&address,&returned,error,sizeof(error)) && returned==&address);
    for(int i=0;i<8;++i) CHECK(gx::g.xfMem[120+i]==bits((i+1)*0.5f));
    CHECK(gx::g.xfMem[128]==0xcafebabe);
    CHECK(orre_renderer_memory_release());CHECK(!orre_renderer_memory_window());
    orre_guest_window_close(&window);CHECK(!orre_guest_base && !window.reservation);
    return 0;
}
int main(int argc,char **argv) {
    if(argc==2) return cycle(argv[1]);
    if(cycle(nullptr) || cycle(nullptr)) return 1;
    std::printf("変換コードと既存GX行列：%d項目成功。型・BE入出力・実XF状態・独自スタック・終了/再初期化を確認。原作ゲームの起動ではありません。\n",checks);
    return 0;
}

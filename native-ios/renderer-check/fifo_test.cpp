#include "gx_abi_compat.h"
#include "xd_fifo.h"
#ifdef ORRE_FIFO_SDK
#include "xd_fifo_sdk.h"
extern "C" void orre_fifo_sdk_abort_probe(void);
#endif
#include "gx_internal.h"
#include "mtl/glmtl.h"
extern "C" {
#include "guest_stack.h"
#include "extra_image.h"
extern const OrreExtraImage orre_game_gx_extra;
extern const uint32_t orre_game_identity_address;
void orre_game_gx_draw(void),orre_fifo_callback_probe(void *,uint32_t);
int orre_sms_fifo_guard_active(void),orre_sms_fifo_recording(void),orre_sms_renderer_context_released(void);
}
#include <vector>
static int checks;
static char failure[1024];
#ifdef ORRE_FIFO_SDK
extern "C" int orre_fifo_sdk_begin(OrreXdFifo *,OrreGuestWindow *),orre_fifo_sdk_query(OrreXdFifo *,OrreGuestWindow *,void *),orre_fifo_sdk_end(void);
extern "C" void orre_fifo_sdk_checks_reset(void);
extern "C" unsigned orre_fifo_sdk_checks(void);
extern "C" int orre_fifo_sdk_gx_init_test(OrreXdFifo *,OrreGuestWindow *);
extern "C" int orre_fifo_sdk_events(OrreXdFifo *,OrreRuntime *,OrreGuestWindow *);
extern "C" void orre_fifo_event_checks_reset(void);
extern "C" unsigned orre_fifo_event_checks(void);
extern "C" int orre_xd_fifo_sdk_unbind(void);
#endif
#define CHECK(x) do {++checks;if(!(x)){std::snprintf(failure,sizeof(failure),"XD FIFO検査失敗 %d: %s",__LINE__,#x);std::fprintf(stderr,"%s\n",failure);return 1;}}while(0)
struct Callback {
    OrreXdFifo *fifo;OrreGuestWindow *window;OrreRuntime *runtime;unsigned char *output;
    int calls=0,valid=1;uint32_t token=0;
};
struct Init {OrreExtraState *state;int result;};
static void *initialize(void *p){auto *i=static_cast<Init*>(p);char error[512];i->result=orre_extra_initialize(i->state,error,sizeof(error));return p;}
static void *draw(void *p){orre_game_gx_draw();return p;}
static void *callback_stack(void *p){auto *c=static_cast<Callback*>(p);orre_fifo_callback_probe(c->output,c->token);return p;}
static void notified(void *p,int32_t result,uint32_t token) {
    auto *c=static_cast<Callback*>(p);++c->calls;c->token=token;
    c->valid&=result==0 && !c->runtime->interrupts && orre_runtime_poll(c->runtime)==0 && !orre_xd_fifo_close(c->fifo);
    char error[512];void *returned=nullptr;
    c->valid&=orre_guest_stack_call(c->window,callback_stack,c,&returned,error,sizeof(error)) && returned==c;
    uint32_t local=orre_read_be32(c->output+4);
    c->valid&=orre_read_be32(c->output)==(token^0x13579bdfu) && orre_read_be32(c->output+8)==token+1 &&
              local>=ORRE_STACK_BASE+ORRE_STACK_GUARD && local<ORRE_STACK_BASE+ORRE_STACK_SIZE-ORRE_STACK_GUARD;
}
static void noop(void *p,int32_t,uint32_t){++*static_cast<int*>(p);}
static std::vector<unsigned char> readback() {
    int w=0,h=0;GXPC_ReadEFB(nullptr,&w,&h);if(w!=640||h!=528)return {};
    std::vector<unsigned char> full(size_t(w)*h*4),crop(64*64*4);GXPC_ReadEFB(full.data(),&w,&h);
    for(int y=0;y<64;++y)std::memcpy(crop.data()+y*64*4,full.data()+y*w*4,64*4);return crop;
}
static bool pixel(const std::vector<unsigned char>& image,int x,int y,int r,int g,int b,int tolerance=3) {
    if(image.size()!=64*64*4)return false;const auto *p=image.data()+(y*64+x)*4;
    if(std::abs(int(p[0])-r)>tolerance||std::abs(int(p[1])-g)>tolerance||std::abs(int(p[2])-b)>tolerance||p[3]!=255){
        std::fprintf(stderr,"FIFO画素(%d,%d): %u,%u,%u,%u\n",x,y,p[0],p[1],p[2],p[3]);return false;}
    return true;
}
static bool save(const char *directory,const char *name,const std::vector<unsigned char>& image) {
    char path[2048];if(std::snprintf(path,sizeof(path),"%s/%s.rgba",directory,name)>=int(sizeof(path)))return false;
    FILE *f=std::fopen(path,"wb");if(!f)return false;bool ok=std::fwrite(image.data(),1,image.size(),f)==image.size();return std::fclose(f)==0&&ok;
}
static int cycle(const char *directory,int round) {
    struct Lifetime {
        OrreGuestWindow window{};OrreRuntime runtime{};OrreXdFifo *fifo=nullptr;bool renderer=false;
        ~Lifetime(){
#ifdef ORRE_FIFO_SDK
            if(fifo)orre_xd_fifo_sdk_unbind();
#endif
            if(fifo)orre_xd_fifo_close(fifo);if(renderer)GXPC_Shutdown();if(glmtl::active())glmtl::shutdown();
            if(orre_renderer_memory_active())orre_renderer_memory_release();if(orre_runtime_active(&runtime))orre_runtime_unbind(&runtime);orre_guest_window_close(&window);}
    } life;
    auto& w=life.window;auto& runtime=life.runtime;CHECK(orre_guest_window_open(&w));
    OrreDiscBoot boot{};boot.arena_low=0x80100000;boot.arena_high=0x81700000;
    CHECK(orre_runtime_bind(&runtime,&w,&boot,orre_host_monotonic_ns,nullptr));CHECK(orre_renderer_memory_acquire(&w));
    char error[512];OrreExtraState extra{};void *returned=nullptr;
    CHECK(orre_extra_load(&w,&orre_game_gx_extra,&extra,error,sizeof(error)));Init init{&extra,0};
    CHECK(orre_guest_stack_call(&w,initialize,&init,&returned,error,sizeof(error))&&init.result);
    glmtl::InitInfo info{};CHECK(glmtl::init(info));life.renderer=true;CHECK(GXPC_Init(glmtl::getProc,1));CHECK(GXInit(w.mem1+0x20000,0x10000));
    GXPC_SetAutoPresent(0);GXSetViewport(0,0,64,64,0,1);GXSetScissor(0,0,64,64);GXSetCullMode(GX_CULL_NONE);GXSetZMode(GX_FALSE,GX_ALWAYS,GX_FALSE);GXSetDither(GX_FALSE);
    GXSetNumChans(1);GXSetChanCtrl(GX_COLOR0A0,GX_FALSE,GX_SRC_REG,GX_SRC_VTX,GX_LIGHT_NULL,GX_DF_NONE,GX_AF_NONE);
    GXSetNumTexGens(0);GXSetNumTevStages(1);GXSetTevOrder(GX_TEVSTAGE0,GX_TEXCOORD_NULL,GX_TEXMAP_NULL,GX_COLOR0A0);GXSetTevOp(GX_TEVSTAGE0,GX_PASSCLR);
    GXSetAlphaCompare(GX_ALWAYS,0,GX_AOP_AND,GX_ALWAYS,0);GXSetCopyClear({8,16,32,255},0xffffff);GXSetDispCopySrc(0,0,64,64);GXSetDispCopyDst(64,64);GXSetDispCopyYScale(1);
    GXSetCopyFilter(GX_FALSE,nullptr,GX_FALSE,nullptr);GXSetDispCopyGamma(GX_GM_1_0);GXCopyDisp(w.mem1+0x10000,GX_TRUE);
    life.fifo=orre_xd_fifo_open(&runtime);auto *s=life.fifo;CHECK(s);CHECK(!orre_xd_fifo_open(&runtime));CHECK(!orre_runtime_unbind(&runtime));
    auto *o0=w.mem1+0x1000,*o1=w.mem1+0x1100,*o2=w.mem1+0x1200;
    auto *b0=w.mem1+0x30000,*b1=w.mem1+0x31000,*b2=w.mem1+0x32000;
    CHECK(!orre_xd_fifo_init(s,o0,b0,63));CHECK(!orre_xd_fifo_init(s,o0+1,b0,1024));CHECK(!orre_xd_fifo_init(s,o0,o0,1024));
    CHECK(orre_xd_fifo_init(s,o0,b0,1024));CHECK(orre_xd_fifo_init(s,o1,b1,1024));CHECK(orre_xd_fifo_init(s,o2,b2,1024));
    CHECK(orre_xd_fifo_init(s,w.mem1+0x1304,w.mem1+0x40000,0x10000));
    CHECK(orre_read_be32(w.mem1+0x1310)==0xc000&&orre_read_be32(w.mem1+0x1314)==0x8000);
    CHECK(!orre_xd_fifo_init(s,w.mem1+0x1300,b2+512,1024));
    const uint32_t fifoBase=ORRE_MEM1_BASE+0x30000;
    CHECK(orre_xd_fifo_pointers(s,o0,b0+32,b0+96));
    CHECK(!orre_xd_fifo_init(s,o0,b1,1024));
    CHECK(orre_read_be32(o0+28)==64);
    CHECK(orre_xd_fifo_init(s,o0,b0,1024));
    CHECK(orre_read_be32(o0+20)==fifoBase);
    CHECK(orre_read_be32(o0+24)==fifoBase);
    CHECK(orre_read_be32(o0+28)==0);
    CHECK(orre_xd_fifo_init(s,o0,b0+1024,1024));
    CHECK(orre_xd_fifo_init(s,o0,b0,1024));
#ifdef ORRE_FIFO_SDK
    if(!orre_fifo_sdk_begin(s,&w))return 1;
#endif
    CHECK(orre_xd_fifo_cpu(s,o0));CHECK(orre_xd_fifo_gpu(s,o0));
    CHECK(!orre_sms_fifo_recording());
    CHECK(!orre_xd_fifo_init(s,o0,b0,1024));
    CHECK(o0[32]==1&&o0[33]==1);
    uint32_t correctBase=orre_read_be32(o1);orre_write_be32(o1,correctBase+32);
    CHECK(!orre_xd_fifo_cpu(s,o1)&&o0[32]==1&&!orre_xd_fifo_fault(s));orre_write_be32(o1,correctBase);
    Callback callback{s,&w,&runtime,w.mem1+0x6000};
    for(int wrap=0;wrap<2;++wrap) {
        auto *object=wrap?o2:o1,*buffer=wrap?b2:b1;
        if(wrap) {CHECK(orre_xd_fifo_cpu(s,o1));GXCopyDisp(w.mem1+0x10000,GX_TRUE);CHECK(orre_xd_fifo_pointers(s,object,buffer+992,buffer+992));
            orre_write_be32(static_cast<unsigned char*>(orre_guest_pointer(&w,orre_game_identity_address+12,4)),0x41000000);}
        CHECK(orre_guest_stack_call(&w,draw,&w,&returned,error,sizeof(error))&&returned==&w);GXDrawDone();auto reference=readback();
        GXCopyDisp(w.mem1+0x10000,GX_TRUE);float wrong[3][4]={{1,0,0,200},{0,1,0,0},{0,0,1,0}};GXLoadPosMtxImm(wrong,0);GXClearVtxDesc();
        CHECK(orre_xd_fifo_cpu(s,object));CHECK(orre_sms_fifo_recording());
        auto before=readback();CHECK(pixel(before,20,12,8,16,32,0));uint32_t gpuMtx=gx::g.xfMem[3];
        CHECK(orre_guest_stack_call(&w,draw,&w,&returned,error,sizeof(error))&&returned==&w);CHECK(gx::g.xfMem[3]==gpuMtx);
        CHECK(orre_xd_fifo_flush(s));uint32_t count=orre_read_be32(object+28),write=orre_read_be32(object+24);
        CHECK(count>32&&count<992&&!(count&31));CHECK((orre_xd_fifo_pi_write(s)&(1u<<26))==(wrap?1u<<26:0));
        CHECK((orre_xd_fifo_pi_write(s)&0x03ffffffu)==(write&0x03ffffffu));
        CHECK(orre_xd_fifo_gpu(s,wrap?o1:o0));CHECK((orre_xd_fifo_pi_write(s)&(1u<<26))==(wrap?1u<<26:0));
        CHECK(readback()==before);
        CHECK(orre_xd_fifo_cpu(s,wrap?o1:o0));CHECK(orre_xd_fifo_gpu(s,object));
#ifdef ORRE_FIFO_SDK
        if(!orre_fifo_sdk_query(s,&w,object))return 1;
#endif
        void *stop=orre_guest_pointer(&w,write,0);
        CHECK(!orre_xd_fifo_breakpoint(s,static_cast<unsigned char*>(stop)+1,notified,&callback,0));
        CHECK(orre_xd_fifo_breakpoint(s,b0,notified,&callback,0));CHECK(!orre_xd_fifo_run(s)&&orre_read_be32(object+28)==count&&readback()==before);
        CHECK(orre_xd_fifo_breakpoint(s,stop,notified,&callback,0x1000+wrap));
        if(!wrap) {
            int ignored=0;bool filled=true;for(int i=0;i<ORRE_EVENT_LIMIT;++i)filled&=orre_runtime_enqueue(&runtime,noop,&ignored,0,0)!=0;CHECK(filled);
            CHECK(!orre_xd_fifo_run(s));CHECK(orre_read_be32(object+28)==count);CHECK(readback()==before);CHECK(orre_runtime_poll(&runtime)==ORRE_EVENT_LIMIT&&ignored==ORRE_EVENT_LIMIT);
        }
        CHECK(orre_xd_fifo_run(s));CHECK(orre_read_be32(object+28)==0);CHECK(orre_read_be32(object+20)==write);CHECK(callback.calls==wrap);
        runtime.interrupts=0;CHECK(orre_runtime_poll(&runtime)==0&&runtime.pending==1);runtime.interrupts=1;
        CHECK(orre_runtime_poll(&runtime)==1&&callback.calls==wrap+1&&callback.valid);CHECK(orre_xd_fifo_run(s)&&runtime.pending==0);
#ifdef ORRE_FIFO_SDK
        if(!orre_fifo_sdk_query(s,&w,object))return 1;
#endif
        auto actual=readback();CHECK(actual==reference);CHECK(pixel(actual,60,60,8,16,32,0));CHECK(pixel(actual,12+wrap*8,12,207,24,24));CHECK(pixel(actual,44+wrap*8,12,37,194,24));CHECK(pixel(actual,12+wrap*8,44,37,24,194));
        if(wrap)CHECK(pixel(actual,12,12,8,16,32,0));
        if(round==0)CHECK(save(directory,wrap?"fifo-wrapped":"fifo-recorded",actual));
    }
#ifdef ORRE_FIFO_SDK
    if(!orre_fifo_sdk_events(s,&runtime,&w))return 1;
#endif
    CHECK(orre_xd_fifo_cpu(s,o2));uint32_t read=orre_read_be32(o2+20);
    CHECK(orre_xd_fifo_breakpoint(s,orre_guest_pointer(&w,read,0),notified,&callback,99));CHECK(orre_xd_fifo_run(s)&&runtime.pending==1);
#ifdef ORRE_FIFO_SDK
    if(!orre_fifo_sdk_end())return 1;
#endif
    CHECK(orre_xd_fifo_close(s));life.fifo=nullptr;CHECK(!orre_sms_fifo_guard_active()&&!orre_sms_fifo_recording());CHECK(orre_runtime_poll(&runtime)==0&&callback.calls==2);
    life.fifo=orre_xd_fifo_open(&runtime);s=life.fifo;CHECK(s);
#ifdef ORRE_FIFO_SDK
    CHECK(orre_xd_fifo_sdk_bind(s));
    auto abortFrame=[&]() {
        return orre_guest_stack_call(&w,[](void *context)->void * {
            orre_fifo_sdk_abort_probe();
            return context;
        },s,&returned,error,sizeof(error))&&returned==s;
    };
    gx::g.xfReg[gx::XFR_DUALTEX]=0;
#else
    auto abortFrame=[&]() {return orre_xd_fifo_discard_gp(s);};
#endif
    CHECK(abortFrame());
#ifdef ORRE_FIFO_SDK
    CHECK(gx::g.xfReg[gx::XFR_DUALTEX]==0);
#endif
    CHECK(orre_xd_fifo_init(s,o0,b0,1024));
    CHECK(orre_xd_fifo_init(s,o1,b1,1024));
    CHECK(orre_xd_fifo_pointers(s,o0,b0+32,b0+64));
    CHECK(orre_xd_fifo_gpu(s,o0));
    CHECK(orre_xd_fifo_save(s,o2,1));
    CHECK(orre_xd_fifo_cpu(s,o1));
    auto *writeCursor=GXPC_FifoRecordPtr();
    const uint32_t separatePi=orre_xd_fifo_pi_write(s);
    int discardNotifications=0;
    CHECK(orre_xd_fifo_breakpoint(s,b0+32,noop,&discardNotifications,99));
    CHECK(orre_xd_fifo_run(s)&&runtime.pending==1);
    CHECK(abortFrame());
#ifdef ORRE_FIFO_SDK
    CHECK(gx::g.xfReg[gx::XFR_DUALTEX]==1&&gx::g.xfReg[0]==0x3f&&gx::g.bp[0x58]==0xf);
#endif
    CHECK(!runtime.pending&&orre_runtime_poll(&runtime)==0&&discardNotifications==0);
    CHECK(GXPC_FifoRecordPtr()==writeCursor&&orre_xd_fifo_pi_write(s)==separatePi);
    CHECK(orre_read_be32(o0+20)==fifoBase&&orre_read_be32(o0+24)==fifoBase&&orre_read_be32(o0+28)==0);
    OrreXdFifoInfo discarded{};
    CHECK(!orre_xd_fifo_info(s,o2,&discarded));
    CHECK(orre_xd_fifo_cpu(s,o0));
    CHECK(orre_xd_fifo_pointers(s,o0,b0+64,b0+96));
#ifdef ORRE_FIFO_SDK
    gx::g.cpVatA[7]=0x20;
    gx::g.cpVatB[7]=0x40;
#endif
    CHECK(abortFrame());
#ifdef ORRE_FIFO_SDK
    CHECK(gx::g.cpVatA[7]==0x40000020&&gx::g.cpVatB[7]==0x80000040);
    CHECK(orre_xd_fifo_sdk_unbind());
#endif
    CHECK(orre_xd_fifo_info(s,o0,&discarded)&&discarded.cpu&&discarded.gpu);
    CHECK(discarded.read==fifoBase&&discarded.write==fifoBase&&discarded.count==0);
    CHECK(orre_xd_fifo_pi_write(s)==(fifoBase&0x03ffffffu));
    CHECK(orre_xd_fifo_close(s));life.fifo=nullptr;
    // 書込で失効した保存記述子と、移動後も有効な保存記述子を個別に検査する。
    life.fifo=orre_xd_fifo_open(&runtime);s=life.fifo;CHECK(s);
    CHECK(orre_xd_fifo_init(s,o0,b0,1024));
    CHECK(orre_xd_fifo_gpu(s,o0));
    CHECK(orre_xd_fifo_save(s,o1,1));
    CHECK(orre_xd_fifo_gpu(s,nullptr));
    CHECK(orre_xd_fifo_cpu(s,o0));
    GXPC_Write8(0);
    CHECK(orre_xd_fifo_cpu(s,nullptr));
    OrreXdFifoInfo snapshot{};
    CHECK(!orre_xd_fifo_info(s,o1,&snapshot));
    CHECK(!orre_xd_fifo_init(s,o0,b0,1024));
    CHECK(!orre_xd_fifo_info(s,o1,&snapshot));
    CHECK(orre_xd_fifo_gpu(s,o0));
    CHECK(orre_xd_fifo_save(s,o2,1));
    CHECK(orre_xd_fifo_gpu(s,nullptr));
    CHECK(orre_xd_fifo_info(s,o2,&snapshot));
    CHECK(snapshot.count>=32);
    const auto saved=snapshot;
    CHECK(orre_xd_fifo_init(s,o0,b1,1024));
    CHECK(orre_xd_fifo_info(s,o2,&snapshot));
    CHECK(snapshot.base==saved.base&&snapshot.read==saved.read&&snapshot.write==saved.write&&snapshot.count==saved.count);
    CHECK(!orre_xd_fifo_info(s,o1,&snapshot));
    CHECK(orre_xd_fifo_cpu(s,o0));
    GXPC_Write8(0);
    CHECK(orre_xd_fifo_cpu(s,nullptr));
    CHECK(orre_xd_fifo_init(s,o0,b1,1024));
    CHECK(orre_xd_fifo_info(s,o0,&snapshot));
    CHECK(snapshot.count==0&&snapshot.read==snapshot.base&&snapshot.write==snapshot.base);
    CHECK(orre_xd_fifo_close(s));life.fifo=nullptr;
    // 命令末尾の切断を隠さず、処理済み長だけ進めて再初期化を要求する。
    life.fifo=orre_xd_fifo_open(&runtime);s=life.fifo;CHECK(s);CHECK(orre_xd_fifo_init(s,o0,b0,64));
    std::memset(b0,0,64);b0[31]=0x61;CHECK(orre_xd_fifo_pointers(s,o0,b0,b0+32));CHECK(orre_xd_fifo_gpu(s,o0));
    CHECK(!orre_xd_fifo_run(s)&&orre_xd_fifo_fault(s));CHECK(orre_read_be32(o0+20)==ORRE_MEM1_BASE+0x30000+31&&orre_read_be32(o0+28)==1);
    CHECK(!orre_xd_fifo_run(s));CHECK(orre_xd_fifo_close(s));life.fifo=nullptr;
    // 64バイトのリングで未読32バイトを保護。前後の番兵も確認する。
    life.fifo=orre_xd_fifo_open(&runtime);s=life.fifo;CHECK(s);CHECK(orre_xd_fifo_init(s,o0,b0,64));std::memset(b0-16,0xa5,96);CHECK(orre_xd_fifo_cpu(s,o0));
    for(int i=0;i<100;++i)GXPC_Write8(0);CHECK(orre_xd_fifo_fault(s));CHECK(!orre_xd_fifo_flush(s));
    bool untouched=true;for(int i=0;i<16;++i)untouched&=b0[-16+i]==0xa5&&b0[64+i]==0xa5;for(int i=32;i<64;++i)untouched&=b0[i]==0xa5;CHECK(untouched);
    CHECK(orre_xd_fifo_close(s));life.fifo=nullptr;CHECK(!orre_sms_fifo_guard_active()&&!orre_sms_fifo_recording());CHECK(runtime.dependents==0&&runtime.pending==0);
#ifdef ORRE_FIFO_SDK
    life.fifo=orre_xd_fifo_open(&runtime);CHECK(life.fifo);
    if(!orre_fifo_sdk_gx_init_test(life.fifo,&w))return 1;
    CHECK(orre_xd_fifo_close(life.fifo));life.fifo=nullptr;
#endif
    GXPC_Shutdown();life.renderer=false;CHECK(orre_sms_renderer_context_released());GXPC_SetAutoPresent(1);glmtl::shutdown();CHECK(orre_renderer_memory_release());CHECK(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&w);CHECK(!orre_guest_base&&!w.reservation);return 0;
}
extern "C" int orre_xd_fifo_test(const char *directory,char *message,size_t size) {
    if(!directory||!message||!size)return 2;checks=0;failure[0]=0;
#ifdef ORRE_FIFO_SDK
    orre_fifo_sdk_checks_reset();
    orre_fifo_event_checks_reset();
#endif
    if(cycle(directory,0)||cycle(directory,1)){std::snprintf(message,size,"%s",failure);return 1;}
#ifdef ORRE_FIFO_SDK
    std::printf("FIFO SDK：%u項目成功。21種類のSDK型、32bit BEポインター出力、u8フラグ、未読残量・折り返し・再初期化を確認。全ゲーム関数表は未切替です。\n",orre_fifo_sdk_checks());
    std::printf("FIFO通知/保存：%u項目成功。登録関数の解決・独自スタックの通知・取消・保存と復元・古い内容の拒否を確認。\n",orre_fifo_event_checks());
#endif
    std::snprintf(message,size,"XD FIFO：%d項目成功。変換Cの記録・GP実行・折り返し・BE記述子・遅延通知・独自スタック・未完/上書き拒否・再初期化を確認。全ゲームのSDK登録表は未接続です。",checks);return 0;
}

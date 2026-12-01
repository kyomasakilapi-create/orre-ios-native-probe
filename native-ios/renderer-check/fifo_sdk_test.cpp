#include "xd_fifo_sdk.h"
extern "C" {
#include "guest_stack.h"
void orre_fifo_sdk_probe(void *,void *,void *);
void orre_fifo_sdk_read_probe(void *,void *);
void orre_fifo_sdk_callback_one(void);
void orre_game_colo_wgpipe_i8(unsigned char);
}
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <thread>
static unsigned checks;
const char *orre_fifo_sdk_test_mode;
#define VERIFY(x) do {++checks;if(!(x)){std::fprintf(stderr,"FIFO SDK検査失敗 %d: %s\n",__LINE__,#x);return 0;}}while(0)
struct Args {void *object,*buffer,*out;};
extern "C" void orre_fifo_sdk_init_probe(void *base,void *out);
static void *initializeGx(void *p) {
    auto *args=static_cast<Args*>(p);
    orre_fifo_sdk_init_probe(args->buffer,args->out);
    return p;
}
extern "C" int orre_fifo_sdk_gx_init_test(OrreXdFifo *s,OrreGuestWindow *w) {
    VERIFY(orre_xd_fifo_sdk_bind(s));
    auto *object=w->mem1+0x1400;
    Args args{object,w->mem1+0x60000,w->mem1+0x7000};
    VERIFY(!orre_xd_fifo_sdk_init_object(object+1));
    VERIFY(orre_xd_fifo_sdk_init_object(object));
    char error[512];void *returned=nullptr;
    VERIFY(orre_guest_stack_call(w,initializeGx,&args,&returned,error,sizeof(error))&&returned==&args);
    auto *out=static_cast<unsigned char*>(args.out);
    const uint32_t address=ORRE_MEM1_BASE+0x1400;
    VERIFY(orre_read_be32(out)==address);
    VERIFY(orre_read_be32(out+4)==address&&orre_read_be32(out+8)==address);
    OrreXdFifoInfo fifo{};
    VERIFY(orre_xd_fifo_info(s,object,&fifo)&&fifo.cpu&&fifo.gpu);
    VERIFY(fifo.base==ORRE_MEM1_BASE+0x60000&&fifo.size==0x10000&&fifo.count==0);

    auto *previousCpu=w->mem1+0x1500;
    auto *replacement=w->mem1+0x70000;
    VERIFY(orre_xd_fifo_init(s,previousCpu,replacement,0x10000));
    orre_xd_GXSetCPUFifo(previousCpu);
    orre_game_colo_wgpipe_i8(0);
    unsigned notifications=0;
    VERIFY(orre_xd_fifo_breakpoint(s,args.buffer,[](void *context,int32_t,uint32_t) {
        ++*static_cast<unsigned *>(context);
    },&notifications,0));
    VERIFY(orre_xd_fifo_run(s)&&orre_runtime_current()->pending==1);
    VERIFY(!orre_xd_fifo_reinitialize(s,object,replacement+1,0x10000));
    VERIFY(orre_xd_GXGetCPUFifo()==previousCpu&&orre_xd_GXGetGPFifo()==object&&orre_runtime_current()->pending==1);
    args.buffer=replacement;
    VERIFY(orre_guest_stack_call(w,initializeGx,&args,&returned,error,sizeof(error))&&returned==&args);
    VERIFY(orre_xd_fifo_info(s,object,&fifo)&&fifo.cpu&&fifo.gpu&&fifo.base==ORRE_MEM1_BASE+0x70000);
    VERIFY(fifo.read==fifo.base&&fifo.write==fifo.base&&fifo.count==0&&!fifo.breakpoint&&!fifo.wrapped);
    VERIFY(orre_xd_mmio_read32(0xcc003014)==0x70000&&orre_xd_mmio_read16(0xcc000000)==14);
    VERIFY(orre_read_be32(out)==address&&orre_read_be32(out+4)==address&&orre_read_be32(out+8)==address);
    VERIFY(!orre_xd_fifo_info(s,previousCpu,&fifo)&&previousCpu[32]==0&&previousCpu[33]==0);
    VERIFY(orre_runtime_poll(orre_runtime_current())==0&&notifications==0);
    VERIFY(orre_xd_fifo_sdk_unbind());
    return 1;
}
static void *setup(void *p){auto *a=static_cast<Args*>(p);orre_fifo_sdk_probe(a->object,a->buffer,a->out);return p;}
static void *query(void *p){auto *a=static_cast<Args*>(p);orre_fifo_sdk_read_probe(a->object,a->out);return p;}
static int verify(OrreXdFifo *s,OrreGuestWindow *w,void *object,bool initialize) {
    char error[512];void *returned=nullptr;auto *out=w->mem1+0x7000;
    OrreXdFifoInfo saved{};bool changed=false;
    if(!initialize){VERIFY(orre_xd_fifo_info(s,object,&saved));if(saved.count>32){orre_xd_GXInitFifoLimits(object,32,0);changed=true;}}
    std::memset(out-16,0xa5,128);Args args{object,w->mem1+0x50000,out};
    VERIFY(orre_guest_stack_call(w,initialize?setup:query,&args,&returned,error,sizeof(error))&&returned==&args);
    OrreXdFifoInfo i{};VERIFY(orre_xd_fifo_info(s,object,&i));
    uint32_t address=0;VERIFY(orre_guest_logical(w,object,&address));
    VERIFY(orre_read_be32(out)==i.base);VERIFY(orre_read_be32(out+4)==i.size);
    VERIFY(orre_read_be32(out+8)==i.read);VERIFY(orre_read_be32(out+12)==i.write);
    VERIFY(orre_read_be32(out+16)==i.high);VERIFY(orre_read_be32(out+20)==i.low);
    uint32_t cpu=0,gpu=0;
    if(auto *p=orre_xd_fifo_bound(s,0))VERIFY(orre_guest_logical(w,p,&cpu));
    if(auto *p=orre_xd_fifo_bound(s,1))VERIFY(orre_guest_logical(w,p,&gpu));
    VERIFY(orre_read_be32(out+24)==cpu);VERIFY(orre_read_be32(out+28)==gpu);
    VERIFY(orre_read_be32(out+32)==i.count);VERIFY(orre_read_be32(out+36)==(i.read^i.write^i.high^i.low));
    bool flags=out[74]==(i.count>i.high)&&out[76]==(i.count<i.low)&&out[78]==i.cpu&&out[80]==i.gpu&&out[82]==i.wrapped;
    VERIFY(flags);
    auto *go=orre_xd_fifo_bound(s,1);OrreXdFifoInfo gi{};if(go)VERIFY(orre_xd_fifo_info(s,go,&gi));
    VERIFY(out[64]==(go&&gi.count>gi.high)&&out[66]==(go&&gi.count<gi.low));
    VERIFY(out[68]==(!go||!gi.count)&&out[70]==(!go||!gi.count)&&out[72]==gi.breakpoint);
    const uint32_t cpStatus=out[64]|(out[66]<<1)|(out[68]<<2)|(out[70]<<3)|(out[72]<<4);
    VERIFY(orre_read_be32(out+40)==cpStatus);
    VERIFY(orre_read_be32(out+44)==orre_xd_fifo_pi_write(s));
    bool canary=true;
    for(int n=-16;n<0;++n)canary&=out[n]==0xa5;
    for(int n=48;n<112;++n)if(n<64||n>82||(n&1))canary&=out[n]==0xa5;
    VERIFY(canary);
    if(changed)orre_xd_GXInitFifoLimits(object,saved.high,saved.low);
    return 1;
}
extern "C" void orre_fifo_sdk_checks_reset(void){checks=0;}
extern "C" unsigned orre_fifo_sdk_checks(void){return checks;}
extern "C" int orre_fifo_sdk_begin(OrreXdFifo *s,OrreGuestWindow *w) {
    VERIFY(!orre_xd_fifo_sdk_bind(nullptr));VERIFY(orre_xd_fifo_sdk_bind(s));VERIFY(!orre_xd_fifo_sdk_bind(s));
    VERIFY(orre_xd_GXGetCPUFifo()==nullptr&&orre_xd_GXGetGPFifo()==nullptr);
    auto *o=w->mem1+0x1500;VERIFY(verify(s,w,o,true));
    if(orre_fifo_sdk_test_mode) {
        const char *mode=orre_fifo_sdk_test_mode;
        if(!std::strcmp(mode,"range"))orre_xd_GXGetFifoPtrs(o,w->mem1+0x7100,w->mem1+ORRE_MAIN_SIZE);
        if(!std::strcmp(mode,"align"))orre_xd_GXGetFifoPtrs(o,w->mem1+0x7100,w->mem1+0x7105);
        if(!std::strcmp(mode,"descriptor")){orre_write_be32(o+12,767);orre_xd_GXGetCPUFifo();}
        if(!std::strcmp(mode,"watermark"))orre_xd_GXInitFifoLimits(o,256,768);
        if(!std::strcmp(mode,"stale")){orre_xd_fifo_sdk_unbind();orre_xd_GXGetFifoSize(o);}
        if(!std::strcmp(mode,"thread")){std::thread t([o]{orre_xd_GXGetFifoSize(o);});t.join();}
        if(!std::strcmp(mode,"callback"))orre_xd_GXSetBreakPtCallback(reinterpret_cast<void*>(uintptr_t(0x817ff000)));
        if(!std::strcmp(mode,"callback-args")){
            OrreFunctionEntry entry{0x817ff000,orre_fifo_sdk_callback_one,"引数付き拒否用","i",nullptr};OrreDispatchState d{};
            if(!orre_dispatch_bind(&d,w,&entry,1,nullptr)||!orre_xd_fifo_sdk_dispatch(&d))return 0;
            orre_xd_GXSetBreakPtCallback(reinterpret_cast<void*>(uintptr_t(0x817ff000)));
        }
        if(!std::strcmp(mode,"snapshot")){
            auto *copy=w->mem1+0x1600;orre_xd_GXSaveCPUFifo(copy);orre_xd_GXSetGPFifo(nullptr);
            orre_game_colo_wgpipe_i8(0);orre_xd_GXGetFifoSize(copy);
        }
        if(!std::strcmp(mode,"alias")){auto *copy=w->mem1+0x1600;orre_xd_GXSaveCPUFifo(copy);orre_xd_GXSetGPFifo(copy);}
        std::fputs("指定したFIFO SDK拒否条件が実行されませんでした。\n",stderr);return 0;
    }
    auto *out=w->mem1+0x7000;
    // nullable出力は書かない。MEM1最終4バイトへのポインター出力も32bitだけを書き込む。
    orre_xd_GXGetFifoPtrs(o,nullptr,w->mem1+ORRE_MAIN_SIZE-4);
    VERIFY(orre_read_be32(w->mem1+ORRE_MAIN_SIZE-4)==0x800503e0);
    orre_xd_GXGetFifoLimits(o,nullptr,nullptr);orre_xd_GXGetFifoStatus(o,nullptr,nullptr,nullptr,nullptr,nullptr,nullptr);
    VERIFY(orre_read_be32(out)==0x80050000&&orre_read_be32(out+4)==1024);
    VERIFY(orre_read_be32(out+8)==0x800503e0&&orre_read_be32(out+12)==0x800503e0);
    VERIFY(orre_read_be32(out+16)==768&&orre_read_be32(out+20)==256);
    auto before=orre_read_be32(o+12);VERIFY(!orre_xd_fifo_limits(s,o,256,768));VERIFY(orre_read_be32(o+12)==before);
    orre_xd_GXSetCPUFifo(nullptr);orre_xd_GXSetGPFifo(nullptr);
    VERIFY(orre_xd_GXGetCPUFifo()==nullptr&&orre_xd_GXGetGPFifo()==nullptr);
    return 1;
}
extern "C" int orre_fifo_sdk_query(OrreXdFifo *s,OrreGuestWindow *w,void *object){return verify(s,w,object,false);}
extern "C" int orre_fifo_sdk_end(void){VERIFY(orre_xd_fifo_sdk_unbind());VERIFY(!orre_xd_fifo_sdk_unbind());return 1;}

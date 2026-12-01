#include "xd_fifo_sdk.h"
extern "C" {
#include "guest_stack.h"
void orre_fifo_sdk_save_probe(void *,void *,void *);
void orre_fifo_sdk_callback_probe(void *,void *,void *);
void orre_fifo_sdk_replace_probe(void *,void *);
void orre_fifo_sdk_callback_one(void),orre_fifo_sdk_callback_two(void),orre_fifo_sdk_poll_probe(void *);
void orre_fifo_sdk_callback_three(void);
void orre_game_colo_wgpipe_i8(unsigned char);
}
#include <cstdio>
#include <cstring>
static unsigned checks;
static OrreXdFifo *eventFifo;
static OrreRuntime *eventRuntime;
#define REQUIRE(x) do {++checks;if(!(x)){std::fprintf(stderr,"FIFO通知/保存検査失敗 %d: %s\n",__LINE__,#x);return 0;}}while(0)
extern "C" unsigned orre_fifo_event_checks(void){return checks;}
extern "C" void orre_fifo_event_checks_reset(void){checks=0;}
extern "C" uint32_t orre_fifo_poll_bridge(void){return eventRuntime?uint32_t(orre_runtime_poll(eventRuntime)):0;}
extern "C" uint32_t orre_fifo_callback_guard_bridge(void){
    return eventRuntime&&eventFifo&&!eventRuntime->interrupts&&orre_runtime_poll(eventRuntime)==0&&
           !orre_xd_fifo_sdk_unbind()&&!orre_xd_fifo_close(eventFifo);
}
extern "C" uint32_t orre_fifo_callback_rearm_bridge(void){
    if(!orre_fifo_callback_guard_bridge())return 0;
    OrreXdFifoInfo info{};auto *o=orre_xd_GXGetGPFifo();if(!orre_xd_fifo_info(eventFifo,o,&info))return 0;
    void *stop=orre_guest_pointer(eventRuntime->window,info.read,0);
    orre_xd_GXDisableBreakPt();orre_xd_GXSetBreakPtCallback(reinterpret_cast<void*>(uintptr_t(0x817ff004)));
    orre_xd_GXEnableBreakPt(stop);if(!orre_xd_fifo_run(eventFifo))return 0;
    orre_xd_GXDisableBreakPt();orre_xd_GXEnableBreakPt(stop);
    return orre_xd_fifo_run(eventFifo)&&eventRuntime->pending==2;
}
struct Args {void *a,*b,*out;};
static void *save(void *p){auto *a=static_cast<Args*>(p);orre_fifo_sdk_save_probe(a->a,a->b,a->out);return p;}
static void *control(void *p){auto *a=static_cast<Args*>(p);orre_fifo_sdk_callback_probe(a->a,a->b,a->out);return p;}
static void *replace(void *p){auto *a=static_cast<Args*>(p);orre_fifo_sdk_replace_probe(a->a,a->out);return p;}
static void *poll(void *p){auto *a=static_cast<Args*>(p);orre_fifo_sdk_poll_probe(a->out);return p;}
extern "C" int orre_fifo_sdk_events(OrreXdFifo *s,OrreRuntime *runtime,OrreGuestWindow *w) {
    eventFifo=s;eventRuntime=runtime;
    struct Cleanup {~Cleanup(){eventFifo=nullptr;eventRuntime=nullptr;}} cleanup;
    char error[512];void *returned=nullptr;auto *out=w->mem1+0x7200,*record=w->mem1+0x8000;
    auto *cpu=orre_xd_GXGetCPUFifo(),*gpu=orre_xd_GXGetGPFifo();
    auto *object=w->mem1+0x1500,*cpuCopy=w->mem1+0x1600,*gpCopy=w->mem1+0x1700;
    REQUIRE(!orre_xd_fifo_close(s));
    orre_xd_GXSetCPUFifo(nullptr);orre_xd_GXSetGPFifo(gpu);orre_xd_GXSetCPUFifo(object);
    for(int i=0;i<64;++i)orre_game_colo_wgpipe_i8(0);
    Args args{cpuCopy,gpCopy,out};
    REQUIRE(orre_guest_stack_call(w,save,&args,&returned,error,sizeof(error))&&returned==&args);
    OrreXdFifoInfo saved{},source{},gp{};
    REQUIRE(orre_xd_fifo_info(s,object,&source));REQUIRE(orre_xd_fifo_info(s,cpuCopy,&saved));REQUIRE(orre_xd_fifo_info(s,gpCopy,&gp));
    REQUIRE(saved.base==source.base&&saved.size==source.size&&saved.read==source.read&&saved.write==source.write&&saved.count==source.count);
    REQUIRE(saved.count>=64&&saved.count%32==0&&!saved.cpu&&!saved.gpu&&saved.wrapped);
    REQUIRE(orre_read_be32(out)==source.base&&orre_read_be32(out+4)==gp.base);
    REQUIRE(orre_read_be32(out+8)==saved.read&&orre_read_be32(out+12)==saved.write);
    auto prior=orre_xd_GXGetGPFifo();REQUIRE(!orre_xd_fifo_gpu(s,cpuCopy));REQUIRE(orre_xd_GXGetGPFifo()==prior);
    orre_game_colo_wgpipe_i8(0);
    REQUIRE(!orre_xd_fifo_info(s,cpuCopy,&saved));REQUIRE(!orre_xd_fifo_gpu(s,cpuCopy));REQUIRE(!orre_xd_fifo_fault(s));
    REQUIRE(orre_guest_stack_call(w,save,&args,&returned,error,sizeof(error))&&returned==&args);
    REQUIRE(orre_xd_fifo_info(s,cpuCopy,&saved));REQUIRE(saved.count>source.count&&saved.count%32==0);
    // 保存先の前後を壊さず、接続中の別オブジェクトへの上書きも拒否する。
    std::memset(w->mem1+0x17f0,0xa5,160);
    REQUIRE(!orre_xd_fifo_save(s,w->mem1+0x17ff,0));
    bool intact=true;for(int n=0;n<160;++n)intact&=w->mem1[0x17f0+n]==0xa5;REQUIRE(intact);
    REQUIRE(!orre_xd_fifo_save(s,gpu,0));
    orre_xd_GXSetCPUFifo(nullptr);orre_xd_GXSetGPFifo(nullptr);
    orre_xd_GXSetGPFifo(cpuCopy);orre_xd_GXSetCPUFifo(cpuCopy);
    REQUIRE(orre_xd_GXGetCPUFifo()==cpuCopy&&orre_xd_GXGetGPFifo()==cpuCopy);
    constexpr uint32_t one=0x817ff000,two=0x817ff004,three=0x817ff008;
    OrreFunctionEntry functions[]={{one,orre_fifo_sdk_callback_one,"自作通知1","","v"},{two,orre_fifo_sdk_callback_two,"自作通知2","","v"},{three,orre_fifo_sdk_callback_three,"自作通知3","","v"}};
    OrreDispatchState dispatch{};REQUIRE(orre_dispatch_bind(&dispatch,w,functions,3,nullptr));REQUIRE(orre_xd_fifo_sdk_dispatch(&dispatch));
    std::memset(record,0,32);
    args={reinterpret_cast<void*>(uintptr_t(one)),orre_guest_pointer(w,saved.write,0),out};
    REQUIRE(orre_guest_stack_call(w,control,&args,&returned,error,sizeof(error))&&returned==&args);REQUIRE(orre_read_be32(out)==0);
    REQUIRE(orre_xd_fifo_run(s));REQUIRE(runtime->pending==1&&orre_read_be32(record)==0);
    runtime->interrupts=0;REQUIRE(orre_runtime_poll(runtime)==0&&runtime->pending==1);runtime->interrupts=1;
    REQUIRE(orre_runtime_poll(runtime)==1);REQUIRE(orre_read_be32(record)==1&&orre_read_be32(record+8)==0x13579bdf&&orre_read_be32(record+12)==1);
    uint32_t stack=orre_read_be32(record+4);REQUIRE(stack>=ORRE_STACK_BASE+ORRE_STACK_GUARD&&stack<ORRE_STACK_BASE+ORRE_STACK_SIZE-ORRE_STACK_GUARD);
    REQUIRE(runtime->interrupts&&runtime->pending==0);REQUIRE(orre_xd_fifo_info(s,cpuCopy,&saved)&&saved.count==0&&!saved.breakpoint);
    // 到達した時点で通知は保留し、登録先を差し替えた場合は新しい関数へ送る。
    args={reinterpret_cast<void*>(uintptr_t(one)),orre_guest_pointer(w,saved.read,0),out};
    REQUIRE(orre_guest_stack_call(w,control,&args,&returned,error,sizeof(error))&&returned==&args);REQUIRE(orre_read_be32(out)==one);
    REQUIRE(orre_xd_fifo_run(s)&&runtime->pending==1);
    Args change{reinterpret_cast<void*>(uintptr_t(two)),nullptr,out};
    REQUIRE(orre_guest_stack_call(w,replace,&change,&returned,error,sizeof(error))&&returned==&change);REQUIRE(orre_read_be32(out)==one);
    REQUIRE(orre_guest_stack_call(w,poll,&change,&returned,error,sizeof(error))&&returned==&change);REQUIRE(orre_read_be32(out)==1);
    REQUIRE(orre_read_be32(record)==2&&orre_read_be32(record+8)==0x2468ace0&&orre_read_be32(record+12)==1);
    stack=orre_read_be32(record+4);REQUIRE(stack>=ORRE_STACK_BASE+ORRE_STACK_GUARD&&stack<ORRE_STACK_BASE+ORRE_STACK_SIZE-ORRE_STACK_GUARD);
    // 無効化は保留中の通知も取り消す。
    args={reinterpret_cast<void*>(uintptr_t(one)),orre_guest_pointer(w,saved.read,0),out};
    REQUIRE(orre_guest_stack_call(w,control,&args,&returned,error,sizeof(error))&&returned==&args);REQUIRE(orre_read_be32(out)==two);
    REQUIRE(orre_xd_fifo_run(s)&&runtime->pending==1);
    args={nullptr,nullptr,out};REQUIRE(orre_guest_stack_call(w,control,&args,&returned,error,sizeof(error))&&returned==&args);REQUIRE(orre_read_be32(out)==one);
    REQUIRE(runtime->pending==0&&orre_runtime_poll(runtime)==0&&orre_read_be32(record)==2);
    // 登録解除だけなら通知は到達時に消費し、コールバックを呼ばない。
    args={reinterpret_cast<void*>(uintptr_t(one)),orre_guest_pointer(w,saved.read,0),out};
    REQUIRE(orre_guest_stack_call(w,control,&args,&returned,error,sizeof(error))&&returned==&args);REQUIRE(orre_xd_fifo_run(s)&&runtime->pending==1);
    change={nullptr,nullptr,out};REQUIRE(orre_guest_stack_call(w,replace,&change,&returned,error,sizeof(error))&&returned==&change);REQUIRE(orre_read_be32(out)==one);
    REQUIRE(orre_runtime_poll(runtime)==1&&orre_read_be32(record)==2);orre_xd_GXDisableBreakPt();
    // poll中は物理的なキュー削除ができない。旧世代の通知を残して再登録し、二重呼出しを拒否する。
    args={reinterpret_cast<void*>(uintptr_t(three)),orre_guest_pointer(w,saved.read,0),out};
    REQUIRE(orre_guest_stack_call(w,control,&args,&returned,error,sizeof(error))&&returned==&args);
    REQUIRE(orre_xd_fifo_run(s)&&runtime->pending==1);REQUIRE(orre_runtime_poll(runtime)==1);
    REQUIRE(orre_read_be32(record)==3&&orre_read_be32(record+8)==0xdeadbeef&&orre_read_be32(record+12)==1&&runtime->pending==2);
    REQUIRE(orre_runtime_poll(runtime)==2&&runtime->pending==0);
    REQUIRE(orre_read_be32(record)==4&&orre_read_be32(record+8)==0x2468ace0&&orre_read_be32(record+12)==1);
    args={nullptr,nullptr,out};REQUIRE(orre_guest_stack_call(w,control,&args,&returned,error,sizeof(error))&&returned==&args);REQUIRE(orre_read_be32(out)==two);
    OrreDispatchState empty{};REQUIRE(orre_dispatch_bind(&empty,w,nullptr,0,nullptr));REQUIRE(orre_xd_fifo_sdk_dispatch(&empty));
    orre_xd_GXSetCPUFifo(nullptr);orre_xd_GXSetGPFifo(gpu);orre_xd_GXSetCPUFifo(cpu);
    REQUIRE(orre_xd_GXGetCPUFifo()==cpu&&orre_xd_GXGetGPFifo()==gpu);
    eventFifo=nullptr;eventRuntime=nullptr;return 1;
}

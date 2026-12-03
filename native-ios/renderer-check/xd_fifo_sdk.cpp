#include "xd_fifo_sdk.h"
#include "renderer_namespace.h"
#include <dolphin/gx.h>
#include "sms_gx/gx_pc.h"
extern "C" {
#include "guest_stack.h"
void orre_sms_GXFlush(void);
int orre_sms_fifo_recording(void);
void orre_sms_gx_restore_revision_state(void);
void colo_log(const char *format, ...);
}
#include <cstdio>
#include <cstdlib>
namespace {
OrreXdFifo *current;
OrreGuestWindow *window;
uint64_t generation;
OrreDispatchState dispatch{};
uint32_t callback;
void *initObject;
bool notifying=false,ownsBreakpoint=false;
bool ownsDispatch=false;
[[noreturn]] void rejected(const char *message="所有・境界・出力の条件を拒否しました。") {
    orre_xd_startup_diagnostic(message);
    std::fprintf(stderr,"FIFO SDK境界: %s\n",message);
    std::abort();
}
[[noreturn]] void rejected_fifo(OrreXdFifo *fifo, const char *operation) {
    char message[256];
    std::snprintf(message,sizeof message,"%s: %s",operation,orre_xd_fifo_error(fifo));
    rejected(message);
}
OrreXdFifo *state() {
    if(!current || !window || window->generation!=generation || orre_xd_fifo_window(current)!=window)
        rejected("GPU FIFOを借用できません。描画メモリーの寿命とゲームの実行権を確認してください。");
    if(orre_xd_fifo_fault(current))rejected_fifo(current,"GPU FIFO");
    return current;
}
OrreXdFifoInfo info(void *object,const char *operation="GX FIFOの照会") {
    auto *fifo=state();
    OrreXdFifoInfo result{};
    if(!orre_xd_fifo_info(fifo,object,&result))rejected_fifo(fifo,operation);
    return result;
}
void *bound(int gpu) {auto *s=state();auto *p=orre_xd_fifo_bound(s,gpu);if(orre_xd_fifo_fault(s))rejected();return p;}
uint16_t cpStatus() {
    auto *object=bound(1);
    if(!object)return 0x0c;
    const auto fifo=info(object);
    return (fifo.count>fifo.high) | ((fifo.count<fifo.low)<<1) |
           ((!fifo.count)<<2) | ((!fifo.count)<<3) | ((fifo.breakpoint!=0)<<4);
}
unsigned char *output(void *pointer,size_t length) {
    if(!pointer)return nullptr;
    uint32_t address=0;state();
    if(!orre_guest_checked(window,pointer,length,&address) || (length==4 && (address&3)))rejected();
    return static_cast<unsigned char*>(pointer);
}
void word(unsigned char *pointer,uint32_t value) {if(pointer)orre_write_be32(pointer,value);}
void byte(unsigned char *pointer,int value) {if(pointer)*pointer=static_cast<unsigned char>(value!=0);}
void *pointer(uint32_t address) {auto *p=orre_guest_pointer(window,address,0);if(!p)rejected();return p;}
OrreNativeFunction resolve(uint32_t address) {
    if(!address)return nullptr;
    if(dispatch.window!=window||dispatch.generation!=generation||address<0x80003100||address>=0x81800000||(address&3))rejected();
    const auto f=orre_dispatch_lookup_callback(&dispatch,address);
    if(!f)rejected();
    return f;
}
void *invoke(void *p){auto f=*static_cast<OrreNativeFunction*>(p);f();return p;}
void notified(void *,int32_t result,uint32_t) {
    state();if(result||notifying)rejected();if(!callback)return;
    OrreNativeFunction f=resolve(callback);notifying=true;
    if(window->stack_in_use)f();else {
        char error[256];void *returned=nullptr;
        if(!orre_guest_stack_call(window,invoke,&f,&returned,error,sizeof(error))||returned!=&f)rejected();
    }
    notifying=false;
}
}
extern "C" int orre_xd_fifo_sdk_bind(OrreXdFifo *s) {
    if(current || !orre_xd_fifo_window(s) || orre_xd_fifo_fault(s) || !orre_xd_fifo_retain(s))return 0;
    current=s;window=orre_xd_fifo_window(s);generation=window->generation;return 1;
}
extern "C" int orre_xd_fifo_sdk_unbind(void) {
    if(!current || notifying || orre_xd_fifo_window(current)!=window || !window || generation!=window->generation)return 0;
    if(ownsBreakpoint&&!orre_xd_fifo_cancel_breakpoint(current))return 0;
    if(!orre_xd_fifo_release(current))return 0;
    if(ownsDispatch)orre_dispatch_release_current(&dispatch);
    ownsDispatch=false;
    dispatch={};callback=0;ownsBreakpoint=false;initObject=nullptr;
    current=nullptr;window=nullptr;generation=0;return 1;
}
extern "C" int orre_xd_fifo_sdk_dispatch(const OrreDispatchState *d) {
    if(!current||notifying||callback||ownsDispatch||!d||!window||orre_xd_fifo_window(current)!=window||d->window!=window||d->generation!=generation)return 0;
    OrreDispatchState next{};if(!orre_dispatch_bind(&next,window,d->functions,d->count,d->extra))return 0;
    dispatch=next;return 1;
}
extern "C" int orre_xd_fifo_sdk_init_object(void *object) {
    if(!current||!object||initObject||notifying||orre_xd_fifo_window(current)!=window||
       window->generation!=generation||orre_xd_fifo_fault(current))return 0;
    uint32_t address=0;
    if(!orre_guest_checked(window,object,128,&address)||(address&3)||
       address<ORRE_MEM1_BASE||uint64_t(address)+128>uint64_t(ORRE_MEM1_BASE)+ORRE_MAIN_SIZE)return 0;
    initObject=object;
    return 1;
}
extern "C" int orre_xd_fifo_sdk_bind_game(OrreXdFifo *s,void *object,
                                        const OrreFunctionEntry *functions,size_t count,
                                        const OrreExtraState *extra) {
    if(!count||!orre_xd_fifo_sdk_bind(s))return 0;
    if(!orre_xd_fifo_sdk_init_object(object)||
       !orre_dispatch_bind(&dispatch,window,functions,count,extra)||
       !orre_dispatch_claim_current(&dispatch)) {
        orre_xd_fifo_sdk_unbind();
        return 0;
    }
    ownsDispatch=true;
    return 1;
}
extern "C" OrreDispatchState *orre_xd_fifo_sdk_game_dispatch(void) {
    return ownsDispatch && current && orre_xd_fifo_window(current)==window ? &dispatch : nullptr;
}
extern "C" void *orre_xd_GXInit(void *base,uint32_t size) {
    auto *s=state();
    if(!initObject||notifying||!orre_xd_fifo_reinitialize(s,initObject,base,size)||!GXInit(base,size)||
       !orre_xd_fifo_gpu(s,initObject)||!orre_xd_fifo_cpu(s,initObject))rejected();
    callback=0;ownsBreakpoint=false;
    return initObject;
}
extern "C" void orre_xd_GXAbortFrame(void) {
    auto *s=state();
    const bool hasGp=bound(1)!=nullptr;
    if(!orre_xd_fifo_discard_gp(s)||(!hasGp&&!orre_xd_fifo_cancel_breakpoint(s)))rejected();
    ownsBreakpoint=false;
    if(hasGp)orre_sms_gx_restore_revision_state();
}
extern "C" uint32_t colo_xd_layer_fifo_size(int32_t layer, int32_t pass, uint32_t size) {
    // 戦闘の不透明なメインレイヤーだけ、固定版の2.5倍の容量を使う。
    if (layer != 2 || pass != 0 || size < 0x80000) return size;
    const uint64_t capacity = static_cast<uint64_t>(size / 2) * 5;
    if (capacity > UINT32_MAX) rejected();
    return static_cast<uint32_t>(capacity);
}
extern "C" void colo_xd_frame_wait_abort(uint32_t xfb, int32_t phase, int32_t waited) {
    OrreXdFifoInfo fifo{};
    uint32_t gpAddress = 0;
    if (current && window && window->generation == generation && !orre_xd_fifo_fault(current)) {
        void *gp = orre_xd_fifo_bound(current, 1);
        if (gp && orre_guest_logical(window, gp, &gpAddress))
            orre_xd_fifo_info(current, gp, &fifo);
    }
    colo_log("gfx: %d回の再走査でフレームを破棄 (XFB %08x, 段階 %d, GP FIFO %08x, "
             "未読 %u, ブレークポイント %s%s)\n",
             static_cast<int>(waited), static_cast<unsigned>(xfb), static_cast<int>(phase),
             static_cast<unsigned>(gpAddress), static_cast<unsigned>(fifo.count),
             ownsBreakpoint ? "有効" : "無効", fifo.breakpoint ? "・到達" : "");
}
extern "C" void orre_xd_GXInitFifoBase(void *o,void *base,uint32_t size) {if(!orre_xd_fifo_init(state(),o,base,size))rejected();}
extern "C" void orre_xd_GXInitFifoPtrs(void *o,void *read,void *write) {
    auto *fifo=state();
    if(!orre_xd_fifo_pointers(fifo,o,read,write))rejected_fifo(fifo,"GXInitFifoPtrs");
}
extern "C" void orre_xd_before_layer_fifo_free(void *buffer) {
    auto *fifo=state();
    if (!orre_xd_fifo_release_layer_ring(fifo,buffer)) rejected_fifo(fifo,"GSgfxLayer FIFO解放");
}
extern "C" void orre_xd_GXInitFifoLimits(void *o,uint32_t hi,uint32_t lo) {if(!orre_xd_fifo_limits(state(),o,hi,lo))rejected();}
extern "C" void orre_xd_GXSetCPUFifo(void *o) {
    auto *fifo=state();
    if(!orre_xd_fifo_cpu(fifo,o))rejected_fifo(fifo,"GXSetCPUFifo");
}
extern "C" void orre_xd_GXSetGPFifo(void *o) {
    auto *fifo=state();
    // 実機のGPは接続すると原作が確定したコマンドを読み始める。
    if(!(ownsDispatch ? orre_xd_fifo_submit(fifo,o) : orre_xd_fifo_gpu(fifo,o)))
        rejected_fifo(fifo,"GXSetGPFifo");
}
extern "C" void *orre_xd_GXGetCPUFifo(void) {return bound(0);}
extern "C" void *orre_xd_GXGetGPFifo(void) {return bound(1);}
extern "C" void orre_xd_GXGetFifoPtrs(void *o,void *read,void *write) {
    auto v=info(o);auto *r=output(read,4),*w=output(write,4);word(r,v.read);word(w,v.write);
}
extern "C" void *orre_xd_GXGetFifoBase(void *o) {return pointer(info(o).base);}
extern "C" uint32_t orre_xd_GXGetFifoSize(void *o) {return info(o,"GXGetFifoSize").size;}
extern "C" void orre_xd_GXGetFifoLimits(void *o,void *high,void *low) {
    auto v=info(o);auto *h=output(high,4),*l=output(low,4);word(h,v.high);word(l,v.low);
}
extern "C" void orre_xd_GXGetGPStatus(void *high,void *low,void *readIdle,void *commandIdle,void *breakpoint) {
    const uint16_t status=cpStatus();
    auto *h=output(high,1),*l=output(low,1),*r=output(readIdle,1),*c=output(commandIdle,1),*b=output(breakpoint,1);
    byte(h,status&1);byte(l,status&2);byte(r,status&4);byte(c,status&8);byte(b,status&16);
}
extern "C" uint16_t orre_xd_mmio_read16(uint32_t address) {
    if(address!=0xcc000000u)rejected();
    return cpStatus();
}
extern "C" uint32_t orre_xd_mmio_read32(uint32_t address) {
    if(address!=0xcc003014u)rejected();
    return orre_xd_fifo_pi_write(state());
}
extern "C" void orre_xd_wgpipe_i8(uint8_t value) {state();GXPC_Write8(value);}
extern "C" void orre_xd_wgpipe_i16(uint16_t value) {state();GXPC_Write16(value);}
extern "C" void orre_xd_wgpipe_i32(uint32_t value) {state();GXPC_Write32(value);}
extern "C" void orre_xd_GXGetFifoStatus(void *o,void *high,void *low,void *count,void *cpu,void *gpu,void *wrap) {
    auto v=info(o);
    // 7引数のABIでも、全出力を先に確認してから書く。u8の隣接メモリーへu32を上書きしない。
    auto *h=output(high,1),*l=output(low,1),*n=output(count,4),*c=output(cpu,1),*g=output(gpu,1),*w=output(wrap,1);
    byte(h,v.count>v.high);byte(l,v.count<v.low);word(n,v.count);byte(c,v.cpu);byte(g,v.gpu);byte(w,v.wrapped);
}
extern "C" void orre_xd_GXSaveCPUFifo(void *o){if(!orre_xd_fifo_save(state(),o,0))rejected();}
extern "C" void orre_xd_GXSaveGPFifo(void *o){if(!orre_xd_fifo_save(state(),o,1))rejected();}
extern "C" void *orre_xd_GXSetBreakPtCallback(void *value) {
    state();uint32_t address=0;
    if(value&&(!orre_guest_logical(window,value,&address)||!resolve(address)))rejected();
    uint32_t previous=callback;callback=address;return reinterpret_cast<void*>(uintptr_t(previous));
}
extern "C" void orre_xd_GXEnableBreakPt(void *value) {
    auto *s=state();if(!value||!orre_xd_fifo_breakpoint(s,value,notified,nullptr,0))rejected();ownsBreakpoint=true;
}
extern "C" void orre_xd_GXDisableBreakPt(void) {
    if(!orre_xd_fifo_cancel_breakpoint(state()))rejected();
    ownsBreakpoint=false;
}
extern "C" void orre_xd_GXFlush(void) {
    if(!orre_xd_fifo_flush(state()))rejected();
    if(!orre_sms_fifo_recording())orre_sms_GXFlush();
}

#include "xd_fifo_sdk.h"
#include "renderer_namespace.h"
#include <dolphin/gx.h>
#include "sms_gx/gx_pc.h"
extern "C" {
#include "guest_stack.h"
void orre_sms_GXFlush(void);
int orre_sms_fifo_recording(void);
int orre_sms_display_list_recording(void);
void orre_sms_gx_restore_revision_state(void);
void colo_log(const char *format, ...);
}
#include <cstdio>
#include <cstdlib>
#include <dlfcn.h>
namespace {
OrreXdFifo *current;
OrreGuestWindow *window;
uint64_t generation;
OrreDispatchState dispatch{};
uint32_t callback;
void *initObject;
bool notifying=false,ownsBreakpoint=false;
bool ownsDispatch=false;
struct Site {
    const char *operation;
    const void *caller;
    const void *object;
};
#define GX_SITE(object) Site{__func__, __builtin_extract_return_addr(__builtin_return_address(0)), object}

uint32_t guestAddress(const void *p, size_t length=0) {
    uint32_t address = 0;
    if (!p || !current || !window || orre_xd_fifo_window(current) != window ||
        !orre_guest_checked(window, p, length, &address) || address < ORRE_MEM1_BASE ||
        uint64_t(address) + length > uint64_t(ORRE_MEM1_BASE) + ORRE_MAIN_SIZE) return 0;
    return address;
}

void report(const Site& site, const char *message, const char *result, const char *arguments="") {
    unsigned number = orre_xd_reserve_fault_log();
    if (!number) {
        if (!orre_xd_diagnostics_enabled()) orre_xd_startup_diagnostic(message);
        return;
    }

    Dl_info location{};
    uintptr_t offset = 0;
    if (site.caller && dladdr(site.caller, &location) && location.dli_fbase)
        offset = uintptr_t(site.caller) - uintptr_t(location.dli_fbase);
    char descriptor[250] = "記述子なし、または読取不可";
    const uint32_t address = guestAddress(site.object, 34);
    if (address && !(address & 3)) {
        const auto *p = static_cast<const unsigned char *>(orre_guest_pointer(window, address, 34));
        std::snprintf(descriptor, sizeof descriptor,
            "obj=%08x base=%08x top=%08x size=%u hi=%u lo=%u rd=%08x wr=%08x count=%u cpu=%u gp=%u",
            address, orre_read_be32(p), orre_read_be32(p+4), orre_read_be32(p+8),
            orre_read_be32(p+12), orre_read_be32(p+16), orre_read_be32(p+20), orre_read_be32(p+24),
            orre_read_be32(p+28), unsigned(p[32]), unsigned(p[33]));
    }
    char line[768];
    std::snprintf(line, sizeof line, "GX診断 %u/10｜%s｜呼出し元 %.95s (+0x%llx)｜%s｜%s｜%s%s",
        number, site.operation, location.dli_sname ? location.dli_sname : "アプリ",
        static_cast<unsigned long long>(offset), result, message, descriptor, arguments);
    orre_xd_startup_diagnostic(line);
}

[[noreturn]] void rejected(const Site& site, const char *message, const char *arguments="") {
    report(site, message, "継続不可", arguments);
    std::fprintf(stderr, "FIFO SDK境界: %s: %s\n", site.operation, message);
    std::abort();
}

[[noreturn]] void rejected_fifo(const Site& site, OrreXdFifo *fifo, const char *arguments="") {
    const char *error = orre_xd_fifo_error(fifo);
    rejected(site, error && *error ? error : "FIFOの所有権または実行状態が不正です", arguments);
}
OrreXdFifo *state(const Site& site) {
    if(!current || !window || window->generation!=generation || orre_xd_fifo_window(current)!=window)
        rejected(site,"GPU FIFOを借用できません。描画メモリーの寿命とゲームの実行権を確認してください。");
    if(orre_xd_fifo_fault(current))rejected_fifo(site,current);
    return current;
}
OrreXdFifoInfo info(const Site& site, void *object) {
    auto *fifo=state(site);
    OrreXdFifoInfo result{};
    if(!orre_xd_fifo_info(fifo,object,&result))rejected_fifo(site,fifo);
    return result;
}
void *bound(const Site& site,int gpu) {
    auto *s=state(site);
    auto *p=orre_xd_fifo_bound(s,gpu);
    if(orre_xd_fifo_fault(s))rejected_fifo(site,s);
    return p;
}
uint16_t cpStatus(const Site& site) {
    auto *object=bound(site,1);
    if(!object)return 0x0c;
    const auto fifo=info({site.operation,site.caller,object},object);
    return (fifo.count>fifo.high) | ((fifo.count<fifo.low)<<1) |
           ((!fifo.count)<<2) | ((!fifo.count)<<3) | ((fifo.breakpoint!=0)<<4);
}
unsigned char *output(const Site& site,void *pointer,size_t length) {
    if(!pointer)return nullptr;
    uint32_t address=0;
    if(!orre_guest_checked(window,pointer,length,&address) || (length==4 && (address&3)))
        rejected(site,"結果の書込先が範囲外または非整列です");
    return static_cast<unsigned char*>(pointer);
}
void word(unsigned char *pointer,uint32_t value) {if(pointer)orre_write_be32(pointer,value);}
void byte(unsigned char *pointer,int value) {if(pointer)*pointer=static_cast<unsigned char>(value!=0);}
void *pointer(const Site& site, uint32_t address) {
    auto *p=orre_guest_pointer(window,address,0);
    if(!p)rejected(site,"FIFOのベースアドレスを変換できません");
    return p;
}
OrreNativeFunction resolve(const Site& site, uint32_t address) {
    if(!address)return nullptr;
    if(dispatch.window!=window||dispatch.generation!=generation||address<0x80003100||address>=0x81800000||(address&3))rejected(site,"コールバックのアドレスまたは関数表が不正です");
    const auto f=orre_dispatch_lookup_callback(&dispatch,address);
    if(!f)rejected(site,"コールバックが関数表にありません");
    return f;
}
void *invoke(void *p){auto f=*static_cast<OrreNativeFunction*>(p);f();return p;}
void notified(void *,int32_t result,uint32_t) {
    const Site site=GX_SITE(nullptr);
    state(site);
    if(result||notifying)rejected(site,"FIFO完了通知の状態が不正です");
    if(!callback)return;
    OrreNativeFunction f=resolve(site,callback);notifying=true;
    if(window->stack_in_use)f();else {
        char error[256];void *returned=nullptr;
        if(!orre_guest_stack_call(window,invoke,&f,&returned,error,sizeof(error))||returned!=&f)rejected(site,"コールバック用のゲストスタックを確立できません");
    }
    notifying=false;
}
}
extern "C" void orre_xd_report_renderer_fatal(const char *message, const void *caller) {
    // Metalのワーカーから呼ばれる場合があるため、GCの記述子には触れない。
    report({"GX描画部", caller, nullptr}, message, "継続不可");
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
    const Site site=GX_SITE(initObject);
    auto *s=state(site);
    if(!initObject||notifying||!orre_xd_fifo_reinitialize(s,initObject,base,size)||!GXInit(base,size)||
       !orre_xd_fifo_gpu(s,initObject)||!orre_xd_fifo_cpu(s,initObject))rejected_fifo(site,s);
    callback=0;ownsBreakpoint=false;
    return initObject;
}
extern "C" void orre_xd_GXAbortFrame(void) {
    const Site entry=GX_SITE(nullptr);
    auto *s=state(entry);
    const auto *gp=bound(entry,1);
    const Site site{entry.operation,entry.caller,gp};
    const bool hasGp=gp!=nullptr;
    if(!orre_xd_fifo_discard_gp(s)||(!hasGp&&!orre_xd_fifo_cancel_breakpoint(s)))rejected_fifo(site,s);
    ownsBreakpoint=false;
    if(hasGp)orre_sms_gx_restore_revision_state();
}
extern "C" uint32_t colo_xd_layer_fifo_size(int32_t layer, int32_t pass, uint32_t size) {
    // 戦闘の不透明なメインレイヤーだけ、固定版の2.5倍の容量を使う。
    if (layer != 2 || pass != 0 || size < 0x80000) return size;
    const uint64_t capacity = static_cast<uint64_t>(size / 2) * 5;
    if (capacity > UINT32_MAX) rejected(GX_SITE(nullptr),"レイヤーFIFOの容量が上限を超えました");
    return static_cast<uint32_t>(capacity);
}
extern "C" void colo_xd_frame_wait_abort(uint32_t xfb, int32_t phase, int32_t waited) {
    OrreXdFifoInfo fifo{};
    uint32_t gpAddress = 0;
    void *gp = nullptr;
    if (current && window && window->generation == generation && !orre_xd_fifo_fault(current)) {
        gp = orre_xd_fifo_bound(current, 1);
        if (gp && orre_guest_logical(window, gp, &gpAddress))
            orre_xd_fifo_info(current, gp, &fifo);
    }
    colo_log("gfx: %d回の再走査でフレームを破棄 (XFB %08x, 段階 %d, GP FIFO %08x, "
             "未読 %u, ブレークポイント %s%s)\n",
             static_cast<int>(waited), static_cast<unsigned>(xfb), static_cast<int>(phase),
             static_cast<unsigned>(gpAddress), static_cast<unsigned>(fifo.count),
             ownsBreakpoint ? "有効" : "無効", fifo.breakpoint ? "・到達" : "");
    if (orre_xd_diagnostics_enabled()) {
        char reason[128];
        std::snprintf(reason, sizeof reason, "描画完了待ち %d再走査 xfb=%08x 段階=%d", waited, xfb, phase);
        report(GX_SITE(gp), reason, "通常のGXAbortFrameでフレームを破棄");
    }
}
extern "C" void orre_xd_GXInitFifoBase(void *o,void *base,uint32_t size) {
    const Site site=GX_SITE(o);
    auto *fifo=state(site);
    if(!orre_xd_fifo_init(fifo,o,base,size))rejected_fifo(site,fifo);
}
extern "C" void orre_xd_GXInitFifoPtrs(void *o,void *read,void *write) {
    const Site site=GX_SITE(o);
    auto *fifo=state(site);
    OrreXdFifoInfo before{};
    const bool recoverable = orre_xd_diagnostics_enabled() && read && read==write &&
        orre_xd_fifo_info(fifo,o,&before) && !before.count && !before.cpu && !before.gpu;
    if(orre_xd_fifo_pointers(fifo,o,read,write))return;
    char args[96];
    std::snprintf(args,sizeof args," 要求rd=%08x wr=%08x (0は変換不可またはNULL)",guestAddress(read),guestAddress(write));
    if(recoverable && !orre_xd_fifo_fault(fifo)) {
        report(site,orre_xd_fifo_error(fifo),"接続されていない空のFIFOを保持",args);
        return;
    }
    rejected_fifo(site,fifo,args);
}
extern "C" void orre_xd_before_layer_fifo_free(void *buffer) {
    const Site site=GX_SITE(nullptr);
    auto *fifo=state(site);
    if (!orre_xd_fifo_release_layer_ring(fifo,buffer)) rejected_fifo(site,fifo);
}
extern "C" void orre_xd_GXInitFifoLimits(void *o,uint32_t hi,uint32_t lo) {
    const Site site=GX_SITE(o);
    auto *fifo=state(site);
    OrreXdFifoInfo before{};
    const bool hasLimits=orre_xd_diagnostics_enabled() && orre_xd_fifo_info(fifo,o,&before);
    if(orre_xd_fifo_limits(fifo,o,hi,lo))return;
    char args[64];
    std::snprintf(args,sizeof args," 要求hi=%u lo=%u",hi,lo);
    if(hasLimits && !orre_xd_fifo_fault(fifo)) {
        report(site,orre_xd_fifo_error(fifo),"既存のwatermarkを保持",args);
        return;
    }
    rejected_fifo(site,fifo,args);
}
extern "C" void orre_xd_GXSetCPUFifo(void *o) {
    const Site site=GX_SITE(o);
    auto *fifo=state(site);
    if(!orre_xd_fifo_cpu(fifo,o))rejected_fifo(site,fifo);
}
extern "C" void orre_xd_GXSetGPFifo(void *o) {
    const Site site=GX_SITE(o);
    auto *fifo=state(site);
    // 実機のGPは接続すると原作が確定したコマンドを読み始める。
    if(!(ownsDispatch ? orre_xd_fifo_submit(fifo,o) : orre_xd_fifo_gpu(fifo,o)))
        rejected_fifo(site,fifo);
}
extern "C" void orre_xd_GXSubmitFrameFifo(void *object, uint32_t restore) {
    const Site site = GX_SITE(object);
    auto *fifo = state(site);
    // GSgfxGPUProcessBlock has finished its guest descriptor updates. The GX completion
    // callback may submit its next block with interrupts masked by the host dispatcher.
    if (!ownsDispatch || !orre_xd_fifo_submit_frame(fifo, object, restore != 0 || notifying))
        rejected_fifo(site, fifo);
    OSRestoreInterrupts(restore != 0);
}
extern "C" void *orre_xd_GXGetCPUFifo(void) {return bound(GX_SITE(nullptr),0);}
extern "C" void *orre_xd_GXGetGPFifo(void) {return bound(GX_SITE(nullptr),1);}
extern "C" void orre_xd_GXGetFifoPtrs(void *o,void *read,void *write) {
    const Site site=GX_SITE(o);
    const auto v=info(site,o);auto *r=output(site,read,4),*w=output(site,write,4);word(r,v.read);word(w,v.write);
}
extern "C" void *orre_xd_GXGetFifoBase(void *o) {
    const Site site=GX_SITE(o);return pointer(site,info(site,o).base);
}
extern "C" uint32_t orre_xd_GXGetFifoSize(void *o) {return info(GX_SITE(o),o).size;}
extern "C" void orre_xd_GXGetFifoLimits(void *o,void *high,void *low) {
    const Site site=GX_SITE(o);
    const auto v=info(site,o);auto *h=output(site,high,4),*l=output(site,low,4);word(h,v.high);word(l,v.low);
}
extern "C" void orre_xd_GXGetGPStatus(void *high,void *low,void *readIdle,void *commandIdle,void *breakpoint) {
    const Site site=GX_SITE(nullptr);
    const uint16_t status=cpStatus(site);
    auto *h=output(site,high,1),*l=output(site,low,1),*r=output(site,readIdle,1),*c=output(site,commandIdle,1),*b=output(site,breakpoint,1);
    byte(h,status&1);byte(l,status&2);byte(r,status&4);byte(c,status&8);byte(b,status&16);
}
extern "C" uint16_t orre_xd_mmio_read16(uint32_t address) {
    const Site site=GX_SITE(nullptr);
    if(address!=0xcc000000u)rejected(site,"16ビットMMIO読取先が不正です");
    return cpStatus(site);
}
extern "C" uint32_t orre_xd_mmio_read32(uint32_t address) {
    const Site site=GX_SITE(nullptr);
    if(address!=0xcc003014u)rejected(site,"32ビットMMIO読取先が不正です");
    return orre_xd_fifo_pi_write(state(site));
}
extern "C" void orre_xd_wgpipe_i8(uint8_t value) {state(GX_SITE(nullptr));GXPC_Write8(value);}
extern "C" void orre_xd_wgpipe_i16(uint16_t value) {state(GX_SITE(nullptr));GXPC_Write16(value);}
extern "C" void orre_xd_wgpipe_i32(uint32_t value) {state(GX_SITE(nullptr));GXPC_Write32(value);}
extern "C" void orre_xd_GXGetFifoStatus(void *o,void *high,void *low,void *count,void *cpu,void *gpu,void *wrap) {
    const Site site=GX_SITE(o);
    const auto v=info(site,o);
    // 7引数のABIでも、全出力を先に確認してから書く。u8の隣接メモリーへu32を上書きしない。
    auto *h=output(site,high,1),*l=output(site,low,1),*n=output(site,count,4),*c=output(site,cpu,1),*g=output(site,gpu,1),*w=output(site,wrap,1);
    byte(h,v.count>v.high);byte(l,v.count<v.low);word(n,v.count);byte(c,v.cpu);byte(g,v.gpu);byte(w,v.wrapped);
}
extern "C" void orre_xd_GXSaveCPUFifo(void *o) {
    const Site site=GX_SITE(o);
    auto *fifo=state(site);if(!orre_xd_fifo_save(fifo,o,0))rejected_fifo(site,fifo);
}
extern "C" void orre_xd_GXSaveGPFifo(void *o) {
    const Site site=GX_SITE(o);
    auto *fifo=state(site);if(!orre_xd_fifo_save(fifo,o,1))rejected_fifo(site,fifo);
}
extern "C" void *orre_xd_GXSetBreakPtCallback(void *value) {
    const Site site=GX_SITE(nullptr);
    state(site);uint32_t address=0;
    if(value&&(!orre_guest_logical(window,value,&address)||!resolve(site,address)))
        rejected(site,"コールバックを解決できません");
    uint32_t previous=callback;callback=address;return reinterpret_cast<void*>(uintptr_t(previous));
}
extern "C" void orre_xd_GXEnableBreakPt(void *value) {
    const Site site=GX_SITE(nullptr);
    auto *s=state(site);if(!value||!orre_xd_fifo_breakpoint(s,value,notified,nullptr,0))rejected_fifo(site,s);ownsBreakpoint=true;
}
extern "C" void orre_xd_GXDisableBreakPt(void) {
    const Site site=GX_SITE(nullptr);
    auto *s=state(site);
    if(!orre_xd_fifo_cancel_breakpoint(s))rejected_fifo(site,s);
    ownsBreakpoint=false;
}
extern "C" void orre_xd_GXFlush(void) {
    const Site site=GX_SITE(nullptr);
    auto *s=state(site);
    if(orre_sms_display_list_recording()) {
        orre_sms_GXFlush();
        return;
    }
    if(!orre_xd_fifo_flush(s))rejected_fifo(site,s);
    if(!orre_sms_fifo_recording())orre_sms_GXFlush();
}

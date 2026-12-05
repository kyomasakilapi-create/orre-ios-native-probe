#include "video.h"
#include "os_context.h"
#include "os_threads.h"
#include <stdatomic.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#if defined(__APPLE__) && defined(__aarch64__)
#include <pthread.h>
#endif
#if (defined(__APPLE__) && defined(__aarch64__)) || \
    (defined(ORRE_WINDOWS_RUNTIME) && defined(_WIN32) && (defined(__x86_64__) || defined(_M_X64)))
#define ORRE_VI_THREAD_WAIT 1
#endif
typedef struct {
    uint32_t tvmode,fb;
    uint16_t width,height,efb_height,y_origin;
    int black,configured;
} VideoConfig;
struct OrreVideo {
    OrreRuntime *runtime;
    OrreDispatchState *dispatch;
    uint32_t queue,interrupt_context,pre,post,count,field;
    uint64_t next;
    VideoConfig requested,committed,active;
    atomic_uint waiters;
    OrreVideoPresent present;
    void *present_context;
    int initialized,flush,dtv,next_half,half_callback;
};
static OrreVideo *current;
static int valid(OrreVideo *v) {
    return v && orre_runtime_active(v->runtime) && v->dispatch && v->dispatch->window==v->runtime->window &&
        v->dispatch->generation==v->runtime->generation;
}
static OrreVideo *required(void) { if(!valid(current)) abort(); return current; }
static unsigned char *memory(OrreVideo *v,uint32_t address,size_t size) {
    unsigned char *p=orre_guest_pointer(v->runtime->window,address,size); if(!p) abort(); return p;
}
static uint16_t read16(const unsigned char *p) { return (uint16_t)((unsigned)p[0]<<8|p[1]); }
static uint32_t logical(OrreVideo *v,const void *pointer) {
    uint32_t address; if(!orre_guest_logical(v->runtime->window,pointer,&address)) abort(); return address;
}
static uint64_t period(const VideoConfig *c) { return c->tvmode>>2==1 ? 810000 : 675675; }

int32_t colo_fps(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (runtime && runtime->xd_frame.fps) return runtime->xd_frame.fps;
    const char *setting = getenv("COLO_FPS");
    int fps = 60;
    if (setting && !strcmp(setting, "30")) fps = 30;
    if (setting && !strcmp(setting, "120")) fps = 120;
    if (runtime) runtime->xd_frame.fps = fps;
    return fps;
}

int32_t colo_vi_is_half_tick(void) {
    return valid(current) && current->half_callback;
}
static uint32_t stride(const VideoConfig *c) { return ((uint32_t)c->width+15)/16*32; }
static void validate_buffer(OrreVideo *v,const VideoConfig *c) {
    if(!c->fb) return;
    if(c->fb&31) abort();
    size_t size=c->configured ? (size_t)stride(c)*c->height : 1;
    (void)memory(v,c->fb,size);
}
static uint64_t deadline(void *context) {
    OrreVideo *v=context; return v->initialized ? v->next : UINT64_MAX;
}
static void invoke(OrreVideo *v,uint32_t address) {
    if(!address) return;
    void *previous=OSGetCurrentContext(); uint32_t saved=logical(v,previous);
    if(!previous || (saved<v->interrupt_context+ORRE_CONTEXT_SIZE && v->interrupt_context<saved+ORRE_CONTEXT_SIZE)) abort();
    void *temporary=memory(v,v->interrupt_context,ORRE_CONTEXT_SIZE); memset(temporary,0,ORRE_CONTEXT_SIZE);
    OSSetCurrentContext(temporary); v->runtime->interrupts=0;
    OrreNativeFunction fn=orre_dispatch_lookup(v->dispatch,address); if(!fn) abort();
    ((void (*)(uint32_t))fn)(v->count);
    v->runtime->interrupts=0; OSClearContext(temporary); orre_context_switch(v->runtime,saved);
}
static size_t dispatch(void *context,uint64_t now) {
    OrreVideo *v=context;
    if(!v->initialized || now<v->next) return 0;
    uint64_t old_period=period(&v->active),steps=(now-v->next)/old_period;
    v->next+=steps*old_period;
    if (colo_fps()==120) {
        v->half_callback=v->next_half;
        v->next_half=!v->half_callback;
        v->next+=v->half_callback ? (old_period+1)/2 : old_period/2;
    } else {
        v->next+=old_period;
    }
    v->field^=(uint32_t)((steps + !v->half_callback)&1);
    if (!v->half_callback) ++v->count;
    invoke(v,v->pre);
    if(v->flush) {
        v->active=v->committed; v->flush=0;
        if(period(&v->active)!=old_period) { v->next=now+period(&v->active); v->next_half=0; v->field=1; }
    }
    if(v->present && v->active.configured) {
        VideoConfig *c=&v->active;
        OrreVideoFrame frame={NULL,0,c->width,c->height,stride(c),v->count,c->black || !c->fb,c->fb};
        if(!frame.black) { frame.size=(size_t)frame.stride*frame.height; frame.yuyv=memory(v,c->fb,frame.size); }
        int measured = orre_runtime_work_begin(v->runtime, ORRE_WORK_VIDEO_PRESENT);
        v->present(v->present_context,&frame); v->runtime->interrupts=0;
        orre_runtime_work_end(v->runtime, ORRE_WORK_VIDEO_PRESENT, measured);
    }
    invoke(v,v->post);
    if (!v->half_callback) {
        if (v->runtime->serial_retrace)
            v->runtime->serial_retrace(v->runtime->serial.context, now, period(&v->active), v->active.tvmode >> 2);
        else if (v->runtime->pad_sample)
            v->runtime->pad_sample(v->runtime->pad_context);
        v->runtime->interrupts=0;
    }
#if defined(ORRE_VI_THREAD_WAIT)
    if(!v->half_callback && atomic_load(&v->waiters)) OSWakeupThread(memory(v,v->queue,8));
#else
    if(atomic_load(&v->waiters)) abort();
#endif
    v->half_callback=0;
    return 1;
}
OrreVideo *orre_video_bind(OrreRuntime *runtime,OrreDispatchState *table,void *queue,void *interrupt_context,
                            int dtv,OrreVideoPresent present,void *context,char *error,size_t capacity) {
    uint32_t q,irq;
    if(valid(current) || !orre_runtime_active(runtime) || !table || table->window!=runtime->window ||
       table->generation!=runtime->generation || !queue || !interrupt_context || (dtv!=0 && dtv!=1) ||
       !orre_guest_checked(runtime->window,queue,8,&q) ||
       !orre_guest_checked(runtime->window,interrupt_context,ORRE_CONTEXT_SIZE,&irq) || (q<irq+ORRE_CONTEXT_SIZE && irq<q+8)) goto invalid;
    OrreVideo *v=calloc(1,sizeof(*v)); if(!v) goto invalid;
    v->runtime=runtime; v->dispatch=table; v->queue=q; v->interrupt_context=irq; v->dtv=dtv;
    v->present=present; v->present_context=context; atomic_init(&v->waiters,0);
    v->field=1;
    v->requested.black=v->committed.black=v->active.black=1;
    OrreRuntimeSource source={v,deadline,dispatch};
    if(!orre_runtime_add_source(runtime,&source)) { free(v); goto invalid; }
    memset(memory(v,q,8),0,8); current=v; return v;
invalid:
    if(error && capacity) snprintf(error,capacity,"画面更新基盤の初期化条件または資源確保が不正です。");
    return NULL;
}
int orre_video_shutdown(OrreVideo *v) {
    if(!valid(v) || v!=current || v->runtime->polling || atomic_load(&v->waiters) || !orre_runtime_remove_source(v->runtime,v)) return 0;
    memset(memory(v,v->queue,8),0,8); current=NULL; free(v); return 1;
}
void VIInit(void) {
    OrreVideo *v=required(); if(v->initialized) return;
    v->initialized=1; v->next=orre_runtime_ticks(v->runtime)+period(&v->active);
}
void VIConfigure(const void *pointer) {
    OrreVideo *v=required(); uint32_t address;
    const unsigned char *p=orre_guest_checked(v->runtime->window,pointer,0x3c,&address); if(!p || !pointer) abort();
    VideoConfig c=v->requested; c.tvmode=orre_read_be32(p); c.width=read16(p+4); c.efb_height=read16(p+6);
    c.height=read16(p+8); c.y_origin=read16(p+0xc); uint32_t format=c.tvmode>>2,scan=c.tvmode&3;
    if((format!=0 && format!=1 && format!=2 && format!=5) || scan>2 || c.width<2 || c.width>1024 || (c.width&1) ||
       !c.height || c.height>1024 || !c.efb_height || c.efb_height>1024 || !read16(p+0xe) ||
       read16(p+0xe)>1024 || !read16(p+0x10) || read16(p+0x10)>1200 || orre_read_be32(p+0x14)>1 || p[0x18]>1 || p[0x19]>1) abort();
    c.configured=1; validate_buffer(v,&c); v->requested=c;
}
void VISetNextFrameBuffer(void *buffer) {
    OrreVideo *v=required(); VideoConfig c=v->requested; c.fb=logical(v,buffer); validate_buffer(v,&c); v->requested=c;
}
void *VIGetNextFrameBuffer(void) { OrreVideo *v=required(); return v->committed.fb ? memory(v,v->committed.fb,1) : NULL; }
void *VIGetCurrentFrameBuffer(void) { OrreVideo *v=required(); return v->active.fb ? memory(v,v->active.fb,1) : NULL; }
void VISetBlack(int32_t black) { required()->requested.black=!!black; }
void VIFlush(void) { OrreVideo *v=required(); validate_buffer(v,&v->requested); v->committed=v->requested; v->flush=1; }
uint32_t VIGetRetraceCount(void) { return required()->count; }
uint32_t VIGetNextField(void) { OrreVideo *v=required(); return ((v->active.tvmode&3)==0 ? v->field^1u : 0u)^(v->active.y_origin&1u); }
uint32_t VIGetTvFormat(void) { return required()->active.tvmode>>2; }
uint32_t VIGetDTVStatus(void) { return (uint32_t)required()->dtv; }
uint32_t VIGetScanMode(void) { return required()->active.tvmode&3; }
static void *callback(uint32_t *slot,void *pointer) {
    OrreVideo *v=required(); uint32_t address=logical(v,pointer),old=*slot;
    if(address && !orre_dispatch_lookup(v->dispatch,address)) abort();
    *slot=address; return old ? (unsigned char *)v->runtime->window->reservation+old : NULL;
}
void *VISetPreRetraceCallback(void *pointer) { return callback(&required()->pre,pointer); }
void *VISetPostRetraceCallback(void *pointer) { return callback(&required()->post,pointer); }
#if defined(ORRE_VI_THREAD_WAIT)
static void abandon(void *context) { OrreVideo *v=context; atomic_fetch_sub(&v->waiters,1); }
#endif
void VIWaitForRetrace(void) {
#if defined(ORRE_VI_THREAD_WAIT)
    OrreVideo *v=required();
    if(!v->initialized || v->runtime->polling || !OSGetCurrentThread()) abort();
    int32_t saved=OSDisableInterrupts(); uint32_t observed=v->count; atomic_fetch_add(&v->waiters,1);
#if defined(__APPLE__) && defined(__aarch64__)
    pthread_cleanup_push(abandon,v);
    while(v->count==observed) OSSleepThread(memory(v,v->queue,8));
    pthread_cleanup_pop(0);
#else
    while(v->count==observed) orre_threads_sleep_scoped(memory(v,v->queue,8),abandon,v);
#endif
    atomic_fetch_sub(&v->waiters,1); OSRestoreInterrupts(saved);
#else
    abort(); /* SDKスレッド待機を提供するホストが必要。 */
#endif
}

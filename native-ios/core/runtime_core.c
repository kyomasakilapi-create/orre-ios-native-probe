#include "runtime_core.h"
extern void abort(void) __attribute__((noreturn));
static OrreRuntime *current;
int orre_runtime_active(const OrreRuntime *r) {
    return r && r->window && r->clock && r->generation && r->generation==r->window->generation &&
        orre_guest_base==(uint64_t)(uintptr_t)r->window->reservation;
}
OrreRuntime *orre_runtime_current(void) { return orre_runtime_active(current) ? current : NULL; }
static OrreRuntime *required(void) { OrreRuntime *r=orre_runtime_current(); if(!r) abort(); return r; }
int orre_runtime_bind(OrreRuntime *r, OrreGuestWindow *window, const OrreDiscBoot *boot,
                      OrreClockNanoseconds clock, void *context) {
    if (!r || !window || !clock || !boot || orre_runtime_current() || !window->generation ||
        window->runtime_users || !orre_guest_pointer(window,ORRE_MEM1_BASE,ORRE_MEM1_SIZE) ||
        boot->arena_low<ORRE_MEM1_BASE+0x3100 || boot->arena_high>ORRE_MEM1_BASE+ORRE_MEM1_SIZE ||
        boot->arena_low>=boot->arena_high || (boot->arena_low&31) || (boot->arena_high&31)) return 0;
    *r=(OrreRuntime){0}; r->window=window; r->generation=window->generation; r->clock=clock; r->clock_context=context;
    r->start_ns=r->last_ns=clock(context); r->interrupts=1; r->sound_mode=1;
    orre_write_be32(window->mem1+0x30,boot->arena_low); orre_write_be32(window->mem1+0x34,boot->arena_high);
    ++window->runtime_users; current=r; return 1;
}
int orre_runtime_unbind(OrreRuntime *r) {
    if (!orre_runtime_active(r) || r!=current || r->pending || r->polling || r->dependents) return 0;
    --r->window->runtime_users; current=NULL; *r=(OrreRuntime){0}; return 1;
}
int orre_runtime_enqueue(OrreRuntime *r, OrreEventFunction fn, void *context, int32_t result, uint32_t token) {
    if (!orre_runtime_active(r) || !fn || r->pending==ORRE_EVENT_LIMIT) return 0;
    size_t tail=(r->head+r->pending)%ORRE_EVENT_LIMIT;
    r->events[tail]=(OrreRuntimeEvent){fn,context,result,token}; ++r->pending; return 1;
}
size_t orre_runtime_poll(OrreRuntime *r) {
    if (!orre_runtime_active(r) || !r->interrupts || r->polling) return 0;
    r->polling=1; size_t count=0, budget=r->pending;
    while (budget-- && r->pending) {
        OrreRuntimeEvent event=r->events[r->head]; r->head=(r->head+1)%ORRE_EVENT_LIMIT; --r->pending;
        r->interrupts=0; event.function(event.context,event.result,event.token); r->interrupts=1; ++count;
    }
    r->polling=0; return count;
}
size_t orre_runtime_remove_events(OrreRuntime *r,OrreEventFunction fn,void *context) {
    if(!orre_runtime_active(r) || r->polling || !fn) return 0;
    size_t kept=0,removed=0,total=r->pending;
    for(size_t i=0;i<total;++i) {
        OrreRuntimeEvent event=r->events[(r->head+i)%ORRE_EVENT_LIMIT];
        if(event.function==fn && event.context==context) ++removed;
        else { r->events[(r->head+kept)%ORRE_EVENT_LIMIT]=event; ++kept; }
    }
    r->pending=kept; return removed;
}
int orre_runtime_clear_events(OrreRuntime *r) {
    if(!orre_runtime_active(r) || r->polling || r->dependents) return 0;
    r->head=r->pending=0; return 1;
}
void OSInit(void) { required()->initialized=1; }
int64_t OSGetTime(void) {
    OrreRuntime *r=required(); uint64_t now=r->clock(r->clock_context);
    if(now<r->last_ns) now=r->last_ns;
    r->last_ns=now;
    uint64_t ns=now-r->start_ns;
    return (int64_t)(UINT64_C(0x100000)+(ns/1000000000)*40500000+(ns%1000000000)*40500000/1000000000);
}
uint32_t OSGetTick(void) { return (uint32_t)OSGetTime(); }
int32_t OSDisableInterrupts(void) { OrreRuntime *r=required(); int old=r->interrupts; r->interrupts=0; return old; }
int32_t OSEnableInterrupts(void) { return OSRestoreInterrupts(1); }
int32_t OSRestoreInterrupts(int32_t level) {
    OrreRuntime *r=required(); int old=r->interrupts; r->interrupts=!!level;
    if(r->interrupts) orre_runtime_poll(r);
    if(r->interrupts && !r->polling && r->safepoint) r->safepoint(r->safepoint_context);
    return old;
}
static uint32_t arena(size_t offset) { return orre_read_be32(required()->window->mem1+offset); }
void *OSGetArenaLo(void) { OrreRuntime *r=required(); return orre_guest_pointer(r->window,arena(0x30),0); }
void *OSGetArenaHi(void) { OrreRuntime *r=required(); return orre_guest_pointer(r->window,arena(0x34),0); }
void OSSetArenaLo(void *p) {
    OrreRuntime *r=required(); uint32_t a;
    if(!orre_guest_checked(r->window,p,0,&a) || a<ORRE_MEM1_BASE+0x3100 || a>arena(0x34)) abort();
    orre_write_be32(r->window->mem1+0x30,a);
}
void OSSetArenaHi(void *p) {
    OrreRuntime *r=required(); uint32_t a;
    if(!orre_guest_checked(r->window,p,0,&a) || a>ORRE_MEM1_BASE+ORRE_MAIN_SIZE || a<arena(0x30)) abort();
    orre_write_be32(r->window->mem1+0x34,a);
}
static int alignment_ok(uint32_t a) { return a && !(a&(a-1)) && a<=0x1000000; }
void *OSAllocFromArenaLo(uint32_t size,uint32_t align) {
    if(!alignment_ok(align)) return NULL;
    uint64_t start=((uint64_t)arena(0x30)+align-1)&~((uint64_t)align-1);
    uint64_t end=(start+size+align-1)&~((uint64_t)align-1);
    if(end>arena(0x34)) return NULL;
    OrreRuntime *r=required(); orre_write_be32(r->window->mem1+0x30,(uint32_t)end);
    return orre_guest_pointer(r->window,(uint32_t)start,size);
}
void *OSAllocFromArenaHi(uint32_t size,uint32_t align) {
    if(!alignment_ok(align)) return NULL;
    uint32_t hi=arena(0x34); if(size>hi) return NULL;
    uint32_t start=(hi-size)&~(align-1); if(start<arena(0x30)) return NULL;
    OrreRuntime *r=required(); orre_write_be32(r->window->mem1+0x34,start);
    return orre_guest_pointer(r->window,start,size);
}
uint32_t OSGetPhysicalMemSize(void) { required(); return ORRE_MEM1_SIZE; }
uint32_t OSGetConsoleSimulatedMemSize(void) { return OSGetPhysicalMemSize(); }
uint32_t OSGetConsoleType(void) { return orre_read_be32(required()->window->mem1+0x2c); }
uint32_t OSGetLanguage(void) { required(); return 0; } /* 日本/米国の対象機種の既定値。言語パックの選択処理ではない。 */
uint16_t OSGetFontEncode(void) { return required()->window->mem1[3]=='J' ? 1 : 0; }
uint32_t OSGetSoundMode(void) { return (uint32_t)required()->sound_mode; }
void OSSetSoundMode(uint32_t mode) { if(mode>1) abort(); required()->sound_mode=(int)mode; }
uint32_t OSGetProgressiveMode(void) { return (uint32_t)required()->progressive_mode; }
void OSSetProgressiveMode(uint32_t mode) { if(mode>1) abort(); required()->progressive_mode=(int)mode; }

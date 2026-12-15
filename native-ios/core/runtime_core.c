#include "runtime_core.h"
#include <stdlib.h>
static OrreRuntime *current;
int orre_runtime_active(const OrreRuntime *r) {
    return r && r->window && r->clock && r->generation && r->generation==r->window->generation &&
        orre_guest_base==(uint64_t)(uintptr_t)r->window->reservation;
}
OrreRuntime *orre_runtime_current(void) { return orre_runtime_active(current) ? current : NULL; }
void orre_xd_startup_checkpoint(uint32_t step) {
    OrreRuntime *r = orre_runtime_current();
    if (r && r->xd_startup_checkpoint) r->xd_startup_checkpoint(r->xd_startup_context, step);
}
void orre_xd_startup_diagnostic(const char *message) {
    OrreRuntime *r = orre_runtime_current();
    if (r && r->xd_startup_diagnostic) r->xd_startup_diagnostic(r->xd_startup_context, message);
}
void orre_xd_startup_call_failure(const char *message) {
    OrreRuntime *r = orre_runtime_current();
    if (r && r->xd_startup_call_failure) r->xd_startup_call_failure(r->xd_startup_context, message);
}
int orre_xd_diagnostics_enabled(void) {
    const OrreRuntime *r = orre_runtime_current();
    return r && r->xd_diagnostic_mode;
}

unsigned orre_xd_reserve_fault_log(void) {
    OrreRuntime *r = orre_runtime_current();
    if (!r || !r->xd_diagnostic_mode) return 0;
    unsigned count = __atomic_load_n(&r->xd_diagnostic_faults, __ATOMIC_RELAXED);
    while (count < 10) {
        if (__atomic_compare_exchange_n(&r->xd_diagnostic_faults, &count, count + 1, 1,
                                        __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return count + 1;
    }
    return 0;
}

uint32_t orre_xd_warning_buttons(uint32_t buttons) {
    OrreRuntime *r = orre_runtime_current();
    if (r && r->xd_diagnostic_mode && r->xd_take_warning_a &&
        r->xd_take_warning_a(r->xd_startup_context)) {
        orre_xd_startup_diagnostic("警告画面の入力処理がタップを受け取りました（Aボタン）。");
        return buttons | UINT32_C(0x0100);
    }
    return buttons;
}

void orre_xd_pad_latched(uint32_t pad) {
    OrreRuntime *r = orre_runtime_current();
    if (pad == 1 && r && r->pad_latched) r->pad_latched(r->pad_context);
}

static OrreRuntime *required(void) { OrreRuntime *r=orre_runtime_current(); if(!r) abort(); return r; }
int orre_runtime_bind(OrreRuntime *r, OrreGuestWindow *window, const OrreDiscBoot *boot,
                      OrreClockNanoseconds clock, void *context) {
    if (!r || !window || !clock || !boot || orre_runtime_current() || !window->generation ||
        window->runtime_users || !orre_guest_pointer(window,ORRE_MEM1_BASE,ORRE_MEM1_SIZE) ||
        boot->arena_low<ORRE_MEM1_BASE+0x3100 || boot->arena_high>ORRE_MEM1_BASE+ORRE_MEM1_SIZE ||
        boot->arena_low>=boot->arena_high || (boot->arena_low&31) || (boot->arena_high&31)) return 0;
    *r=(OrreRuntime){0}; r->window=window; r->generation=window->generation; r->clock=clock; r->clock_context=context;
    r->start_ns=r->last_ns=clock(context); r->interrupts=1; r->sound_mode=1;
    r->wait=orre_host_wait_ns;
    orre_write_be32(window->mem1+0x30,boot->arena_low); orre_write_be32(window->mem1+0x34,boot->arena_high);
    ++window->runtime_users; current=r; return 1;
}
int orre_runtime_unbind(OrreRuntime *r) {
    if (!orre_runtime_active(r) || r!=current || r->pending || r->polling || r->dependents) return 0;
    free(r->xd_gs_threads);
    if (r->pad_dispose) r->pad_dispose(r->pad_context);
    if (r->serial_dispose) r->serial_dispose(r->serial.context);
    if (r->audio_dispose) r->audio_dispose(r->audio.context);
    --r->window->runtime_users; current=NULL; *r=(OrreRuntime){0}; return 1;
}
int orre_runtime_enqueue(OrreRuntime *r, OrreEventFunction fn, void *context, int32_t result, uint32_t token) {
    if (!orre_runtime_active(r) || !fn || r->pending==ORRE_EVENT_LIMIT) return 0;
    size_t tail=(r->head+r->pending)%ORRE_EVENT_LIMIT;
    r->events[tail]=(OrreRuntimeEvent){.function=fn,.context=context,.result=result,.token=token}; ++r->pending; return 1;
}
int orre_runtime_enqueue_first(OrreRuntime *r, OrreEventFunction fn, void *context, int32_t result, uint32_t token) {
    if (!orre_runtime_active(r) || !fn || r->pending == ORRE_EVENT_LIMIT) return 0;
    r->head = (r->head + ORRE_EVENT_LIMIT - 1) % ORRE_EVENT_LIMIT;
    const uint64_t queued_at = r->xd_diagnostic_mode ? orre_runtime_ticks(r) : 0;
    r->events[r->head] = (OrreRuntimeEvent){.function=fn,.context=context,.result=result,.token=token,.queued_at=queued_at};
    ++r->pending;
    return 1;
}
int orre_runtime_enqueue_completion(OrreRuntime *r, OrreEventFunction fn, void *context,
                                    int32_t result, uint32_t token, int first) {
    int queued = first ? orre_runtime_enqueue_first(r, fn, context, result, token) :
                         orre_runtime_enqueue(r, fn, context, result, token);
    if (queued) {
        const size_t offset = first ? 0 : r->pending - 1;
        r->events[(r->head + offset) % ORRE_EVENT_LIMIT].completion = 1;
    }
    return queued;
}

size_t orre_runtime_poll_completions(OrreRuntime *r) {
    if (!orre_runtime_active(r)) return 0;
    const int interrupts = r->interrupts, polling = r->polling;
    r->polling = 1;
    size_t count = 0;
    for (size_t budget = r->pending + 1; budget; --budget) {
        size_t offset = 0;
        for (; offset < r->pending; ++offset)
            if (r->events[(r->head + offset) % ORRE_EVENT_LIMIT].completion) break;
        OrreRuntimeEvent event;
        if (offset < r->pending) {
            event = r->events[(r->head + offset) % ORRE_EVENT_LIMIT];
            --r->pending;
            for (; offset < r->pending; ++offset)
                r->events[(r->head + offset) % ORRE_EVENT_LIMIT] =
                    r->events[(r->head + offset + 1) % ORRE_EVENT_LIMIT];
        } else if (!r->audio_dispatching && r->dsp_resume.function) {
            event = r->dsp_resume;
            r->dsp_resume = (OrreRuntimeEvent){0};
        } else {
            break;
        }
        r->interrupts = interrupts;
        event.function(event.context, event.result, event.token);
        ++count;
    }
    r->interrupts = interrupts;
    r->polling = polling;
    return count;
}

static size_t dispatch_audio(OrreRuntime *r, uint64_t now) {
    const int interrupts = r->interrupts;
    r->interrupts = 0;
    r->audio_dispatching = 1;
    const size_t count = r->audio.dispatch(r->audio.context, now);
    // The port's DSP mix runs synchronously inside the DMA callback. Deliver its completion
    // on the guest owner after that callback unwinds, even inside a masked GX wait.
    const OrreRuntimeEvent completion = r->dsp_resume;
    r->dsp_resume = (OrreRuntimeEvent){0};
    if (completion.function) completion.function(completion.context, completion.result, completion.token);
    r->audio_dispatching = 0;
    r->interrupts = interrupts;
    return count;
}

static uint64_t service_render_audio(OrreRuntime *r, int frame_submission) {
    if (!orre_runtime_active(r) || r->audio_dispatching || !r->audio.deadline ||
        (!frame_submission && (!r->interrupts || r->polling))) return 0;

    for (unsigned block = 0; block < 8; ++block) {
        const uint64_t due = r->audio.deadline(r->audio.context);
        if (due == UINT64_MAX) return 0;
        const uint64_t now = orre_runtime_ticks(r);
        if (now < due) {
            const uint64_t delta = due - now;
            return delta >= 202500 ? 5000000 : (delta * 1000000000 + 40499999) / 40500000;
        }
        const int polling = r->polling;
        r->polling = 1;
        const size_t count = dispatch_audio(r, now);
        r->polling = polling;
        if (!count) return 0;
    }
    return 1; // There may be more work due. Recheck on the next timed wait.
}

uint64_t orre_runtime_service_render_audio(void *context) {
    return service_render_audio(context, 0);
}

uint64_t orre_runtime_service_frame_audio(void *context) {
    return service_render_audio(context, 1);
}

size_t orre_runtime_poll(OrreRuntime *r) {
    if (!orre_runtime_active(r) || !r->interrupts || r->polling) return 0;
    r->polling=1; size_t count=0, budget=r->pending;
    uint64_t now=orre_runtime_ticks(r);
    if (r->audio.dispatch) count += dispatch_audio(r, now);
    for(size_t i=0;i<r->source_count;++i) {
        r->interrupts=0; count+=r->sources[i].dispatch(r->sources[i].context,now); r->interrupts=1;
    }
    if (r->serial.dispatch) {
        r->interrupts=0; count+=r->serial.dispatch(r->serial.context,now); r->interrupts=1;
    }
    while (budget-- && r->pending) {
        OrreRuntimeEvent event=r->events[r->head]; r->head=(r->head+1)%ORRE_EVENT_LIMIT; --r->pending;
        if (event.queued_at) {
            const uint64_t delay = orre_runtime_ticks(r) - event.queued_at;
            if (delay > r->work_metrics.max_arq_delay_ticks) r->work_metrics.max_arq_delay_ticks = delay;
            ++r->work_metrics.arq_completions;
        }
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
static uint64_t clock_ticks(uint64_t ns) {
    return (ns / 1000000000) * 40500000 + (ns % 1000000000) * 40500000 / 1000000000;
}

uint64_t orre_runtime_ticks(OrreRuntime *r) {
    if (!orre_runtime_active(r)) abort();
    uint64_t now = r->clock(r->clock_context);
    if (now < r->last_ns) now = r->last_ns;
    const uint64_t host_ticks = clock_ticks(now - r->start_ns);
    if (r->xd_resume_fast && r->xd_resume_fast(r->xd_startup_context)) {
        const unsigned generation = r->xd_frame_lifecycle ? r->xd_frame_lifecycle(r->xd_startup_context) : 0;
        if (r->xd_resume_clock_fast && generation == r->xd_resume_clock_generation) {
            const uint64_t elapsed = host_ticks - clock_ticks(r->last_ns - r->start_ns);
            // Six times the host rate while the guest is runnable. Avoid adding fast time for a blocking I/O call.
            if (elapsed <= 2025000) r->xd_resume_extra_ticks += elapsed * 5;
        }
        r->xd_resume_clock_generation = generation;
        r->xd_resume_clock_fast = 1;
    } else {
        r->xd_resume_clock_fast = 0;
    }
    r->last_ns = now;
    return UINT64_C(0x100000) + host_ticks + r->xd_resume_extra_ticks;
}

int orre_xd_resume_fast_active(void) {
    const OrreRuntime *r = orre_runtime_current();
    return r && r->xd_resume_fast && r->xd_resume_fast(r->xd_startup_context);
}

uint64_t orre_xd_resume_clock_ticks(void) {
    OrreRuntime *r = orre_runtime_current();
    return r ? orre_runtime_ticks(r) : 0;
}

uint64_t orre_xd_resume_clock_events(void) {
    const OrreRuntime *r = orre_runtime_current();
    return r ? (uint64_t)r->xd_resume_retraces << 32 | r->xd_resume_waits : 0;
}

int orre_runtime_work_begin(OrreRuntime *r, OrreWorkKind kind) {
    if (!r || !r->xd_diagnostic_mode || !r->audio.context || r->work_started[kind]) return 0;
    r->work_started[kind] = orre_runtime_ticks(r);
    return 1;
}

void orre_runtime_work_end(OrreRuntime *r, OrreWorkKind kind, int started) {
    if (!started) return;
    const uint64_t ended = orre_runtime_ticks(r);
    r->work_metrics.ticks[kind] += ended - r->work_started[kind];
    r->work_ended[kind] = ended;
    r->work_started[kind] = 0;
}

void orre_runtime_work_take(OrreRuntime *r, uint64_t now, OrreWorkMetrics *metrics) {
    *metrics = r->work_metrics;
    r->work_metrics = (OrreWorkMetrics){0};
    // VIの表示処理の途中で採取しても、次の時間窓へ二重に加算しない。
    for (size_t kind = 0; kind < ORRE_WORK_COUNT; ++kind) {
        if (!r->work_started[kind]) continue;
        metrics->ticks[kind] += now - r->work_started[kind];
        r->work_started[kind] = now;
    }
}

int orre_xd_render_pre_update_begin(void) {
    return orre_runtime_work_begin(orre_runtime_current(), ORRE_WORK_RENDER_PRE_UPDATE);
}

void orre_xd_render_pre_update_end(int started) {
    if (started)
        orre_runtime_work_end(orre_runtime_current(), ORRE_WORK_RENDER_PRE_UPDATE, started);
}

int64_t OSGetTime(void) { return (int64_t)orre_runtime_ticks(required()); }
int orre_runtime_add_source(OrreRuntime *r,const OrreRuntimeSource *source) {
    if(!orre_runtime_active(r) || r->polling || !source || !source->context || !source->deadline ||
       !source->dispatch || r->source_count==ORRE_SOURCE_LIMIT) return 0;
    for(size_t i=0;i<r->source_count;++i) if(r->sources[i].context==source->context) return 0;
    r->sources[r->source_count++]=*source; ++r->dependents; return 1;
}
int orre_runtime_remove_source(OrreRuntime *r,void *context) {
    if(!orre_runtime_active(r) || r->polling || !context) return 0;
    for(size_t i=0;i<r->source_count;++i) if(r->sources[i].context==context) {
        for(size_t j=i+1;j<r->source_count;++j) r->sources[j-1]=r->sources[j];
        --r->source_count; --r->dependents; return 1;
    }
    return 0;
}
int orre_runtime_set_wait(OrreRuntime *r,OrreWaitNanoseconds wait,void *context) {
    if(!orre_runtime_active(r) || r->polling || !wait) return 0;
    r->wait=wait; r->wait_context=context; return 1;
}
int orre_runtime_wait(OrreRuntime *r) {
    if(!orre_runtime_active(r) || r->polling || !r->wait) return 0;
    int saved=r->interrupts; r->interrupts=1;
    if(orre_runtime_poll(r)) { r->interrupts=saved; return 1; }
    uint64_t deadline=UINT64_MAX;
    if (r->audio.deadline) deadline=r->audio.deadline(r->audio.context);
    if (r->serial.deadline) {
        uint64_t next = r->serial.deadline(r->serial.context);
        if (next < deadline) deadline = next;
    }
    for(size_t i=0;i<r->source_count;++i) {
        uint64_t next=r->sources[i].deadline(r->sources[i].context);
        if(next<deadline) deadline=next;
    }
    uint64_t now=orre_runtime_ticks(r);
    if(deadline==UINT64_MAX) { r->interrupts=saved; return 0; }
    if(deadline<=now) {
        size_t count=orre_runtime_poll(r); r->interrupts=saved; return count!=0;
    }
    uint64_t delta=deadline-now;
    uint64_t ns=delta>=2025000 ? 50000000 : (delta*1000000000+40499999)/40500000;
    // Keep each emulated deadline visible to its normal interrupt dispatcher.
    if (orre_xd_resume_fast_active()) {
        ++r->xd_resume_waits;
        r->xd_resume_extra_ticks += delta < 2025000 ? delta : 2025000;
    } else {
        r->wait(r->wait_context,ns);
    }
    orre_runtime_poll(r); r->interrupts=saved; return 1;
}
uint32_t OSGetTick(void) { return (uint32_t)OSGetTime(); }
int32_t OSDisableInterrupts(void) { OrreRuntime *r=required(); int old=r->interrupts; r->interrupts=0; return old; }
int32_t OSEnableInterrupts(void) { return OSRestoreInterrupts(1); }
static void reschedule(OrreRuntime *r) {
    if (r->interrupts && !r->polling && r->safepoint) r->safepoint(r->safepoint_context);
}
void __OSReschedule(void) { reschedule(required()); }
int32_t OSRestoreInterrupts(int32_t level) {
    OrreRuntime *r=required(); int old=r->interrupts; r->interrupts=!!level;
    if(r->interrupts) orre_runtime_poll(r);
    reschedule(r);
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

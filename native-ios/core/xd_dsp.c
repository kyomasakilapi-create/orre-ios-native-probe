#include "runtime_core.h"
#include "function_dispatch.h"
#include <stdlib.h>

void *salAiGetDest(void);
void colo_musyx_mix(void *destination);

static OrreRuntime *dsp(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    return runtime;
}

void DSPInit(void) {
    dsp()->dsp_initialized = 1;
}

static void report_task(void *context, int32_t offset, uint32_t generation) {
    OrreRuntime *runtime = context;
    if (!runtime->dsp_task || runtime->dsp_generation != generation) return;
    const unsigned char *task = orre_guest_pointer(runtime->window, runtime->dsp_task, 0x30);
    if (!task) abort();
    uint32_t callback = orre_read_be32(task + offset);
    if (callback) ((void (*)(void))colo_fn_host(callback))();
}

static void notify(OrreRuntime *runtime, int32_t offset) {
#if defined(ORRE_GC6E01_DSP)
    if (!orre_runtime_enqueue_completion(runtime, report_task, runtime, offset, runtime->dsp_generation, 0)) abort();
#else
    if (!orre_runtime_enqueue(runtime, report_task, runtime, offset, runtime->dsp_generation)) abort();
#endif
}

void *DSPAddTask(void *task) {
    OrreRuntime *runtime = dsp();
    uint32_t address;
    void *object = orre_guest_checked(runtime->window, task, 0x30, &address);
    if (!runtime->dsp_initialized || !object) abort();
    runtime->dsp_task = address;
    ++runtime->dsp_generation;
    runtime->dsp_receiving_list = 0;
    notify(runtime, 0x28);
    return object;
}

void *DSPCancelTask(void *task) {
    OrreRuntime *runtime = dsp();
    uint32_t address;
    void *object = orre_guest_checked(runtime->window, task, 0x30, &address);
    if (!object || address != runtime->dsp_task) return NULL;
    runtime->dsp_task = 0;
    runtime->dsp_resume = (OrreRuntimeEvent){0};
    runtime->dsp_receiving_list = 0;
    ++runtime->dsp_generation;
    return object;
}

int32_t DSPCheckMailToDSP(void) {
    return dsp()->dsp_mixing;
}

void DSPSendMailToDSP(uint32_t mail) {
    OrreRuntime *runtime = dsp();
    if (!runtime->dsp_task) return;
    if (!runtime->dsp_receiving_list) {
        runtime->dsp_receiving_list = (mail >> 16) == 0xbabe;
        return;
    }
    runtime->dsp_receiving_list = 0;
    runtime->dsp_mixing = 1;
    // 固定版で使うMusyX CPUミキサーは、次のAI転送先を原作から受け取る。
    void *destination = salAiGetDest();
    if (!destination) abort();
    colo_musyx_mix(destination);
    runtime->dsp_mixing = 0;
    runtime->dsp_resume = (OrreRuntimeEvent){.function=report_task,.context=runtime,.result=0x2c,.token=runtime->dsp_generation};
}


#if defined(ORRE_GC6E01_DSP)
int32_t fn_800AE794(void) {
    return DSPCheckMailToDSP();
}

int32_t DSPGetDMAStatus(void) {
    return DSPCheckMailToDSP();
}

void DSPHalt(void) {
    OrreRuntime *runtime = dsp();
    // A mix runs to completion synchronously on this same guest thread.
    if (runtime->dsp_mixing) abort();
    runtime->dsp_receiving_list = 0;
}

void DSPReset(void) {
    OrreRuntime *runtime = dsp();
    runtime->dsp_task = 0;
    ++runtime->dsp_generation;
    runtime->dsp_receiving_list = runtime->dsp_initialized = 0;
    runtime->dsp_resume = (OrreRuntimeEvent){0};
}
#endif

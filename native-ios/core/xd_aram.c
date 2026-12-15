#include "runtime_core.h"
#include "function_dispatch.h"
#include <stdlib.h>
#include <string.h>

enum { ARAM_SIZE = 16 * 1024 * 1024, ARAM_USER_BASE = 0x4000, ARQ_DEFAULT_CHUNK = 0x1000 };
void DCFlushRangeNoSync(void *, uint32_t);

static OrreRuntime *active_runtime(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    return runtime;
}

static unsigned char *aram(OrreRuntime *runtime) {
    OrreGuestWindow *window = runtime->window;
    if (!window->aram_address)
        window->aram_address = orre_guest_low_alloc(window, ARAM_SIZE);
    unsigned char *memory = orre_guest_pointer(window, window->aram_address, ARAM_SIZE);
    if (!memory) abort();
    if (!runtime->aram_initialized) {
        memset(memory, 0, ARAM_SIZE);
        runtime->aram_initialized = 1;
    }
    return memory;
}

void *colo_aram_base(void) {
    return aram(active_runtime());
}

void ARInit(void *allocation_stack, uint32_t stack_count) {
    (void)allocation_stack;
    (void)stack_count;
    (void)aram(active_runtime());
}

uint32_t ARGetSize(void) { return ARAM_SIZE; }
uint32_t ARGetBaseAddress(void) { return ARAM_USER_BASE; }

// 転送は呼出し中に完了する。ARQ の通知だけを協調OSへ送る。
uint32_t ARGetDMAStatus(void) { return 0; }

void ARStartDMA(uint32_t direction, uint32_t main_address, uint32_t aram_offset, uint32_t length) {
    OrreRuntime *runtime = active_runtime();
    if (aram_offset >= ARAM_SIZE || !length) return;
    if (length > ARAM_SIZE - aram_offset) length = ARAM_SIZE - aram_offset;
    void *main = orre_guest_pointer(runtime->window, main_address, length);
    if (!main) abort();
    const int measured = orre_runtime_work_begin(runtime, ORRE_WORK_ARAM_COPY);
    unsigned char *aux = aram(runtime) + aram_offset;
    if (direction == 0) {
        memmove(aux, main, length);
    } else {
        memmove(main, aux, length);
        DCFlushRangeNoSync(main, length);
    }
    if (measured) ++runtime->work_metrics.aram_copies;
    orre_runtime_work_end(runtime, ORRE_WORK_ARAM_COPY, measured);
}

void ARQInit(void) {
    OrreRuntime *runtime = active_runtime();
    if (runtime->aram_queue_initialized) return;
    runtime->aram_chunk_size = ARQ_DEFAULT_CHUNK;
    runtime->aram_queue_initialized = 1;
}

uint32_t ARQGetChunkSize(void) {
    ARQInit();
    return active_runtime()->aram_chunk_size;
}

void ARQSetChunkSize(uint32_t length) {
    ARQInit();
    if (length > UINT32_MAX - 31u) abort();
    active_runtime()->aram_chunk_size = (length + 31u) & ~31u;
}

static void arq_complete(void *context, int32_t result, uint32_t request) {
    (void)result;
    ((void (*)(uint32_t))context)(request);
}

void ARQPostRequest(void *request, uint32_t owner, uint32_t direction, uint32_t priority,
                    uint32_t source, uint32_t destination, uint32_t length, void *callback) {
    OrreRuntime *runtime = active_runtime();
    uint32_t request_address, callback_address = 0;
    unsigned char *record = orre_guest_checked(runtime->window, request, 0x20, &request_address);
    if (!record || (request_address & 3u)) abort();
    void *function = NULL;
    if (callback) {
        if (runtime->pending == ORRE_EVENT_LIMIT ||
            !orre_guest_logical(runtime->window, callback, &callback_address)) abort();
        function = colo_fn_host(callback_address);
    }

    uint32_t main_address = direction == 0 ? source : destination;
    uint32_t aram_offset = direction == 0 ? destination : source;
    ARStartDMA(direction, main_address, aram_offset, length);
    orre_write_be32(record + 4, owner);
    orre_write_be32(record + 8, direction);
    orre_write_be32(record + 12, priority);
    orre_write_be32(record + 16, source);
    orre_write_be32(record + 20, destination);
    orre_write_be32(record + 24, length);
    orre_write_be32(record + 28, callback_address);
#if defined(ORRE_GC6E01_COMPLETIONS)
    if (function && !orre_runtime_enqueue_completion(runtime, arq_complete, function, 0, request_address, 1)) abort();
#else
    if (function && !orre_runtime_enqueue_first(runtime, arq_complete, function, 0, request_address)) abort();
#endif
}

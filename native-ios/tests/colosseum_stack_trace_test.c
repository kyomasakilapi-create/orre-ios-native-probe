#include "../core/colosseum_stack_trace.c"
#include "guest_stack.h"
#include "native_thread.h"
#include "thread_stack.h"
#include <assert.h>
#include <string.h>

void orre_host_wait_ns(void *context, uint64_t ns) { (void)context; (void)ns; }

static uint32_t offset(uintptr_t pc, const void *image) {
    return (uint32_t)(pc - (uintptr_t)image);
}

#if defined(__APPLE__) && defined(__aarch64__)
static uint64_t clock_ns(void *unused) { (void)unused; return 0; }

static void *native_stack_trace(void *context) {
    OrreGuestWindow *window = context;
    const uint32_t record = OSGetStackPointer();
    const unsigned char *bytes = orre_guest_pointer(window, record, GUEST_FRAME_SIZE);
    assert(record && bytes && orre_read_be32(bytes + 4));
    return context;
}
#endif

int main(void) {
    OrreGuestWindow window = {0};
    assert(orre_guest_window_open(&window));
    const uint32_t output = orre_guest_low_alloc(&window, FRAME_LIMIT * GUEST_FRAME_SIZE);
    unsigned char *records = orre_guest_pointer(&window, output, FRAME_LIMIT * GUEST_FRAME_SIZE);
    assert(output && records);

    uintptr_t *frames = (uintptr_t *)(window.stack + 0x1000);
    frames[0] = (uintptr_t)(frames + 2);
    frames[1] = 0x11223344;
    frames[2] = (uintptr_t)(frames + 4);
    frames[3] = 0x11224458;
    frames[4] = (uintptr_t)frames;
    frames[5] = 0x11225566;
    assert(!stack_trace(&window, frames, output, offset, NULL));
    window.stack_in_use = 1;
    assert(stack_trace(&window, frames, output, offset, NULL) == output);
    assert(orre_read_be32(records) == output + 8 && orre_read_be32(records + 4) == 0x11223344);
    assert(orre_read_be32(records + 8) == output + 16 && orre_read_be32(records + 12) == 0x11224458);
    assert(!orre_read_be32(records + 16) && orre_read_be32(records + 20) == 0x11225566);

    frames[0] = (uintptr_t)(window.stack + ORRE_STACK_SIZE - 2 * ORRE_STACK_GUARD);
    assert(stack_trace(&window, frames, output, offset, NULL) == output && !orre_read_be32(records));
    frames[0] = 0x20005000;
    assert(stack_trace(&window, frames, output, offset, NULL) == output && !orre_read_be32(records));
    assert(!stack_trace(&window, frames + 1, output, offset, NULL));
    window.stack_in_use = 0;

    char error[256];
    OrreThreadStack stack = {0};
    assert(orre_thread_stack_acquire(&window, &stack, error, sizeof(error)));
    frames = (uintptr_t *)(stack.base + 0x1000);
    for (unsigned i = 0; i < FRAME_LIMIT + 1; ++i) {
        frames[i * 2] = (uintptr_t)(frames + (i + 1) * 2);
        frames[i * 2 + 1] = i + 1;
    }
    assert(stack_trace(&window, frames, output, offset, NULL) == output);
    assert(orre_read_be32(records + (FRAME_LIMIT - 2) * 8) == output + (FRAME_LIMIT - 1) * 8);
    assert(!orre_read_be32(records + (FRAME_LIMIT - 1) * 8));
    assert(orre_read_be32(records + (FRAME_LIMIT - 1) * 8 + 4) == FRAME_LIMIT);
    assert(orre_thread_stack_release(&stack, error, sizeof(error)));
    assert(!stack_trace(&window, frames, output, offset, NULL));

#if defined(__APPLE__) && defined(__aarch64__)
    OrreRuntime runtime = {0};
    const OrreDiscBoot boot = {.arena_low = 0x80004000, .arena_high = 0x81700000};
    memcpy(window.mem1, "GC6E01\0", 8);
    assert(orre_runtime_bind(&runtime, &window, &boot, clock_ns, NULL));
    assert(!OSGetStackPointer());
    void *returned = NULL;
    assert(orre_guest_stack_call(&window, native_stack_trace, &window, &returned, error, sizeof(error)));
    assert(returned == &window && runtime.gc6e01_stack_trace);
    OrreNativeThread *worker = NULL;
    assert(orre_native_thread_start(&window, native_stack_trace, &window, &worker, error, sizeof(error)));
    assert(orre_native_thread_join(&worker, &returned, error, sizeof(error)) && returned == &window);
    assert(orre_runtime_unbind(&runtime));
#endif
    orre_guest_window_close(&window);
    return 0;
}

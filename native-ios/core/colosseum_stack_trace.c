#if defined(__APPLE__) && defined(__aarch64__)
#ifndef _DARWIN_C_SOURCE
#define _DARWIN_C_SOURCE
#endif
#include <dlfcn.h>
#endif
#include "runtime_core.h"

enum { FRAME_LIMIT = 32, GUEST_FRAME_SIZE = 8 };

static uint32_t stack_top(const OrreGuestWindow *window, uint32_t address) {
    if (address >= ORRE_STACK_BASE + ORRE_STACK_GUARD &&
        address < ORRE_STACK_BASE + ORRE_STACK_SIZE - ORRE_STACK_GUARD)
        return window->stack_in_use ? ORRE_STACK_BASE + ORRE_STACK_SIZE - ORRE_STACK_GUARD : 0;

    if (address < ORRE_THREAD_STACK_BASE ||
        address >= ORRE_THREAD_STACK_BASE + ORRE_THREAD_STACK_COUNT * ORRE_THREAD_STACK_SLOT) return 0;
    const uint32_t slot = (address - ORRE_THREAD_STACK_BASE) / ORRE_THREAD_STACK_SLOT;
    const uint32_t top = ORRE_THREAD_STACK_BASE + (slot + 1) * ORRE_THREAD_STACK_SLOT - ORRE_STACK_GUARD;
    return address < top && (window->thread_stack_leases & (UINT32_C(1) << slot)) ? top : 0;
}

typedef uint32_t (*ReturnOffset)(uintptr_t pc, const void *image);

static uint32_t frame_address(OrreGuestWindow *window, const void *frame, uint32_t top) {
    uint32_t address;
    if (!orre_guest_logical(window, frame, &address) || (address & 15) ||
        address > top || top - address < 2 * sizeof(uintptr_t) ||
        orre_guest_pointer(window, address, 2 * sizeof(uintptr_t)) != frame) return 0;
    return address;
}

/* 原作の診断は32ビットBEのバックチェーンを読む。ホストのリンクをそのまま公開しない。 */
static uint32_t stack_trace(OrreGuestWindow *window, const uintptr_t *frame, uint32_t output,
                            ReturnOffset return_offset, const void *image) {
    uint32_t address;
    if (!orre_guest_logical(window, frame, &address)) return 0;
    const uint32_t top = stack_top(window, address);
    unsigned char *records = orre_guest_pointer(window, output, FRAME_LIMIT * GUEST_FRAME_SIZE);
    if (!records || !top || !frame_address(window, frame, top)) return 0;

    uint32_t count = 0;
    while (count < FRAME_LIMIT) {
        unsigned char *record = records + count * GUEST_FRAME_SIZE;
        const uintptr_t *next = (const uintptr_t *)frame[0];
        const uint32_t next_address = frame_address(window, next, top);
        const int next_record = count + 1 < FRAME_LIMIT && next_address > address;
        orre_write_be32(record, next_record ? output + (count + 1) * GUEST_FRAME_SIZE : 0);
        orre_write_be32(record + 4, return_offset(frame[1], image));
        ++count;
        if (!next_record) break;
        frame = next;
        address = next_address;
    }
    return output;
}

#if defined(__APPLE__) && defined(__aarch64__)
static uint32_t image_return_offset(uintptr_t pc, const void *image) {
    Dl_info info;
    if (!pc || !dladdr((const void *)pc, &info) || info.dli_fbase != image) return 0;
    const uintptr_t offset = pc - (uintptr_t)image;
    return offset <= UINT32_MAX ? (uint32_t)offset : 0;
}

uint32_t OSGetStackPointer(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) return 0;
    OrreGuestWindow *window = runtime->window;
    const unsigned char *header = orre_guest_mem1(window, ORRE_MEM1_BASE, 8);
    if (!header || orre_read_be32(header) != UINT32_C(0x47433645) ||
        orre_read_be32(header + 4) != UINT32_C(0x30310000)) return 0;

    const uintptr_t *here = __builtin_frame_address(0);
    uint32_t address;
    if (!orre_guest_logical(window, here, &address)) return 0;
    const uint32_t top = stack_top(window, address);
    if (!top || !frame_address(window, here, top)) return 0;
    const uintptr_t *caller = (const uintptr_t *)here[0];
    if (frame_address(window, caller, top) <= address) return 0;

    Dl_info info;
    if (!dladdr((const void *)OSGetStackPointer, &info)) return 0;
    if (!runtime->gc6e01_stack_trace)
        runtime->gc6e01_stack_trace = orre_guest_low_alloc(window, FRAME_LIMIT * GUEST_FRAME_SIZE);
    if (!runtime->gc6e01_stack_trace) return 0;
    return stack_trace(window, caller, runtime->gc6e01_stack_trace, image_return_offset, info.dli_fbase);
}
#endif

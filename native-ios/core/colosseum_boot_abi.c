#include "colosseum_boot_abi.h"
#include <stdatomic.h>

extern void abort(void) __attribute__((noreturn));
void ARInit(void *allocation_stack, uint32_t stack_count);
uint32_t ARGetBaseAddress(void);

/* 固定版公開移植のhost/main.cとhost/colo.hにあるGC6E01の境界。 */
#define COLO_CONSOLE_ARENA_HI UINT32_C(0x81700000)
#define COLO_REL_BASE UINT32_C(0x81c00000)
#define COLO_OS_HEAP_EXTRA UINT32_C(0x00100000)
#define COLO_MAIN_HEAP UINT32_C(0x00e80000)
#define COLO_HEAP_EXTRA (COLO_REL_BASE - COLO_CONSOLE_ARENA_HI - COLO_OS_HEAP_EXTRA)
_Static_assert(COLO_REL_BASE < ORRE_MEM1_BASE + ORRE_MAIN_SIZE, "RELの配置先には別の領域が必要です");

int orre_gc6e01_arena_ready(const OrreRuntime *runtime) {
    if (runtime != orre_runtime_current() || !orre_runtime_active(runtime)) return 0;
    OrreGuestWindow *window = runtime->window;
    const unsigned char *header = orre_guest_mem1(window, ORRE_MEM1_BASE, 0x38);
    if (!header || orre_read_be32(header) != UINT32_C(0x47433645) ||
        orre_read_be32(header + 4) != UINT32_C(0x30310000)) return 0; /* GC6E01、ディスク0、rev0 */

    const uint32_t low = orre_read_be32(header + 0x30);
    const uint32_t high = orre_read_be32(header + 0x34);
    const size_t rel_size = ORRE_MEM1_BASE + ORRE_MAIN_SIZE - COLO_REL_BASE;
    return high == COLO_REL_BASE && low >= ORRE_MEM1_BASE + 0x3100 && !(low & 31u) &&
        (uint64_t)low + COLO_MAIN_HEAP + COLO_HEAP_EXTRA < high &&
        window->reservation_size >= (uint64_t)COLO_REL_BASE + rel_size &&
        orre_guest_main(window, low, high - low) && orre_guest_main(window, high, rel_size);
}

int orre_gc6e01_prepare_runtime(OrreRuntime *runtime, OrreGuestWindow *window, const OrreDiscBoot *boot,
                                OrreClockNanoseconds clock, void *context) {
    void *arena_high = orre_guest_main(window, COLO_REL_BASE, 0);
    if (!arena_high || !orre_runtime_bind(runtime, window, boot, clock, context)) return 0;
    OSSetArenaHi(arena_high);
    if (!orre_gc6e01_arena_ready(runtime)) {
        if (!orre_runtime_unbind(runtime)) abort();
        return 0;
    }
    return 1;
}

static _Atomic(void (*)(const char *)) boot_trace;

void orre_gc6e01_set_boot_trace(void (*sink)(const char *)) {
    atomic_store_explicit(&boot_trace, sink, memory_order_release);
}

void orre_gc6e01_boot_trace(const char *message) {
    void (*sink)(const char *) = atomic_load_explicit(&boot_trace, memory_order_acquire);
    if (sink) sink(message);
}

void orre_gc6e01_init_unmounted_card(void) {
    /* G1 does not mount a memory card. The XD card provider owns a different store. */
    orre_gc6e01_boot_trace("GC6E01 メモリーカード 初期化（カード未接続）");
}

uint32_t orre_gc6e01_gsmem_extra(void) {
    if (!orre_gc6e01_arena_ready(orre_runtime_current())) abort();
    return COLO_HEAP_EXTRA;
}

uint32_t orre_gc6e01_ARInit(void *allocation_stack, uint32_t stack_count) {
    ARInit(allocation_stack, stack_count);
    return ARGetBaseAddress();
}

void *orre_gc6e01_clear_startup_block(void *destination, int32_t value, uint32_t length) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || value != 0 || length != UINT32_C(0x1800)) abort();
    /* 固定版の起動入口が初期化する低メモリーの範囲は 0x80001800..0x80002fff。 */
    volatile unsigned char *bytes = orre_guest_mem1(runtime->window, UINT32_C(0x80001800), length);
    if (!bytes || bytes != destination) abort();
    for (uint32_t i = 0; i < length; ++i) bytes[i] = 0;
    return destination;
}

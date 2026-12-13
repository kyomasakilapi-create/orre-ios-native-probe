#include "runtime_core.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static uint64_t clock_ns(void *context) { return *(const uint64_t *)context; }
void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
    abort();
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "GC6E01のMI保護設定の検査が失敗しました（行%d）\n", __LINE__); \
    return 1; \
} } while (0)

int main(void) {
    OrreGuestWindow window;
    OrreRuntime runtime;
    const OrreDiscBoot boot = {.arena_low = 0x80480000, .arena_high = 0x81700000};
    uint64_t clock = 1;
    CHECK(orre_guest_window_open(&window));
    memcpy(window.mem1, "GC6E01\0", 8);
    CHECK(orre_runtime_bind(&runtime, &window, &boot, clock_ns, &clock));
    CHECK(!runtime.gc6e01_mi.initialized);
    orre_write_be32(window.mem1 + 0xc4, 0x00004400);
    unsigned char *last = orre_guest_mem1(&window, 0x817fffff, 1);
    unsigned char *rel = orre_guest_main(&window, 0x81c00000, 1);
    CHECK(last && rel);
    *last = 0x77;
    *rel = 0x88;

    OSProtectRange(0, 0, 0x80000000, 3);
    const OrreGc6e01Mi *mi = &runtime.gc6e01_mi;
    CHECK(runtime.interrupts && mi->initialized && mi->first_page[0] == 0 && mi->end_page[0] == 0);
    CHECK(mi->protection == 0xff && mi->irq_enable == 0x10);
    CHECK(orre_read_be32(window.mem1 + 0xc4) == 0xf0004400);

    CHECK(OSDisableInterrupts() == 1);
    orre_write_be32(window.mem1 + 0xc8, 0x08000000);
    OSProtectRange(1, 0x81800000, 0x01800000, 3);
    CHECK(!runtime.interrupts && mi->first_page[1] == 0x6000 && mi->end_page[1] == 0xc000);
    CHECK(mi->protection == 0xff && mi->irq_enable == 0);
    CHECK(orre_read_be32(window.mem1 + 0xc4) == 0xf0004400);
    CHECK(orre_read_be32(window.mem1 + 0xc8) == 0x08000000);
    CHECK(*last == 0x77 && *rel == 0x88);
    *last = 0xbb;
    *rel = 0xcc;
    CHECK(*last == 0xbb && *rel == 0xcc);
    CHECK(!orre_guest_mem1(&window, 0x81800000, 1) && !orre_guest_main(&window, 0x83000000, 1));

    CHECK(orre_runtime_unbind(&runtime) && !mi->initialized);
    CHECK(orre_runtime_bind(&runtime, &window, &boot, clock_ns, &clock));
    CHECK(!mi->initialized && !mi->first_page[1] && !mi->end_page[1]);
    CHECK(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
    puts("GC6E01起動時のMIページ境界、読み書き許可、IRQマスクを検証しました。");
    return 0;
}

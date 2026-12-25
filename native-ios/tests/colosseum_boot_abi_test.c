#include "colosseum_boot_abi.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

void ARInit(void *allocation_stack, uint32_t stack_count);
void *colo_aram_base(void);
void orre_gc6e01_OSRestoreInterrupts_void(int32_t interrupts);

static uint64_t clock_ns(void *context) { return *(const uint64_t *)context; }
static unsigned card_traces;

static void card_trace(const char *message) {
    if (!strstr(message, "カード未接続")) abort();
    ++card_traces;
}

/* 起動時の同期処理だけを試すため、ホスト待機に到達した場合は失敗させる。 */
void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
    abort();
}

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "GC6E01起動ABIの検査が失敗しました（行%d）\n", __LINE__); return 1; \
} } while (0)

int main(void) {
    OrreGuestWindow window;
    OrreRuntime runtime;
    const OrreDiscBoot boot = {.arena_low = 0x80480000, .arena_high = 0x81700000};
    uint64_t clock = 1;
    CHECK(!orre_gc6e01_arena_ready(NULL));
    CHECK(orre_guest_window_open(&window));
    memcpy(window.mem1, "GC6E01\0", 8);
    CHECK(orre_runtime_bind(&runtime, &window, &boot, clock_ns, &clock));
    orre_gc6e01_OSRestoreInterrupts_void(0);
    CHECK(!runtime.interrupts);
    orre_gc6e01_OSRestoreInterrupts_void(1);
    CHECK(runtime.interrupts);
    unsigned char *startup_block = orre_guest_mem1(&window, 0x80001800, 0x1800);
    CHECK(startup_block);
    memset(startup_block - 1, 0x59, 0x1802);
    CHECK(orre_gc6e01_clear_startup_block(startup_block, 0, 0x1800) == startup_block);
    for (size_t i = 0; i < 0x1800; ++i) CHECK(startup_block[i] == 0);
    CHECK(startup_block[-1] == 0x59 && startup_block[0x1800] == 0x59);
    CHECK(!orre_gc6e01_arena_ready(&runtime));
    void *ceiling = orre_guest_main(&window, 0x81c00000, 0);
    CHECK(ceiling);
    OSSetArenaHi(ceiling);
    CHECK(orre_gc6e01_arena_ready(&runtime));
    CHECK(orre_gc6e01_gsmem_extra() == 4u * 1024u * 1024u);
    orre_gc6e01_set_boot_trace(card_trace);
    orre_gc6e01_init_unmounted_card();
    orre_gc6e01_set_boot_trace(NULL);
    CHECK(card_traces == 1);

    window.mem1[7] = 1;
    CHECK(!orre_gc6e01_arena_ready(&runtime));
    window.mem1[7] = 0;
    window.mem1[6] = 1;
    CHECK(!orre_gc6e01_arena_ready(&runtime));
    window.mem1[6] = 0;
    window.mem1[3] = 'J';
    CHECK(!orre_gc6e01_arena_ready(&runtime));
    window.mem1[3] = 'E';
    OSSetArenaLo(orre_guest_main(&window, 0x81900000, 0));
    CHECK(!orre_gc6e01_arena_ready(&runtime));
    OSSetArenaLo(orre_guest_main(&window, boot.arena_low, 0));
    size_t reservation_size = window.reservation_size;
    window.reservation_size = 0x81ffffff;
    CHECK(!orre_gc6e01_arena_ready(&runtime));
    window.reservation_size = reservation_size;
    CHECK(orre_gc6e01_arena_ready(&runtime));

    void *stack = orre_guest_mem1(&window, 0x80478000, 8);
    CHECK(stack && !runtime.aram_initialized);
    CHECK(orre_gc6e01_ARInit(stack, 2) == 0x4000 && runtime.aram_initialized);
    unsigned char *aram = colo_aram_base();
    CHECK(aram && aram[0x4000] == 0);
    aram[0x4000] = 0x5a;
    ARInit(stack, 2);
    CHECK(orre_gc6e01_ARInit(stack, 2) == 0x4000 && aram[0x4000] == 0x5a);
    CHECK(orre_runtime_unbind(&runtime) && !orre_gc6e01_arena_ready(&runtime));
    orre_guest_window_close(&window);
    CHECK(!window.reservation);
    puts("GC6E01の起動ABIとXDのARAM初期化を検証しました。");
    return 0;
}

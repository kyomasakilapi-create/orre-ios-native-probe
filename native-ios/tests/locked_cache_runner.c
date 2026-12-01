#include "runtime_core.h"
#include <assert.h>
#include <string.h>

void LCEnable(void);
uint32_t LCStoreData(void *, const void *, uint32_t);
uint32_t LCQueueLength(void);
void LCQueueWait(uint32_t);

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
}

static uint64_t tick(void *context) {
    (void)context;
    return 0;
}

int main(void) {
    OrreGuestWindow window;
    OrreRuntime runtime;
    const OrreDiscBoot boot = {.arena_low=0x80008000, .arena_high=0x81000000};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, tick, NULL));
    assert(!orre_guest_pointer(&window, ORRE_LOCKED_CACHE_BASE, 1));

    LCEnable();
    unsigned char *scratch = orre_guest_pointer(&window, ORRE_LOCKED_CACHE_BASE, ORRE_LOCKED_CACHE_SIZE);
    unsigned char *ram = orre_guest_pointer(&window, 0x80008000, ORRE_LOCKED_CACHE_SIZE);
    void *logical_scratch = (void *)(uintptr_t)ORRE_LOCKED_CACHE_BASE;
    assert(scratch && ram);
    assert((uint32_t)(uintptr_t)scratch == ORRE_LOCKED_CACHE_BASE);
    assert(!orre_guest_pointer(&window, ORRE_LOCKED_CACHE_BASE - 1, 1));
    assert(!orre_guest_pointer(&window, ORRE_LOCKED_CACHE_BASE + ORRE_LOCKED_CACHE_SIZE, 1));
    assert(!orre_guest_pointer(&window, ORRE_LOCKED_CACHE_BASE + ORRE_LOCKED_CACHE_SIZE - 1, 2));
    for (size_t i = 0; i < ORRE_LOCKED_CACHE_SIZE; ++i) ram[i] = (unsigned char)(i / 32 + i);
    assert(LCStoreData(logical_scratch, ram, ORRE_LOCKED_CACHE_SIZE) == 4);
    LCQueueWait(0);
    assert(!LCQueueLength() && !memcmp(scratch, ram, ORRE_LOCKED_CACHE_SIZE));

    memset(ram, 0, ORRE_LOCKED_CACHE_SIZE);
    assert(LCStoreData(ram, scratch, 4096) == 1 && LCStoreData(ram, logical_scratch, 4097) == 2);
    assert(!memcmp(scratch, ram, 4097) && ram[4097] == 0);
    LCEnable();
    assert(scratch[1024] == 32);
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);

    assert(orre_guest_window_open(&window));
    assert(!orre_guest_pointer(&window, ORRE_LOCKED_CACHE_BASE, 1));
    assert(orre_runtime_bind(&runtime, &window, &boot, tick, NULL));
    LCEnable();
    scratch = orre_guest_pointer(&window, ORRE_LOCKED_CACHE_BASE, ORRE_LOCKED_CACHE_SIZE);
    assert(scratch && scratch[1024] == 0);
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}

#include "function_dispatch.h"
#include "runtime_core.h"
#include <assert.h>
#include <stdio.h>

void colo_gsthread_execute(void);
void colo_gsthread_switch(void);
void orre_gc6e01_gapp_dispatch(const void *, uint32_t, const void *);

static OrreGuestWindow window;
static OrreRuntime runtime;
static uint8_t *value;
static uint32_t result;

enum { THREAD = 0x80008400, CONTEXT = 0x80008500, VALUE = 0x80008600,
       ACTIVE_THREAD = 0x8047ac00, ACTIVE_CONTEXT = 0x8047ac20,
       ENTRY = 0x80003100, EXIT = 0x80003104, TASK = 0x80003108, POLL = 0x8000310c };

static uint64_t tick(void *context) {
    (void)context;
    return 0;
}

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
    assert(0);
}

static uint32_t play(uint8_t *destination, uint32_t input) {
    volatile uint32_t local = input ^ UINT32_C(0xb1000000);
    assert(destination == value && local == UINT32_C(0x00234567));
    ++*destination;
    colo_gsthread_switch();
    assert(local == UINT32_C(0x00234567));
    ++*destination;
    colo_gsthread_switch();
    return local;
}

static void finish(uint32_t returned) { result = returned; }

static void task(uint32_t id, uint32_t word) {
    assert(id == 42 && word == VALUE);
    ++*value;
}

static void poll(void) { ++*value; }

int main(void) {
    const OrreDiscBoot boot = {.arena_low = 0x80008000, .arena_high = 0x81000000};
    const OrreFunctionEntry functions[] = {
        {ENTRY, (OrreNativeFunction)play, "play", NULL, "ipi"},
        {EXIT, (OrreNativeFunction)finish, "finish", NULL, "vi"},
        {TASK, (OrreNativeFunction)task, "task", NULL, "vii"},
        {POLL, (OrreNativeFunction)poll, "poll", NULL, "v"}
    };
    OrreDispatchState dispatch = {0};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, tick, NULL));
    assert(orre_dispatch_bind(&dispatch, &window, functions, sizeof functions / sizeof *functions, NULL));
    assert(orre_dispatch_claim_current(&dispatch));
    value = orre_guest_mem1(&window, VALUE, 1);
    uint8_t *context = orre_guest_mem1(&window, CONTEXT, 0x88);
    assert(value && context);
    orre_write_be32(orre_guest_mem1(&window, ACTIVE_THREAD, 4), THREAD);
    orre_write_be32(orre_guest_mem1(&window, ACTIVE_CONTEXT, 4), CONTEXT);
    orre_write_be32(context + 0x0c, VALUE);
    orre_write_be32(context + 0x10, UINT32_C(0xb1234567));
    orre_write_be32(context + 0x84, EXIT);
    colo_gsthread_switch();
    for (unsigned lifetime = 0; lifetime < 2; ++lifetime) {
        orre_write_be32(context + 0x80, ENTRY);
        *value = 0;
        result = 0;
        colo_gsthread_execute();
        const uint32_t resume = orre_read_be32(context + 0x80);
        assert(resume != ENTRY && *value == 1 && !result);
        colo_gsthread_execute();
        assert(resume != orre_read_be32(context + 0x80) && *value == 2 && !result);
        colo_gsthread_execute();
        assert(*value == 2 && result == UINT32_C(0x00234567));
    }
    *value = 0;
    orre_gc6e01_gapp_dispatch(orre_guest_mem1(&window, TASK, 4), 42, value);
    orre_gc6e01_gapp_dispatch((void *)(uintptr_t)POLL, 0, NULL);
    assert(*value == 2);
    assert(orre_dispatch_release_current(&dispatch));
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
    puts("PASS: GC6E01 GS context words, native stack, repeated yield, exit and object reuse");
}

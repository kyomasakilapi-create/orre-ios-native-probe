#include "function_dispatch.h"
#include "runtime_core.h"
#include <assert.h>

void PortGSthread_Create(void *, void *, void *, uint32_t);
void PortGSthread_SetArg(void *, int32_t, uint32_t);
void PortGSthread_Run(void *);
void PortGSthread_SwitchToScheduler(void);
void PortGSthread_Destroy(void *);

static OrreGuestWindow window;
static OrreRuntime runtime;
static void *thread_object;
static uint8_t *expected_pointer;
static uint32_t exited;
static uint32_t stack_address;

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
}

static uint64_t tick(void *context) {
    (void)context;
    return 0;
}

static uint32_t play(uint8_t *data, uint32_t integer) {
    volatile uint32_t local = integer ^ UINT32_C(0xeada1234);
    assert(orre_guest_checked(&window, (const void *)&local, sizeof local, &stack_address));
    assert(stack_address >= ORRE_LOW_BASE && stack_address < ORRE_MEM1_BASE);
    assert(data == expected_pointer && integer == UINT32_C(0xe0000000));
    assert(!orre_runtime_unbind(&runtime));
    *data = 7;
    PortGSthread_SwitchToScheduler();
    assert(local == UINT32_C(0x0ada1234));
    *data = 9;
    return 42;
}

static void finish(uint32_t result) {
    exited = result;
    PortGSthread_Destroy(thread_object);
    PortGSthread_SwitchToScheduler();
    assert(0);
}

int main(void) {
    const OrreDiscBoot boot = {.arena_low=0x80008000, .arena_high=0x81000000};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, tick, NULL));
    thread_object = orre_guest_pointer(&window, 0x80008000, 32);
    expected_pointer = orre_guest_pointer(&window, 0x80008100, 1);
    assert(thread_object && expected_pointer);

    const OrreFunctionEntry functions[] = {{0x80003100, (OrreNativeFunction)play, "play", NULL, "ipi"}};
    const OrreExtraFunction exits[] = {{0x12000000, (OrreNativeFunction)finish, "vi"}};
    const OrreExtraImage image = {.base=ORRE_EXTRA_BASE, .functions=exits, .function_count=1};
    OrreExtraState extra = {0};
    OrreDispatchState dispatch;
    char error[128];
    assert(orre_extra_load(&window, &image, &extra, error, sizeof error));
    assert(orre_dispatch_bind(&dispatch, &window, functions, 1, &extra));
    assert(orre_dispatch_claim_current(&dispatch));

    for (int i = 0; i < 2; ++i) {
        PortGSthread_Create(thread_object, (void *)(uintptr_t)functions[0].address,
                            (void *)(uintptr_t)exits[0].guest, 0x4000);
        uint32_t next = window.low_next;
        PortGSthread_SetArg(thread_object, 0, 0x80008100);
        PortGSthread_SetArg(thread_object, 1, 0xe0000000);
        PortGSthread_Run(thread_object);
        assert(*expected_pointer == 7 && !exited);
        PortGSthread_Run(thread_object);
        assert(*expected_pointer == 9 && exited == 42 && window.low_next == next);
        exited = 0;
        if (!i) {
            PortGSthread_Create(thread_object, (void *)(uintptr_t)functions[0].address,
                                (void *)(uintptr_t)exits[0].guest, 0x4000);
            assert(window.low_next == next);
            PortGSthread_Destroy(thread_object);
        }
    }

    assert(orre_dispatch_release_current(&dispatch));
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}

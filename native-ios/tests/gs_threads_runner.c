#include "function_dispatch.h"
#include "runtime_core.h"
#include <assert.h>

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif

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

static uint32_t play(uint8_t *data, uint32_t integer, uint32_t third, uint32_t fourth,
                     uint32_t fifth, uint32_t sixth, uint8_t *seventh, uint32_t eighth) {
    volatile uint32_t local = integer ^ UINT32_C(0xeada1234);
    assert(orre_guest_checked(&window, (const void *)&local, sizeof local, &stack_address));
    assert(stack_address >= ORRE_LOW_BASE && stack_address < ORRE_MEM1_BASE);
    assert(data == expected_pointer && integer == UINT32_C(0xe0000000));
    assert(third == 3 && fourth == 4 && fifth == 5 && sixth == 6);
    assert(seventh == expected_pointer && eighth == 8);
#if defined(_WIN32)
    const volatile NT_TIB *tib = (const volatile NT_TIB *)NtCurrentTeb();
    const uintptr_t base = (uintptr_t)tib->StackBase;
    const uintptr_t limit = (uintptr_t)tib->StackLimit;
    assert(limit <= (uintptr_t)&local && (uintptr_t)&local < base);
    assert(base - limit == 512 * 1024);
#endif
    assert(!orre_runtime_unbind(&runtime));
    *data = 7;
    PortGSthread_SwitchToScheduler();
    assert(local == UINT32_C(0x0ada1234));
#if defined(_WIN32)
    assert((uintptr_t)tib->StackBase == base && (uintptr_t)tib->StackLimit == limit);
#endif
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

    const OrreFunctionEntry functions[] = {{0x80003100, (OrreNativeFunction)play, "play", NULL, "ipiiiiipi"}};
    const OrreExtraFunction exits[] = {{0x12000000, (OrreNativeFunction)finish, "vi"}};
    const OrreExtraImage image = {.base=ORRE_EXTRA_BASE, .functions=exits, .function_count=1};
    OrreExtraState extra = {0};
    OrreDispatchState dispatch;
    char error[128];
    assert(orre_extra_load(&window, &image, &extra, error, sizeof error));
    assert(orre_dispatch_bind(&dispatch, &window, functions, 1, &extra));
    assert(orre_dispatch_claim_current(&dispatch));

#if defined(_WIN32)
    const volatile NT_TIB *tib = (const volatile NT_TIB *)NtCurrentTeb();
    const void *base = tib->StackBase;
    const void *limit = tib->StackLimit;
#endif
    for (int i = 0; i < 2; ++i) {
        PortGSthread_Create(thread_object, (void *)(uintptr_t)functions[0].address,
                            (void *)(uintptr_t)exits[0].guest, 0x4000);
        uint32_t next = window.low_next;
        PortGSthread_SetArg(thread_object, 0, 0x80008100);
        PortGSthread_SetArg(thread_object, 1, 0xe0000000);
        PortGSthread_SetArg(thread_object, 2, 3);
        PortGSthread_SetArg(thread_object, 3, 4);
        PortGSthread_SetArg(thread_object, 4, 5);
        PortGSthread_SetArg(thread_object, 5, 6);
        PortGSthread_SetArg(thread_object, 6, 0x80008100);
        PortGSthread_SetArg(thread_object, 7, 8);
        PortGSthread_Run(thread_object);
        assert(*expected_pointer == 7 && !exited);
#if defined(_WIN32)
        assert(tib->StackBase == base && tib->StackLimit == limit);
#endif
        PortGSthread_Run(thread_object);
        assert(*expected_pointer == 9 && exited == 42 && window.low_next == next);
#if defined(_WIN32)
        assert(tib->StackBase == base && tib->StackLimit == limit);
#endif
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

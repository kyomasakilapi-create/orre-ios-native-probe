#include "guest_stack.h"
#include "native_thread.h"
#include <stdio.h>
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

typedef struct {
    OrreGuestWindow *window;
    OrreNativeThread **worker;
    HANDLE ready;
    uintptr_t low, high;
    int cancel, valid;
} Probe;

/* 呼出直後のアラインメントとホーム領域を、実際の書き込みで検査する。 */
extern void *orre_win64_check_home(void *argument);
__asm__(".text\n"
        ".globl orre_win64_check_home\n"
        "orre_win64_check_home:\n"
        "mov %rsp, %rax\n"
        "and $15, %eax\n"
        "cmp $8, %eax\n"
        "jne 1f\n"
        "mov %rcx, 8(%rsp)\n"
        "mov %rcx, 16(%rsp)\n"
        "mov %rcx, 24(%rsp)\n"
        "mov %rcx, 32(%rsp)\n"
        "mov 32(%rsp), %rax\n"
        "ret\n"
        "1: xor %eax, %eax\n"
        "ret\n");

static int inside_stack(const Probe *probe) {
    const NT_TIB *tib = (const NT_TIB *)NtCurrentTeb();
    volatile int marker = 0;
    const uintptr_t sp = (uintptr_t)&marker;
    return sp >= probe->low && sp < probe->high && (uintptr_t)tib->StackLimit == probe->low &&
        (uintptr_t)tib->StackBase == probe->high;
}

static void *main_body(void *context) {
    Probe *probe = context;
    void *returned = probe;
    probe->valid = inside_stack(probe) &&
        !orre_guest_stack_call(probe->window, main_body, probe, &returned, NULL, 0) && !returned;
    orre_guest_window_close(probe->window);
    probe->valid &= probe->window->stack != NULL;
    return probe;
}

__declspec(noinline) static void interrupt_worker(Probe *probe) {
    volatile uint64_t active[16] = {196};
    probe->valid &= active[0] == 196;
    orre_native_thread_exit();
}

static void *worker_body(void *context) {
    Probe *probe = context;
    if (WaitForSingleObject(probe->ready, 3000) != WAIT_OBJECT_0) return NULL;
    void *returned = probe;
    OrreNativeThread *self = *probe->worker;
    probe->valid = inside_stack(probe) && !orre_native_thread_join(&self, &returned, NULL, 0) && !returned;
    if (probe->cancel) interrupt_worker(probe);
    return probe;
}

int main(void) {
    char error[512] = {0};
    unsigned checks = 0;
    OrreGuestWindow window = {0};
    void *returned = NULL;
    int success = 0;
    OrreNativeThread *worker = NULL;
    HANDLE ready = NULL;
#define CHECK(condition) do { if (!(condition)) { fprintf(stderr, "Win64 stack:%d %s\n", __LINE__, error); goto done; } ++checks; } while (0)
    CHECK(orre_guest_window_open(&window));
    CHECK((orre_guest_base & UINT32_MAX) == 0 && (uintptr_t)window.stack > UINT32_MAX);
    Probe probe = {.window = &window, .worker = &worker, .low = (uintptr_t)window.stack};
    probe.high = probe.low + ORRE_STACK_SIZE - 2 * ORRE_STACK_GUARD;
    const NT_TIB *tib = (const NT_TIB *)NtCurrentTeb();
    const void *native_limit = tib->StackLimit, *native_base = tib->StackBase;
    CHECK(orre_guest_stack_call(&window, orre_win64_check_home, &probe, &returned, error, sizeof error));
    CHECK(returned == &probe && !window.stack_in_use);
    CHECK(orre_guest_stack_call(&window, main_body, &probe, &returned, error, sizeof error));
    CHECK(probe.valid && returned == &probe && !window.stack_in_use);
    CHECK(tib->StackLimit == native_limit && tib->StackBase == native_base);
    CHECK(!orre_native_thread_start(NULL, worker_body, &probe, &worker, error, sizeof error) && !worker);
    CHECK(!orre_native_thread_join(&worker, &returned, NULL, 0) && !returned);

    ready = CreateEventW(NULL, FALSE, FALSE, NULL);
    CHECK(ready);
    probe.ready = ready;
    for (unsigned attempt = 0; attempt < 3; ++attempt) {
        uint32_t address;
        size_t size;
        probe.cancel = attempt == 1;
        probe.valid = 0;
        CHECK(orre_native_thread_start(&window, worker_body, &probe, &worker, error, sizeof error));
        CHECK(orre_native_thread_stack(worker, &address, &size));
        CHECK(address == ORRE_THREAD_STACK_BASE + ORRE_STACK_GUARD && size == ORRE_THREAD_STACK_SLOT - 2 * ORRE_STACK_GUARD);
        probe.low = orre_guest_base + address;
        probe.high = probe.low + size;
        orre_guest_window_close(&window);
        CHECK(window.reservation && window.thread_stack_leases == 1);
        CHECK(SetEvent(ready));
        CHECK(orre_native_thread_join(&worker, &returned, error, sizeof error));
        CHECK(probe.valid && returned == (probe.cancel ? NULL : &probe));
        CHECK(!worker && !window.thread_stack_leases);
    }
    success = 1;
done:
    if (worker) {
        SetEvent(ready);
        orre_native_thread_join(&worker, &returned, NULL, 0);
    }
    if (ready) CloseHandle(ready);
    orre_guest_window_close(&window);
    if (success) printf("PASS: Win64 guest stack and worker (%u checks)\n", checks);
    return success ? 0 : 1;
#undef CHECK
}

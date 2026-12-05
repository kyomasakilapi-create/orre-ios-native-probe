#include "colosseum_exception.h"
#include "function_dispatch.h"
#include "os_context.h"
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define CHECK(condition) do { if (!(condition)) { \
    fprintf(stderr, "GC6E01 Decrementer例外 %d: %s\n", __LINE__, #condition); return 1; \
} } while (0)

static void *expected_context;
static unsigned calls;
static void handle_decrementer(uint32_t exception, void *context) {
    if (exception != 8 || context != expected_context || orre_read_be32(context) != 0x11223344) abort();
    ++calls;
}

static uint64_t clock_ns(void *context) { return *(const uint64_t *)context; }
static void expect_abort(int number) { _Exit(number == SIGABRT ? 73 : 74); }
void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
    abort();
}

int main(int argc, char **argv) {
    OrreGuestWindow window;
    OrreRuntime runtime;
    OrreDispatchState dispatch;
    OrreFunctionEntry function = {0x800064a0, (OrreNativeFunction)handle_decrementer, "synthetic handler", NULL, "vip"};
    const OrreDiscBoot boot = {.arena_low = 0x80480000, .arena_high = 0x81700000};
    uint64_t clock = 1;
    CHECK(orre_guest_window_open(&window));
    CHECK(orre_runtime_bind(&runtime, &window, &boot, clock_ns, &clock));
    CHECK(orre_dispatch_bind(&dispatch, &window, &function, 1, NULL));
    CHECK(orre_dispatch_claim_current(&dispatch));
    void *guest_handler = orre_guest_mem1(&window, 0x800064a0, 4);
    CHECK(guest_handler);
    if (argc == 2) {
        CHECK(signal(SIGABRT, expect_abort) != SIG_ERR);
        if (!strcmp(argv[1], "--reject-exception")) __OSSetExceptionHandler(0x108, guest_handler);
        if (!strcmp(argv[1], "--reject-type")) {
            function.word_signature = "v";
            __OSSetExceptionHandler(8, guest_handler);
        }
        if (!strcmp(argv[1], "--reject-pointer")) {
            __OSSetExceptionHandler(8, (void *)((uintptr_t)window.reservation + 0x800064a4));
        }
        if (!strcmp(argv[1], "--reject-owner") || !strcmp(argv[1], "--reject-clear-owner")) {
            int clear = !strcmp(argv[1], "--reject-clear-owner");
            CHECK(orre_dispatch_release_current(&dispatch));
            __OSSetExceptionHandler(8, clear ? NULL : guest_handler);
        }
        return 1;
    }
    CHECK(argc == 1);

    unsigned char *slots = orre_guest_mem1(&window, 0x8000301c, 12);
    expected_context = orre_guest_mem1(&window, 0x80400000, ORRE_CONTEXT_SIZE);
    CHECK(slots && expected_context);
    orre_write_be32(slots, 0x11223344);
    orre_write_be32(slots + 8, 0x55667788);
    orre_write_be32(expected_context, 0x11223344);
    CHECK(!orre_gc6e01_dispatch_decrementer(&runtime, expected_context));
    __OSSetExceptionHandler(8, guest_handler);
    CHECK(!memcmp(slots + 4, "\x80\x00\x64\xa0", 4));
    CHECK(orre_read_be32(slots) == 0x11223344 && orre_read_be32(slots + 8) == 0x55667788);
    CHECK(!orre_gc6e01_dispatch_decrementer(&runtime, NULL));
    CHECK(!orre_gc6e01_dispatch_decrementer(&runtime, (const void *)(uintptr_t)0x81fffff8));
    CHECK(!orre_gc6e01_dispatch_decrementer(&runtime, (const void *)(uintptr_t)0x80400001));
    orre_write_be32(slots + 4, 0x800064a4);
    CHECK(!orre_gc6e01_dispatch_decrementer(&runtime, expected_context));
    __OSSetExceptionHandler(8, guest_handler);
    CHECK(orre_gc6e01_dispatch_decrementer(&runtime, expected_context) && calls == 1);
    __OSSetExceptionHandler(8, NULL);
    CHECK(!orre_read_be32(slots + 4) && !orre_gc6e01_dispatch_decrementer(&runtime, expected_context));

    __OSSetExceptionHandler(8, guest_handler);
    CHECK(orre_dispatch_release_current(&dispatch));
    CHECK(!orre_gc6e01_dispatch_decrementer(&runtime, expected_context));
    CHECK(orre_runtime_unbind(&runtime));
    CHECK(!orre_gc6e01_dispatch_decrementer(&runtime, expected_context));
    CHECK(orre_runtime_bind(&runtime, &window, &boot, clock_ns, &clock));
    CHECK(orre_dispatch_claim_current(&dispatch));
    CHECK(orre_read_be32(slots + 4) == 0x800064a0);
    CHECK(!orre_gc6e01_dispatch_decrementer(&runtime, expected_context) && calls == 1);
    CHECK(orre_dispatch_release_current(&dispatch) && orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
    return 0;
}

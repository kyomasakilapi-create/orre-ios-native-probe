#include "runtime_core.h"

#include <assert.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>

void OSInitMessageQueue(void *queue, void *messages, int32_t count);
int32_t OSSendMessage(void *queue, const void *message, int32_t flags);
int32_t OSReceiveMessage(void *queue, void *message, int32_t flags);

static unsigned char *current_queue;
static void *last_wake;
static unsigned waits;

void OSWakeupThread(void *queue) { last_wake = queue; }

void OSSleepThread(void *queue) {
    ++waits;
    if (queue == current_queue) {
        assert(OSReceiveMessage(current_queue, NULL, 0));
    } else {
        assert(queue == current_queue + 8);
        assert(OSSendMessage(current_queue, (void *)(uintptr_t)0x80351234, 0));
    }
}

static uint64_t clock_ns(void *context) { (void)context; return 0; }

static void expected_abort(int signal_number) { (void)signal_number; _Exit(42); }

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
    abort();
}

int main(int argc, char **argv) {
    const OrreDiscBoot boot = {.arena_low = ORRE_MEM1_BASE + 0x4000, .arena_high = ORRE_MEM1_BASE + 0x8000};
    OrreGuestWindow window = {0};
    OrreRuntime runtime = {0};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, clock_ns, NULL));

    const uint32_t message_address = ORRE_MEM1_BASE + 0x4120;
    unsigned char *storage = orre_guest_pointer(&window, message_address - 36, 52);
    assert(storage);
    unsigned char *queue = storage + 4, *messages = queue + 32;
    memset(storage, 0xa5, 52);
    if (argc == 2) {
        void *end = orre_guest_pointer(&window, ORRE_MEM1_BASE + ORRE_MAIN_SIZE - 4, 4);
        assert(end);
        signal(SIGABRT, expected_abort);
        if (!strcmp(argv[1], "unaligned")) OSInitMessageQueue(queue + 1, messages, 3);
        if (!strcmp(argv[1], "short-buffer")) OSInitMessageQueue(queue, end, 2);
        if (!strcmp(argv[1], "zero-capacity")) OSInitMessageQueue(queue, messages, 0);
        if (!strcmp(argv[1], "invalid-state")) {
            OSInitMessageQueue(queue, messages, 3);
            orre_write_be32(queue + 0x1c, 4);
            OSSendMessage(queue, messages, 0);
        }
        return 1;
    }

    OSInitMessageQueue(queue, messages, 3);
    const uint32_t words[] = {0, 0, 0, 0, message_address, 3, 0, 0};
    for (unsigned i = 0; i < sizeof words / sizeof *words; ++i)
        assert(orre_read_be32(queue + i * 4) == words[i]);
    for (unsigned i = 0; i < 16; ++i) assert(messages[i] == 0xa5);
    assert(orre_read_be32(storage) == 0xa5a5a5a5);
    current_queue = queue;
    unsigned char *out = messages + 12;
    assert(!OSReceiveMessage(queue, out, 0) && orre_read_be32(out) == 0xa5a5a5a5 && !waits);
    assert(OSReceiveMessage(queue, out, 1) && orre_read_be32(out) == 0x80351234 && waits == 1);
    assert(last_wake == queue);
    assert(OSSendMessage(queue, messages, 0) && last_wake == queue + 8);
    assert(OSSendMessage(queue, NULL, 0));
    assert(OSSendMessage(queue, (void *)(uintptr_t)0xc0120000, 0));
    assert(!OSSendMessage(queue, NULL, 0) && waits == 1);
    assert(OSSendMessage(queue, (void *)(uintptr_t)7, 1) && waits == 2);
    const uint32_t received[] = {0, 0xc0120000, 7};
    for (unsigned i = 0; i < sizeof received / sizeof *received; ++i)
        assert(OSReceiveMessage(queue, out, 0) && orre_read_be32(out) == received[i]);
    assert(!OSReceiveMessage(queue, out, 0));
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
    return 0;
}

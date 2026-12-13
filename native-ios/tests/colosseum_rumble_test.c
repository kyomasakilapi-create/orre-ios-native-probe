#include "xd_pad.h"

#include <assert.h>
#include <stdlib.h>

void inputUpdateMotors(const void *commands);
void GSinputInit(const void *commands);

typedef struct {
    unsigned calls;
    unsigned enabled;
} MotorOutput;

static void read_pad(void *context, OrrePadSample samples[ORRE_PAD_PORTS], int polling) {
    (void)context;
    (void)samples;
    (void)polling;
}

static void set_motor(void *context, unsigned port, int enabled) {
    MotorOutput *output = context;
    assert(port == output->calls % ORRE_PAD_PORTS);
    output->calls++;
    unsigned bit = 1u << port;
    output->enabled = (output->enabled & ~bit) | (enabled ? bit : 0);
}

OrrePadBackend orre_apple_pad_backend(void) { abort(); } // 試験では合成バックエンドを明示的に結び付ける。

uint64_t orre_host_monotonic_ns(void *context) { (void)context; return 0; }

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    (void)nanoseconds;
    abort();
}

int main(void) {
    const OrreDiscBoot boot = {.arena_low = ORRE_MEM1_BASE + 0x4000, .arena_high = ORRE_MEM1_BASE + 0x8000};
    OrreGuestWindow window = {0};
    OrreRuntime runtime = {0};
    MotorOutput output = {0};
    OrrePadBackend backend = {.context = &output, .read = read_pad, .motor = set_motor};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, orre_host_monotonic_ns, NULL));
    assert(orre_pad_bind(&runtime, &backend));

    unsigned char *commands = orre_guest_pointer(&window, ORRE_MEM1_BASE + 0x4000, ORRE_PAD_PORTS * 4);
    assert(commands);
    for (unsigned port = 0; port < ORRE_PAD_PORTS; ++port) orre_write_be32(commands + port * 4, 2);
    GSinputInit(commands);
    assert(output.calls == 4 && output.enabled == 0);
    orre_write_be32(commands + 0, 1);
    orre_write_be32(commands + 4, 2);
    orre_write_be32(commands + 8, 0x01000000);
    orre_write_be32(commands + 12, 1);
    inputUpdateMotors(commands);
    assert(output.calls == 8 && output.enabled == 0x9);
    orre_write_be32(commands + 0, 2);
    orre_write_be32(commands + 4, 1);
    orre_write_be32(commands + 8, 1);
    orre_write_be32(commands + 12, 0);
    inputUpdateMotors(commands);
    assert(output.calls == 12 && output.enabled == 0x6);
    assert(orre_runtime_unbind(&runtime));

    backend.motor = NULL;
    assert(orre_runtime_bind(&runtime, &window, &boot, orre_host_monotonic_ns, NULL));
    assert(orre_pad_bind(&runtime, &backend));
    inputUpdateMotors(commands);
    assert(output.calls == 12);
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
    return 0;
}

#include "runtime_core.h"
#include <assert.h>
#include <math.h>

void colo_spin(void);
uint8_t colo_frame_wait_mode(uint8_t);

static int32_t test_fps = 60;
int32_t colo_fps(void) { return test_fps; }
uint32_t __cvt_fp2unsigned(float);
int32_t colo_online_floor_status(uint32_t);

typedef struct {
    OrreRuntime *runtime;
    uint32_t seen[4];
    size_t count;
} Fixture;

static uint64_t tick(void *context) {
    (void)context;
    return 0;
}

void orre_host_wait_ns(void *context, uint64_t duration) {
    (void)context;
    (void)duration;
    assert(0);
}

static void record(void *context, int32_t result, uint32_t token) {
    Fixture *f = context;
    assert(result == 0 && !f->runtime->interrupts && f->count < 4);
    f->seen[f->count++] = token;
}

int main(void) {
    OrreGuestWindow window = {0};
    OrreRuntime runtime;
    const OrreDiscBoot boot = {.arena_low = 0x80008000, .arena_high = 0x81000000};
    Fixture fixture = {.runtime = &runtime};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, tick, NULL));

    runtime.interrupts = 0;
    assert(orre_runtime_enqueue(&runtime, record, &fixture, 0, 4));
    assert(orre_runtime_enqueue_completion(&runtime, record, &fixture, 0, 2, 0));
    assert(orre_runtime_enqueue_completion(&runtime, record, &fixture, 0, 1, 1));
    runtime.dsp_resume = (OrreRuntimeEvent){.function=record,.context=&fixture,.token=3};
    runtime.audio_dispatching = 1;
    colo_spin();
    assert(fixture.count == 2 && fixture.seen[0] == 1 && fixture.seen[1] == 2);
    assert(runtime.pending == 1 && !runtime.interrupts && !runtime.polling);
    runtime.audio_dispatching = 0;
    colo_spin();
    assert(fixture.count == 3 && fixture.seen[2] == 3 && runtime.pending == 1 && !runtime.interrupts);
    runtime.interrupts = 1;
    colo_spin();
    assert(fixture.count == 4 && fixture.seen[3] == 4 && runtime.interrupts);

    assert(colo_frame_wait_mode(1) == 0);
    test_fps = 30;
    assert(colo_frame_wait_mode(1) == 1 && colo_frame_wait_mode(0) == 0);

    assert(__cvt_fp2unsigned(-1.0f) == 0 && __cvt_fp2unsigned(NAN) == 0);
    assert(__cvt_fp2unsigned(7.875f) == 7 && __cvt_fp2unsigned(0x1p31f) == UINT32_C(0x80000000));
    assert(__cvt_fp2unsigned(0x1.fffffep31f) == UINT32_C(0xffffff00));
    assert(__cvt_fp2unsigned(0x1p32f) == UINT32_MAX && __cvt_fp2unsigned(INFINITY) == UINT32_MAX);
    assert(colo_online_floor_status(0) == -1 && colo_online_floor_status(0x5f) == -1);

    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}

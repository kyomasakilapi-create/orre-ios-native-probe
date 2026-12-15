#include "video.h"
#include "os_context.h"
#include "os_threads.h"
#include <assert.h>
#include <stdlib.h>

void colo_xd_frame_start(uint32_t, int32_t, uint8_t);
int32_t colo_xd_lock_hold(int32_t);
int32_t colo_vi_whole_frame(void);
uint32_t colo_xd_console_frames(void);
uint32_t colo_console_frame(void);
float colo_xd_frame_time(float);
void colo_xd_frame_whole(float);
uint32_t colo_xd_whole_frame_time(void);
float colo_xd_unlocked_time(int32_t);

static uint64_t now;
static uint32_t callbacks[3], samples;
static int half[3];
static unsigned calls, lifecycle, presented;
static int fast_resume;

static int resume_fast(void *context) {
    (void)context;
    return fast_resume;
}

static void present(void *context, const OrreVideoFrame *frame) {
    (void)context;
    assert(frame->black && frame->retrace == VIGetRetraceCount());
    ++presented;
}

static unsigned frame_lifecycle(void *context) {
    (void)context;
    return lifecycle;
}

static uint64_t tick(void *context) {
    (void)context;
    return now;
}

void orre_host_wait_ns(void *context, uint64_t nanoseconds) {
    (void)context;
    now += nanoseconds;
}

static void after(uint32_t count) {
    assert(calls < 3 && count == VIGetRetraceCount());
    callbacks[calls] = count;
    half[calls++] = colo_vi_is_half_tick();
}

static void sample(void *context) {
    (void)context;
    assert(!colo_vi_is_half_tick());
    ++samples;
}

int main(int argc, char **argv) {
    assert(argc == 2);
    const int fps = atoi(argv[1]);
    const OrreDiscBoot boot = {.arena_low=0x80008000, .arena_high=0x81000000};
    OrreGuestWindow window;
    OrreRuntime runtime;
    OrreDispatchState dispatch;
    const OrreFunctionEntry entry = {0x80003100, (OrreNativeFunction)after, "retrace", NULL, "vi"};
    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, tick, NULL));
    assert(orre_dispatch_bind(&dispatch, &window, &entry, 1, NULL));
    OSSetCurrentContext(orre_guest_pointer(&window, 0x80010000, ORRE_CONTEXT_SIZE));
    void *queue = orre_guest_pointer(&window, 0x80011000, 8);
    void *irq = orre_guest_pointer(&window, 0x80010400, ORRE_CONTEXT_SIZE);
    char error[128];
    OrreThreads *threads = orre_threads_bind(&runtime, &dispatch, orre_guest_pointer(&window, 0x80012000, 0x318),
        orre_guest_pointer(&window, 0x80012400, ORRE_CONTEXT_SIZE), error, sizeof error);
    assert(threads);
    OrreVideo *video = orre_video_bind(&runtime, &dispatch, queue, irq, 0, present, NULL, error, sizeof error);
    assert(video && colo_fps() == fps);
    runtime.pad_sample = sample;
    VISetPostRetraceCallback((void *)(uintptr_t)entry.address);
    unsigned char *mode = orre_guest_pointer(&window, 0x80012800, 0x3c);
    orre_write_be32(mode + 4, (640u << 16) | 480u);
    orre_write_be32(mode + 8, 480u << 16);
    orre_write_be32(mode + 12, 640u);
    orre_write_be32(mode + 16, 480u << 16);
    VIInit();
    VIConfigure(mode);
    VISetBlack(1);
    VIFlush();

    // 原作の描画待ちと同じく、実行可能な別スレッドがない状態でOSYieldThreadを呼ぶ。
    now += 20000000;
    OSYieldThread();
    assert(calls == 1 && presented == 1 && VIGetRetraceCount() == 1);
    colo_xd_frame_start(VIGetRetraceCount(), 1, 1);
    assert(colo_vi_whole_frame() && callbacks[0] == 1 && !half[0] && !colo_vi_is_half_tick());
    assert(colo_xd_console_frames() == (fps == 120 ? 4u : fps == 30 ? 1u : 2u));
    assert(colo_xd_lock_hold(1) == (fps == 30));
    assert(colo_xd_unlocked_time(1) == (fps == 120 ? 1.0f : 2.0f));
    assert(colo_xd_frame_time(fps == 120 ? 0.49f : 0.98f) == (fps == 120 ? 0.5f : 1.0f));
    runtime.xd_resume_fast = resume_fast;
    fast_resume = 1;
    const uint64_t before_host = now;
    const uint64_t before_guest = orre_runtime_ticks(&runtime);
    assert(orre_runtime_wait(&runtime));
    assert(now == before_host && presented == 1 && orre_runtime_ticks(&runtime) > before_guest);
    colo_xd_frame_start(VIGetRetraceCount(), 0, 0);
    colo_xd_frame_whole(1);
    assert(colo_vi_whole_frame() == (fps != 120) && colo_console_frame() == (fps != 120));
    assert(colo_xd_whole_frame_time() == (fps == 120 ? 0u : 1u));
    assert(half[1] == (fps == 120) && callbacks[1] == (fps == 120 ? 1u : 2u));
    fast_resume = 0;
    const uint64_t manual_guest = orre_runtime_ticks(&runtime);
    assert(orre_runtime_wait(&runtime));
    assert(now > before_host && presented == 2 && orre_runtime_ticks(&runtime) > manual_guest);
    assert(calls == 3 && !half[2] && callbacks[2] == (fps == 120 ? 2u : 3u));
    assert(samples == callbacks[2] && VIGetRetraceCount() == callbacks[2]);
    OSDisableInterrupts();
    now += 20000000;
    OSYieldThread();
    assert(calls == 3 && VIGetRetraceCount() == callbacks[2]);
    // Simulate both a frame drawn in the background and a suspension with no frame until return.
    const float step = fps == 120 ? 0.5f : 1.0f;
    runtime.xd_frame_lifecycle = frame_lifecycle;
    runtime.xd_diagnostic_mode = 1;
    lifecycle = 1;
    assert(colo_xd_frame_time(953.0f) == 0.0f);
    colo_xd_frame_whole(953.0f);
    assert(colo_xd_whole_frame_time() == 0 && runtime.xd_frame.game_retraces == 0.0);
    lifecycle = 2;
    assert(colo_xd_frame_time(953.0f) == step);
    colo_xd_frame_whole(953.0f);
    assert(colo_xd_whole_frame_time() == 0 && runtime.xd_frame.game_retraces == step);
    assert(colo_xd_frame_time(step * 2) == step * 2);
    lifecycle = 4;
    assert(colo_xd_frame_time(600.0f) == step);
    assert(runtime.xd_frame.game_retraces == step * 4);
    // A runnable guest keeps polling, so there is no idle wait to advance its deadlines.
    VISetPostRetraceCallback(NULL);
    OSEnableInterrupts();
    const uint32_t busy_retraces = VIGetRetraceCount();
    const unsigned busy_presented = presented;
    fast_resume = 1;
    const uint64_t busy_start = orre_runtime_ticks(&runtime);
    for (unsigned ms = 0; ms < 1000; ++ms) {
        now += 1000000;
        orre_runtime_poll(&runtime);
    }
    assert(orre_runtime_ticks(&runtime) - busy_start == 6 * UINT64_C(40500000));
    assert(VIGetRetraceCount() - busy_retraces >= 300);
    assert(presented == busy_presented && (uint32_t)orre_xd_resume_clock_events() == 1);
    fast_resume = 0;
    const uint64_t regular_start = orre_runtime_ticks(&runtime);
    assert(regular_start == busy_start + 6 * UINT64_C(40500000));
    now += 1000000;
    assert(orre_runtime_ticks(&runtime) - regular_start == 40500);
    assert(orre_video_shutdown(video) && orre_threads_shutdown(threads, error, sizeof error) && orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}

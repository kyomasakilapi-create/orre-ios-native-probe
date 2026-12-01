#include "video.h"
#include <math.h>
#include <stdlib.h>

static OrreXdFrameTiming *timing(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    return &runtime->xd_frame;
}

void colo_xd_frame_start(uint32_t vsync, int32_t rate, uint8_t active) {
    OrreXdFrameTiming *frame = timing();
    frame->previous_vsync = frame->vsync;
    frame->vsync = vsync;
    frame->retrace = VIGetRetraceCount();
    frame->console_step = active == 1 && rate > 0 ? (uint32_t)rate + 1 : 1;
}

static int drawing_continues(const OrreXdFrameTiming *frame) {
    return VIGetRetraceCount() - frame->retrace <= frame->console_step;
}

uint32_t colo_xd_console_frames(void) {
    const OrreXdFrameTiming *frame = timing();
    // 現行のiOS描画は再走査1回につき描画1回。原作の待機間隔に換算する。
    return frame->console_step > 1 && drawing_continues(frame) ? frame->console_step : 1;
}

float colo_xd_frame_part(void) {
    return 1.0f / (float)colo_xd_console_frames();
}

uint32_t colo_console_frame(void) {
    const OrreXdFrameTiming *frame = timing();
    const uint32_t step = frame->console_step;
    return step < 2 || frame->vsync / step != frame->previous_vsync / step || !drawing_continues(frame);
}

float colo_xd_frame_time(float retraces) {
    OrreXdFrameTiming *frame = timing();
    if (!isfinite(retraces)) return 0;
    const float measured = retraces + frame->carry;
    float rounded = floorf(measured + 0.5f);
    if (rounded < 1.0f && retraces >= 0.5f) rounded = 1.0f;
    if (rounded < 0.0f) rounded = 0.0f;
    frame->carry = fmaxf(-0.5f, fminf(0.5f, measured - rounded));
    return rounded;
}

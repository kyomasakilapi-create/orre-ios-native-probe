#include "video.h"
#include <math.h>
#include <stdlib.h>
#ifdef ORRE_XD_BATTLE_SPEED
#include "xd_battle_clock.h"
#endif
#ifdef ORRE_XD_ASSET_PACKS
void colo_xd_packs_frame(void);
#endif

static OrreXdFrameTiming *timing(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    return &runtime->xd_frame;
}

void colo_xd_frame_start(uint32_t vsync, int32_t rate, uint8_t active) {
    OrreXdFrameTiming *frame = timing();
    frame->between_retraces = colo_fps() == 120 && frame->console_step && frame->vsync == vsync;
    frame->previous_vsync = frame->vsync;
    frame->vsync = vsync;
    frame->retrace = VIGetRetraceCount();
    frame->console_step = active == 1 && rate > 0 ? (uint32_t)rate + 1 : 1;
    frame->frame_length = frame->measured_length > 0 ? frame->measured_length : (colo_fps() == 120 ? 0.5f : 1.0f);
#ifdef ORRE_XD_ASSET_PACKS
    if (!frame->between_retraces) colo_xd_packs_frame();
#endif
#ifdef ORRE_XD_BATTLE_SPEED
    orre_battle_clock_frame();
#endif
}

int32_t colo_xd_lock_hold(int32_t rate) {
    return colo_fps() == 30 ? rate : 0;
}

int32_t colo_vi_whole_frame(void) {
    return !timing()->between_retraces;
}

float colo_vi_frame_share(void) {
    const float duration = timing()->frame_length;
    return duration > 0 && duration < 1.0f ? duration : 1.0f;
}

static int drawing_continues(const OrreXdFrameTiming *frame) {
    return VIGetRetraceCount() - frame->retrace <= frame->console_step;
}

uint32_t colo_xd_console_frames(void) {
    const OrreXdFrameTiming *frame = timing();
    if (!frame->console_step || !drawing_continues(frame)) return 1;
    if (colo_fps() == 120) {
        float measured = floorf((float)frame->console_step / frame->frame_length + 0.5f);
        return measured >= 1 && measured < (float)UINT32_MAX ? (uint32_t)measured : 1;
    }
    return colo_fps() == 30 ? 1 : frame->console_step;
}

float colo_xd_frame_part(void) {
    return 1.0f / (float)colo_xd_console_frames();
}

uint32_t colo_console_frame(void) {
    const OrreXdFrameTiming *frame = timing();
    const uint32_t step = frame->console_step;
    if (!step || !drawing_continues(frame)) return 1;
    if (colo_fps() == 120 && frame->between_retraces) return 0;
    return step < 2 || frame->vsync / step != frame->previous_vsync / step;
}

float colo_xd_frame_time(float retraces) {
    OrreXdFrameTiming *frame = timing();
    if (!isfinite(retraces)) return 0;
    const float step = colo_fps() == 120 ? 0.5f : 1.0f;
    const float measured = retraces + frame->carry;
    float rounded = (float)(step * floor((double)measured / step + 0.5));
    if (rounded < step && retraces >= step * 0.5f) rounded = step;
    if (rounded < 0.0f) rounded = 0.0f;
    frame->carry = fmaxf(-0.5f * step, fminf(0.5f * step, measured - rounded));
    frame->measured_length = rounded;
    if (orre_runtime_current()->xd_diagnostic_mode) frame->game_retraces += rounded;
    return rounded;
}

void colo_xd_frame_whole(float elapsed) {
    OrreXdFrameTiming *frame = timing();
    uint32_t delta = elapsed > 0 ? frame->vsync - frame->previous_vsync : 0;
    frame->whole_retraces = delta > 60 ? 60 : delta;
}

uint32_t colo_xd_whole_frame_time(void) {
    return timing()->whole_retraces;
}

float colo_xd_unlocked_time(int32_t rate) {
    float frame = (float)((uint32_t)rate + 1);
    if (colo_fps() < 120) return frame;
    const float duration = timing()->frame_length;
    return frame * (duration > 0 ? fminf(duration, 1.0f) : 0.5f);
}

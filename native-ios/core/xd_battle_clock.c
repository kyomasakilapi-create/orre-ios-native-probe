#include "xd_battle_clock.h"
#include "video.h"
#include <math.h>
#include <stdlib.h>
#include <strings.h>

extern volatile int colo_battle_tenths;
volatile int colo_fast_forward;
int orre_gs_entry_active(uint32_t entry);
uint16_t wazaSequenceSysGetActiveWazaNum(void);
void colo_battle_speed_frame(void);
void colo_battle_anim(uint32_t kind);

uint32_t colo_retrace_count(void) {
    return VIGetRetraceCount();
}

int colo_clock_tenths(void) {
    const char *value = getenv("COLO_FAST_FORWARD_SPEED");
    double factor = value ? strtod(value, NULL) : 4.0;
    if (!isfinite(factor) || factor < 1.0 || factor > 32.0) factor = 4.0;
    int fast = (int)(factor * 10.0 + 0.5);
    int battle = colo_battle_tenths;
    return colo_fast_forward && fast > battle ? fast : battle;
}

void orre_battle_clock_input(OrrePadSample *primary) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    OrreXdFrameTiming *frame = &runtime->xd_frame;
    const char *mode = getenv("COLO_FAST_FORWARD");
    int toggle = mode && !strcasecmp(mode, "toggle");
    int held = primary->connected && (primary->buttons & 0x0060) == 0x0060;
    if (toggle && held && !frame->fast_forward_held) frame->fast_forward_latched = !frame->fast_forward_latched;
    frame->fast_forward_held = held;
    colo_fast_forward = toggle ? frame->fast_forward_latched : held;
    if (held) {
        primary->buttons &= (uint16_t)~0x0060u;
        primary->left = primary->right = 0;
    }
}

void orre_battle_clock_frame(void) {
    // 固定版の fightMain が生存中の演出だけを、戦闘用の高速化へ渡す。
    if (orre_gs_entry_active(0x801eefc4) && wazaSequenceSysGetActiveWazaNum()) colo_battle_anim(1);
    colo_battle_speed_frame();
}

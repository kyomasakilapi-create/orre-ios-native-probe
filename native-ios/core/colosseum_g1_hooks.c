#include "runtime_core.h"
#include <stdio.h>

float colo_frame_step_at(void *caller, uint32_t retraces) {
    (void)caller;
    // GC6E01 uses the original VI cadence. The port's per-callsite fractional
    // rates are for its unlocked-rendering mode.
    return (float)retraces;
}

void colo_msgctrl_check(uint32_t control, uint32_t callback, uint32_t mode, uint32_t result) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !runtime->xd_diagnostic_mode || mode != 1 || !result ||
        orre_guest_pointer(runtime->window, result, 1) || !orre_xd_reserve_fault_log()) return;
    char message[128];
    snprintf(message, sizeof message, "GC6E01 文章制御の挿入先を確認できません。制御=%u 関数=%08x 返却=%08x",
             control, callback, result);
    orre_xd_startup_diagnostic(message);
}

uint32_t colo_pack_cry_fx(uint32_t effect) {
    // With no replacement-cry package loaded, the fixed port uses the
    // original MusyX effect ID.
    return effect & UINT32_C(0xffff);
}

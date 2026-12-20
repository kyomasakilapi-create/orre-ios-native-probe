#include "runtime_core.h"
#include <stdio.h>
#if defined(_WIN32)
#include <windows.h>
#else
#include <sched.h>
#endif

float colo_frame_step_at(void *caller, uint32_t retraces) {
    (void)caller;
    // GC6E01 uses the original VI cadence. The port's per-callsite fractional
    // rates are for its unlocked-rendering mode.
    return (float)retraces;
}

float colo_frame_half_step(void) {
    // The fixed GC6E01 session uses original VI retraces. The port supplies
    // a fractional step here only when its 120 Hz update mode is active.
    return 0.0f;
}

void orre_gc6e01_title_menu_requested(void) {
    orre_xd_startup_diagnostic("GC6E01 タイトルメニュー0xAA 開始要求。");
}

void orre_gc6e01_title_menu_result(int32_t result) {
    char message[96];
    snprintf(message, sizeof message, "GC6E01 タイトルメニュー0xAA 選択処理から復帰（結果 %d）。", result);
    orre_xd_startup_diagnostic(message);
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

uint32_t __cvt_fp2unsigned(float value) {
    if (!(value > 0.0f)) return 0;
    if (value >= 0x1p32f) return UINT32_MAX;
    return (uint32_t)value;
}

/* GC6E01 uses the retail Generation III tables and the original offline RNG.
 * These are the stock results of the fixed port without a mechanics or network package. */
int colo_gen4_rules(void) { return 0; }

void *colo_gen4_item_row(uint16_t number) {
    (void)number;
    return NULL;
}

int32_t colo_online_rand(void) { return -1; }

int32_t colo_online_floor_status(uint32_t field) {
    (void)field;
    return -1;
}

void colo_spin(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) return;
    orre_runtime_poll_completions(runtime);
    orre_runtime_poll(runtime);
#if defined(_WIN32)
    SwitchToThread();
#else
    sched_yield();
#endif
}

#include "runtime_core.h"
#include <math.h>
#include <stdio.h>

uint32_t orre_xd_field_ready(void) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    return save && save->ready ? save->ready(save->context) : 0;
}

static uint32_t field_hash(uint32_t hash, const uint8_t *bytes, size_t count) {
    for (size_t i = 0; i < count; ++i) hash = (hash ^ bytes[i]) * UINT32_C(16777619);
    return hash;
}

uint32_t orre_xd_field_money(const void *data) {
    // Fixed retail Hero::pokedoru, stored in the same guest byte order in live and slot data.
    return orre_read_be32((const uint8_t *)data + 0x140 + 0x8e4);
}

void orre_xd_field_observe(const void *snapshot, const void *live, uint32_t floor, uint32_t seed,
                           uint32_t party, float x, float y, float z, float yaw) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    if (!save) return;
    const uint8_t *data = orre_guest_checked(runtime->window, live, ORRE_XD_FIELD_SAVE_BYTES, NULL);
    if (!data || !isfinite(x) || !isfinite(y) || !isfinite(z) || !isfinite(yaw)) {
        if (runtime->xd_field_phase == ORRE_FIELD_ENTRY) {
            orre_xd_startup_diagnostic("その場セーブ　再入場後の座標または状態を読み取れません。");
            orre_xd_field_status(ORRE_FIELD_INVALID);
        } else if (save->captured) save->captured(save->context, NULL, NULL);
        return;
    }
    const uint32_t basis = UINT32_C(2166136261);
    const uint8_t *hero = data + 0x140;
    uint32_t items = field_hash(basis, hero + 0x4c8, 0x418);
    items = field_hash(items, hero + 0x8fa, 40);
    const OrreXdFieldState state = {floor, seed, party, items, field_hash(basis, data + 0x10790, 0x6a0),
                                   x, y, z, yaw, orre_xd_field_money(data)};
    if (snapshot && save->captured) {
        const void *checked = orre_guest_checked(runtime->window, snapshot, ORRE_XD_FIELD_SAVE_BYTES, NULL);
        save->captured(save->context, checked, &state);
    } else if (runtime->xd_field_phase == ORRE_FIELD_ENTRY && save->verified) {
        runtime->xd_field_phase = 0;
        save->verified(save->context, &state);
    }
}

uint32_t orre_xd_field_load(void *data) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    if (!save || !save->load) return 0;
    if (!data) return save->load(save->context, NULL);
    if (runtime->xd_field_phase != ORRE_FIELD_MENU) return 0;
    data = orre_guest_checked(runtime->window, data, ORRE_XD_FIELD_SAVE_BYTES, NULL);
    const uint32_t floor = data ? save->load(save->context, data) : 0;
    if (floor) {
        runtime->xd_field_phase = ORRE_FIELD_HANDOFF;
        if (save->progress) save->progress(save->context, ORRE_FIELD_HANDOFF);
        orre_xd_startup_diagnostic("その場セーブ HANDOFF 受理｜枠を作業メモリーへコピー完了");
    }
    return floor;
}

uint32_t orre_xd_field_pending(void) {
    return orre_xd_field_load(NULL) != 0;
}

uint32_t orre_xd_field_resume_auto(uint32_t event, uint32_t stage) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    return save && save->automatic ? save->automatic(save->context, event, stage) : 0;
}

uint32_t orre_xd_resume_auto_event(OrreXdResumeAuto *state, uint32_t event, uint32_t stage, uint64_t now) {
    if (event == ORRE_RESUME_MANUAL_AT_STAGE) return state->manual && state->stage == stage;
    if (state->manual || stage >= ORRE_RESUME_STAGE_COUNT) return 0;
    if (now - state->advanced_ns >= UINT64_C(15000000000)) return 0;
    if (event == ORRE_RESUME_ENABLED) return state->stage == stage;
    if (event == ORRE_RESUME_PROGRESS) {
        if (stage <= state->stage) return 0;
        *state = (OrreXdResumeAuto){.advanced_ns = now, .stage = stage};
        return 1;
    }
    if (stage != state->stage) return 0;
    if (event == ORRE_RESUME_ACCEPT_A) {
        if (!state->awaiting_accept) return 0;
        state->awaiting_accept = 0;
        return state->attempts;
    }
    if (event != ORRE_RESUME_PRESS_A || state->attempts >= 4 ||
        (state->attempts && now - state->pressed_ns < UINT64_C(750000000))) return 0;
    state->pressed_ns = now;
    state->awaiting_accept = 1;
    return ++state->attempts;
}

int orre_xd_resume_auto_expire(OrreXdResumeAuto *state, uint64_t now) {
    if (state->manual || now - state->advanced_ns < UINT64_C(15000000000)) return 0;
    state->manual = 1;
    return 1;
}

void orre_xd_field_card_event(int completed, int result) {
    if (!orre_xd_field_pending()) return;
    if (!completed || result != -1)
        orre_xd_field_resume_auto(ORRE_RESUME_PROGRESS, completed ? ORRE_RESUME_CARD_RETURN : ORRE_RESUME_CARD);
    if (!completed) {
        orre_xd_startup_diagnostic("その場セーブ｜原作のカード読込を問い合わせ");
        return;
    }
    char report[92];
    snprintf(report, sizeof report, "その場セーブ｜原作のカード処理から復帰（結果 %d）", result);
    orre_xd_startup_diagnostic(report);
}

void orre_xd_field_card_prompt(int kind) {
    if (!orre_xd_field_pending()) return;
    char report[112];
    snprintf(report, sizeof report, "その場セーブ｜カード処理の画面を要求（メッセージ種別 %d）", kind);
    orre_xd_startup_diagnostic(report);
}

static const OrreXdFieldState *expected_state(void) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    return save && save->expected ? save->expected(save->context) : NULL;
}

uint32_t orre_xd_field_seed(void) {
    const OrreXdFieldState *state = expected_state();
    return state ? state->seed : 0;
}

float orre_xd_field_pose(uint32_t axis) {
    const OrreXdFieldState *state = expected_state();
    if (!state || axis > 3) return 0;
    const float pose[] = {state->x, state->y, state->z, state->yaw};
    return pose[axis];
}

uint32_t orre_xd_field_phase(uint32_t phase) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) return 0;
    if (phase && orre_xd_field_pending() &&
        (phase == ORRE_FIELD_TITLE || (phase != ORRE_FIELD_HANDOFF && phase <= ORRE_FIELD_ENTRY &&
                                      phase == runtime->xd_field_phase + 1))) {
        runtime->xd_field_phase = phase;
        const OrreXdFieldSave *save = runtime->xd_field_save;
        if (save && save->progress) save->progress(save->context, phase);
        static const char *const accepted[] = {NULL, "その場セーブ TITLE 受理", "その場セーブ CARD 受理",
            "その場セーブ MENU 受理", NULL, "その場セーブ ENTRY 受理｜操作可能時点で照合"};
        orre_xd_startup_diagnostic(accepted[phase]);
    }
    return runtime->xd_field_phase;
}

void orre_xd_field_status(uint32_t status) {
    OrreRuntime *runtime = orre_runtime_current();
    const OrreXdFieldSave *save = runtime ? runtime->xd_field_save : NULL;
    if (runtime) runtime->xd_field_phase = 0;
    if (save && save->status) save->status(save->context, status);
}

void orre_xd_field_new_game(void) {
    if (orre_xd_field_pending()) orre_xd_field_status(ORRE_FIELD_NEW_GAME);
}

uint32_t orre_xd_field_differences(const OrreXdFieldState *saved, const OrreXdFieldState *actual) {
    uint32_t result = 0;
    if (saved->floor != actual->floor) result |= ORRE_FIELD_MAP;
    if (!(fabsf(saved->x - actual->x) <= 0.03125f && fabsf(saved->y - actual->y) <= 0.03125f &&
          fabsf(saved->z - actual->z) <= 0.03125f)) result |= ORRE_FIELD_POSITION;
    if (!(fabsf(remainderf(saved->yaw - actual->yaw, 6.283185307f)) <= 0.002f)) result |= ORRE_FIELD_YAW;
    if (saved->party != actual->party) result |= ORRE_FIELD_PARTY;
    if (saved->items != actual->items) result |= ORRE_FIELD_ITEMS;
    if (saved->flags != actual->flags) result |= ORRE_FIELD_FLAGS;
    if (saved->seed != actual->seed) result |= ORRE_FIELD_RNG;
    if (saved->money != actual->money) result |= ORRE_FIELD_MONEY;
    return result;
}

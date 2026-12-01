#include "extra_image.h"
#include <stdio.h>
#include <string.h>

static int fail(char *error, size_t size, const char *message) {
    snprintf(error, size, "%s", message); return 0;
}
static int active(const OrreExtraState *state) {
    return state && state->image && state->window && state->window->extra && state->phase > 0 &&
           state->generation == state->window->generation &&
           orre_guest_base == (uint64_t)(uintptr_t)state->window->reservation;
}
int orre_extra_load(OrreGuestWindow *window, const OrreExtraImage *image, OrreExtraState *state, char *error, size_t capacity) {
    if (!state || state->phase || !window || !image || !window->extra ||
        orre_guest_base != (uint64_t)(uintptr_t)window->reservation)
        return fail(error, capacity, "追加データの配置先または状態が不正です");
    if (image->base != ORRE_EXTRA_BASE || image->size > ORRE_EXTRA_SIZE || (image->size && !image->data) ||
        image->function_count > 0x40000 || (image->function_count && !image->functions) ||
        image->constructor_count > 0x10000 || (image->constructor_count && !image->constructors))
        return fail(error, capacity, "追加データの領域または登録表が不正です");
    for (size_t i = 0; i < image->function_count; ++i) {
        const OrreExtraFunction *entry = image->functions + i;
        if (!entry->native || entry->guest < 0x12000000 || entry->guest >= 0x12100000 || (entry->guest & 3) ||
            (i && image->functions[i - 1].guest >= entry->guest))
            return fail(error, capacity, "追加関数のID順序・範囲・実体が不正です");
    }
    for (size_t i = 0; i < image->constructor_count; ++i)
        if (!image->constructors[i]) return fail(error, capacity, "初期化関数の実体がありません");
    memset(window->extra, 0, ORRE_EXTRA_SIZE);
    if (image->size) memcpy(window->extra, image->data, image->size);
    state->image = image; state->window = window; state->phase = 1;
    state->generation = window->generation;
    return 1;
}
int orre_extra_initialize(OrreExtraState *state, char *error, size_t capacity) {
    if (!active(state) || state->phase != 1) return fail(error, capacity, "追加データの初期化は配置後に1回だけ実行できます");
    /* 再入しても二重実行しない。初期化関数の異常を成功扱いする回復処理は置かない。 */
    state->phase = 2;
    for (size_t i = 0; i < state->image->constructor_count; ++i) state->image->constructors[i]();
    return 1;
}
static const OrreExtraFunction *function_at(const OrreExtraState *state, uint32_t guest) {
    if (!active(state)) return NULL;
    size_t low = 0, high = state->image->function_count;
    while (low < high) {
        size_t middle = low + (high - low) / 2;
        if (state->image->functions[middle].guest < guest) low = middle + 1;
        else high = middle;
    }
    return low < state->image->function_count && state->image->functions[low].guest == guest ?
           state->image->functions + low : NULL;
}

OrreNativeFunction orre_extra_lookup(const OrreExtraState *state, uint32_t guest) {
    const OrreExtraFunction *function = function_at(state, guest);
    return function ? function->native : NULL;
}

const char *orre_extra_word_signature(const OrreExtraState *state, uint32_t guest) {
    const OrreExtraFunction *function = function_at(state, guest);
    return function ? function->word_signature : NULL;
}

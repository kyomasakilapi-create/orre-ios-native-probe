#include "runtime_core.h"
#include <stdlib.h>

uint32_t HSD_Rand(void);

static int32_t draw_from_session(OrreRuntime *runtime, OrreBattleRandomStream stream) {
    if (!runtime || !runtime->battle_random_draw) return -1;
    int32_t result = runtime->battle_random_draw(runtime->battle_random_context, stream);
    if (result < -1 || result > UINT16_MAX) abort();
    return result;
}

void orre_battle_set_random_source(OrreBattleRandomDraw draw, void *context) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    runtime->battle_random_draw = draw;
    runtime->battle_random_context = context;
}

uint32_t colo_fight_HSD_Rand(void) {
    OrreRuntime *runtime = orre_runtime_current();
    int32_t result = draw_from_session(runtime, ORRE_BATTLE_RANDOM_COOP);
    if (result < 0) result = draw_from_session(runtime, ORRE_BATTLE_RANDOM_VERSUS);
    if (result >= 0) return (uint32_t)result;
    if (!runtime || !runtime->battle_seed_active) return HSD_Rand();
    runtime->battle_seed = runtime->battle_seed * 214013u + 2531011u;
    return runtime->battle_seed >> 16;
}

int32_t colo_online_team_rand(void) {
    return draw_from_session(orre_runtime_current(), ORRE_BATTLE_RANDOM_TEAM_BUILD);
}

void colo_fight_rand_seed(uint32_t seed) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    runtime->battle_seed = seed;
    runtime->battle_seed_active = 1;
}

void colo_fight_rand_off(void) {
    OrreRuntime *runtime = orre_runtime_current();
    if (runtime) runtime->battle_seed_active = 0;
}

uint32_t colo_fight_rand_state(void) {
    OrreRuntime *runtime = orre_runtime_current();
    return runtime && runtime->battle_seed_active ? runtime->battle_seed : 0;
}

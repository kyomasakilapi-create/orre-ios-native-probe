#include "runtime_core.h"
#include <assert.h>

static unsigned original_draws;

static uint64_t test_clock(void *context) { (void)context; return 0; }
void orre_host_wait_ns(void *context, uint64_t ns) { (void)context; (void)ns; }

uint32_t HSD_Rand(void) {
    ++original_draws;
    int32_t team_draw = colo_online_team_rand();
    return team_draw < 0 ? 0x79ab : (uint32_t)team_draw;
}

typedef struct {
    int32_t values[3];
    unsigned calls[3];
} Session;

static int32_t session_draw(void *context, OrreBattleRandomStream stream) {
    Session *session = context;
    ++session->calls[stream];
    return session->values[stream];
}

int main(void) {
    OrreGuestWindow window = {0};
    OrreRuntime runtime;
    const OrreDiscBoot boot = {.arena_low = 0x80008000, .arena_high = 0x81000000};
    Session session = {.values = {0, 0x5fa0, 0xbe11}};

    assert(orre_guest_window_open(&window));
    assert(orre_runtime_bind(&runtime, &window, &boot, test_clock, NULL));
    assert(colo_fight_HSD_Rand() == 0x79ab && original_draws == 1);
    colo_fight_rand_seed(1);
    assert(colo_fight_HSD_Rand() == 41);
    assert(colo_fight_rand_state() == 2745024 && original_draws == 1);

    orre_battle_set_random_source(session_draw, &session);
    assert(colo_fight_HSD_Rand() == 0 && session.calls[ORRE_BATTLE_RANDOM_VERSUS] == 0);
    session.values[ORRE_BATTLE_RANDOM_COOP] = -1;
    assert(colo_fight_HSD_Rand() == 0x5fa0 && session.calls[ORRE_BATTLE_RANDOM_VERSUS] == 1);
    assert(colo_fight_rand_state() == 2745024 && original_draws == 1);
    assert(HSD_Rand() == 0xbe11 && session.calls[ORRE_BATTLE_RANDOM_TEAM_BUILD] == 1);
    session.values[ORRE_BATTLE_RANDOM_VERSUS] = -1;
    assert(colo_fight_HSD_Rand() == 0xc823 && original_draws == 2);
    colo_fight_rand_off();
    assert(colo_fight_HSD_Rand() == 0xbe11 && colo_fight_rand_state() == 0 && original_draws == 3);

    colo_fight_rand_seed(9);
    assert(orre_runtime_unbind(&runtime));
    assert(orre_runtime_bind(&runtime, &window, &boot, test_clock, NULL));
    assert(colo_fight_rand_state() == 0 && colo_online_team_rand() == -1);
    assert(colo_fight_HSD_Rand() == 0x79ab && original_draws == 4);
    assert(orre_runtime_unbind(&runtime));
    orre_guest_window_close(&window);
}

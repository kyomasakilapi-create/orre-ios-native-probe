#include "runtime_core.h"
#include <stdlib.h>

uint32_t orre_upstream_exp_all_gain(uint32_t game, uint32_t each, int32_t battled,
                                    uint32_t held, int32_t pass, int32_t slot, uint32_t pokemon);
int32_t orre_upstream_exp_all_note(uint32_t pokemon, uint32_t gain, int32_t pass);

static uint32_t guest_pokemon(const void *pokemon) {
    if (!pokemon) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pokemon, 1, &address) ||
        address < ORRE_MEM1_BASE || address >= ORRE_MEM1_BASE + ORRE_MEM1_SIZE) abort();
    return address;
}

uint32_t colo_exp_all_gain(uint32_t game, uint32_t each, int32_t battled,
                           uint32_t held, int32_t pass, int32_t slot, const void *pokemon) {
    return orre_upstream_exp_all_gain(game, each, battled, held, pass, slot, guest_pokemon(pokemon));
}

int32_t colo_exp_all_note(const void *pokemon, uint32_t gain, int32_t pass) {
    return orre_upstream_exp_all_note(guest_pokemon(pokemon), gain, pass);
}

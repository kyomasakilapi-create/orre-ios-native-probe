#include "runtime_core.h"
#include <stdlib.h>

static uint32_t battler_address(const void *battler) {
    if (!battler) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, battler, 1, &address)) abort();
    return address;
}

void orre_rules_colo_gen4_switched_in(uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_loafs(uint32_t, int32_t);
uint32_t orre_rules_colo_gen4_move_unusable(uint32_t, uint16_t, uint32_t, uint32_t);
uint32_t orre_rules_colo_mechanics_special_defense(uint32_t, uint32_t, uint32_t);

void colo_gen4_switched_in(void *battler, uint32_t mode) {
    orre_rules_colo_gen4_switched_in(battler_address(battler), mode);
}

int32_t colo_gen4_loafs(void *battler, int32_t game) {
    return orre_rules_colo_gen4_loafs(battler_address(battler), game);
}

uint32_t colo_gen4_move_unusable(void *battler, uint16_t move, uint32_t game, uint32_t mask) {
    return orre_rules_colo_gen4_move_unusable(battler_address(battler), move, game, mask);
}

uint32_t colo_mechanics_special_defense(void *battler, uint32_t weather, uint32_t value) {
    return orre_rules_colo_mechanics_special_defense(battler_address(battler), weather, value);
}

uint32_t wazaCheckDarkWaza(uint16_t);
uint8_t waza_GetZokuseiKindData(uint16_t);
uint8_t zokuseiBiosGetWazaKind(uint16_t);
uint8_t fightOutPokemonIsZokuseiDataId(void *, uint16_t);

uint32_t orre_rules_wazaCheckDarkWaza(uint32_t move) { return wazaCheckDarkWaza((uint16_t)move); }
uint8_t orre_rules_waza_GetZokuseiKindData(uint32_t move) { return waza_GetZokuseiKindData((uint16_t)move); }
uint8_t orre_rules_zokuseiBiosGetWazaKind(uint32_t type) { return zokuseiBiosGetWazaKind((uint16_t)type); }

uint8_t orre_rules_fightOutPokemonIsZokuseiDataId(uint32_t address, uint32_t type) {
    OrreRuntime *runtime = orre_runtime_current();
    void *battler = runtime ? orre_guest_pointer(runtime->window, address, 1) : NULL;
    if (!battler) abort();
    return fightOutPokemonIsZokuseiDataId(battler, (uint16_t)type);
}

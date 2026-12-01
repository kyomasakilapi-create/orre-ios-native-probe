#include "runtime_core.h"
#include <stdlib.h>

void *orre_rules_online_memory(uint32_t address);
void orre_rules_player_choose(uint32_t model);
void colo_xd_player_created(int32_t new_game);
uint32_t orre_rules_trainer_sequence(int32_t slot, uint32_t id);
uint32_t orre_rules_trainer_model(uint32_t index, uint32_t group, uint32_t resource);
int32_t orre_rules_winMsgOpen(uint32_t type, uint32_t message, uint32_t a, uint32_t b);

uint8_t GSsndPlayNow(uint32_t id);
void *menuDataBiosGetPtr(int32_t id);
void *menuSeBiosGetPtr(int32_t id);
uint16_t menuSeBiosGetSndId(void *table, uint8_t event);
int32_t menuModelLoad(void *model, int32_t id);
int32_t menuModelSetMotion(void *model, int32_t motion);
int8_t menuSubOpenYesNo(uint8_t type, int16_t x, int16_t y, int32_t initial);
void menuSubDrawTile(int32_t layer, int32_t x, int32_t y, int32_t w, int32_t h, void *color);
void *windowGetKeyInfo(void);
void winMsgClose(_Bool flag);
void *Sequence_LoadTrainer(uint16_t id);
void Sequence_SetVisibility(void *sequence, _Bool visible);

static uint32_t address_of(const void *pointer, size_t length) {
    if (!pointer) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pointer, length, &address)) abort();
    return address;
}

void colo_xd_player_choose(void *model) { orre_rules_player_choose(address_of(model, 1)); }

void orre_rules_player_save_created(const void *save, const void *name) {
    colo_xd_player_created(!save && name);
}

uint32_t colo_trainer_sequence(int32_t slot, uint16_t id) {
    return orre_rules_trainer_sequence(slot, id);
}

uint32_t colo_trainer_model(uint32_t index, void *group, void *resource) {
    return orre_rules_trainer_model(index, address_of(group, 4), address_of(resource, 4));
}

uint32_t orre_rules_Sequence_LoadTrainer(uint32_t id) {
    return address_of(Sequence_LoadTrainer((uint16_t)id), 1);
}

void orre_rules_Sequence_SetVisibility(uint32_t sequence, uint32_t visible) {
    Sequence_SetVisibility(orre_rules_online_memory(sequence), (_Bool)visible);
}

void orre_rules_player_GSsndPlayNow(uint16_t id) { (void)GSsndPlayNow(id); }

uint32_t orre_rules_menuDataBiosGetPtr(int32_t id) { return address_of(menuDataBiosGetPtr(id), 2); }

uint32_t orre_rules_menuSeBiosGetPtr(int32_t id) { return address_of(menuSeBiosGetPtr(id), 1); }

uint16_t orre_rules_menuSeBiosGetSndId(uint32_t table, int32_t event) {
    return menuSeBiosGetSndId(orre_rules_online_memory(table), (uint8_t)event);
}

int32_t orre_rules_menuModelLoad(uint32_t model, int32_t id) {
    return menuModelLoad(orre_rules_online_memory(model), id);
}

int32_t orre_rules_menuModelSetMotion(uint32_t model, int32_t motion) {
    return menuModelSetMotion(orre_rules_online_memory(model), motion);
}

int8_t orre_rules_menuSubOpenYesNo(int32_t type, int32_t x, int32_t y, int32_t initial) {
    return menuSubOpenYesNo((uint8_t)type, (int16_t)x, (int16_t)y, initial);
}

void orre_rules_menuSubDrawTile(int32_t layer, int32_t x, int32_t y, int32_t w, int32_t h, uint32_t color) {
    menuSubDrawTile(layer, x, y, w, h, orre_rules_online_memory(color));
}

uint32_t orre_rules_windowGetKeyInfo(void) { return address_of(windowGetKeyInfo(), 8); }

void orre_rules_player_winMsgOpen(int32_t type, uint32_t message, int32_t a, int32_t b) {
    (void)orre_rules_winMsgOpen((uint32_t)type, message, (uint32_t)a, (uint32_t)b);
}

void orre_rules_winMsgClose(int32_t confirm) { winMsgClose((_Bool)confirm); }

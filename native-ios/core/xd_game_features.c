#include "runtime_core.h"
#include <stdlib.h>

void *orre_rules_online_memory(uint32_t address);

static uint32_t buffer_address(const void *pointer, size_t length) {
    if (!pointer) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pointer, length, &address)) abort();
    return address;
}

static uint32_t address_of(const void *pointer) { return buffer_address(pointer, 1); }

uint8_t itemDataBiosGetKind(void *);
uint32_t itemDataBiosGetDoc(void *);
uint32_t itemDataBiosGetName(void *);
uint32_t itemDataBiosGetWazaMachineNo(void *);
void *wazaDataBiosGetPtr(uint16_t);
uint32_t wazaDataBiosGetName(void *);
void *GStextureLoad(void *);
uint32_t menuSubCalcColor(void *, void *);
int32_t winSpriteGetLayerID(void *, void *);
void *GSresGetResourceAllGroup(uint32_t);
void GSresRegisterResource(void *, uint32_t, uint32_t, void *);
void winSpriteDrawTexture(void *, void *);
uint8_t pokemonDB_GetGrowDataId(uint16_t);
void *pokemonGrowDataBiosGetPtr(uint8_t);
uint32_t pokemonGrowDataBiosGetExp(void *, uint8_t);
uint32_t heroGetStatus(void *, uint32_t, uint16_t);
void *darkPokemonGetDarkPokemon(uint32_t);
void orre_rules_tm_tab(uint32_t, uint32_t, uint32_t);
uint32_t orre_rules_shadow_side(uint32_t);

uint8_t orre_rules_itemDataBiosGetKind(uint32_t data) {
    return itemDataBiosGetKind(orre_rules_online_memory(data));
}

uint32_t orre_rules_itemDataBiosGetDoc(uint32_t data) {
    return itemDataBiosGetDoc(orre_rules_online_memory(data));
}

uint32_t orre_rules_itemDataBiosGetName(uint32_t data) {
    return itemDataBiosGetName(orre_rules_online_memory(data));
}

uint32_t orre_rules_itemDataBiosGetWazaMachineNo(uint32_t data) {
    return itemDataBiosGetWazaMachineNo(orre_rules_online_memory(data));
}

uint32_t orre_rules_wazaDataBiosGetPtr(uint32_t move) {
    return address_of(wazaDataBiosGetPtr((uint16_t)move));
}

uint32_t orre_rules_wazaDataBiosGetName(uint32_t data) {
    return wazaDataBiosGetName(orre_rules_online_memory(data));
}

uint32_t orre_rules_GStextureLoad(uint32_t data) {
    return address_of(GStextureLoad(orre_rules_online_memory(data)));
}

uint32_t orre_rules_menuSubCalcColor(uint32_t window, uint32_t sprite) {
    return menuSubCalcColor(orre_rules_online_memory(window), orre_rules_online_memory(sprite));
}

int32_t orre_rules_winSpriteGetLayerID(uint32_t window, uint32_t sprite) {
    return winSpriteGetLayerID(orre_rules_online_memory(window), orre_rules_online_memory(sprite));
}

uint32_t orre_rules_GSresGetResourceAllGroup(uint32_t id) {
    return address_of(GSresGetResourceAllGroup(id));
}

void orre_rules_GSresRegisterResource(uint32_t data, uint32_t group, uint32_t id, uint32_t free_callback) {
    // 固定版のメニュー画像は専用のMEM1領域に残るので、原作へ解放処理を渡さない。
    if (free_callback) abort();
    GSresRegisterResource(orre_rules_online_memory(data), group, id, NULL);
}

void orre_rules_winSpriteDrawTexture(uint32_t window, uint32_t sprite) {
    winSpriteDrawTexture(orre_rules_online_memory(window), orre_rules_online_memory(sprite));
}

uint32_t orre_rules_pokemonDB_GetGrowDataId(uint16_t species) {
    return pokemonDB_GetGrowDataId(species);
}

uint32_t orre_rules_pokemonGrowDataBiosGetPtr(uint8_t growth) {
    return address_of(pokemonGrowDataBiosGetPtr(growth));
}

uint32_t orre_rules_pokemonGrowDataBiosGetExp(uint32_t growth, uint8_t level) {
    return pokemonGrowDataBiosGetExp(orre_rules_online_memory(growth), level);
}

void colo_tm_tab(void *window, void *sprite, uint32_t description) {
    orre_rules_tm_tab(address_of(window), address_of(sprite), description);
}

uint32_t orre_rules_heroGetStatus(uint32_t hero, uint32_t field, uint32_t index) {
    return heroGetStatus(orre_rules_online_memory(hero), field, (uint16_t)index);
}

uint32_t orre_rules_darkPokemonGetDarkPokemon(uint32_t id) {
    return address_of(darkPokemonGetDarkPokemon(id));
}

uint32_t orre_rules_shadow_side_table(uint32_t entry_size, uint32_t entries) {
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime || !entry_size || !entries || entries > UINT32_MAX / entry_size) return 0;
    uint32_t length = entry_size * entries;
    if (runtime->shadow_side_table)
        return length == runtime->shadow_side_size ? runtime->shadow_side_table : 0;
    runtime->shadow_side_table = orre_guest_low_alloc(runtime->window, length);
    if (runtime->shadow_side_table) runtime->shadow_side_size = length;
    return runtime->shadow_side_table;
}

void *colo_xd_shadow_side(uint32_t id) {
    uint32_t address = orre_rules_shadow_side(id);
    return address ? orre_rules_online_memory(address) : NULL;
}

enum { XD_RESERVE_STAMPS = 0x50 };
void orre_rules_colo_randomizer_xd_pack(uint32_t reserve);
void orre_rules_colo_randomizer_xd_unpack(uint32_t reserve, uint32_t save);

void colo_randomizer_xd_pack(void *reserve) {
    orre_rules_colo_randomizer_xd_pack(buffer_address(reserve, XD_RESERVE_STAMPS));
}

void colo_randomizer_xd_unpack(const void *reserve, void *save) {
    // 既存のカードには拡張印がない場合もある。固定版の検査で無効な印だけを消す。
    if (!save) return;
    orre_rules_colo_randomizer_xd_unpack(buffer_address(reserve, XD_RESERVE_STAMPS),
                                        buffer_address(save, XD_RESERVE_STAMPS));
}

uint8_t GSinputGetLeftStickXData(uint32_t device, uint32_t mode);
uint8_t GSinputGetLeftStickYData(uint32_t device, uint32_t mode);
int32_t orre_rules_prompt_sprite(uint32_t window, uint32_t sprite, int32_t after);

int8_t orre_rules_stick_x(uint32_t device, uint32_t mode) {
    return (int8_t)GSinputGetLeftStickXData(device, mode);
}

int8_t orre_rules_stick_y(uint32_t device, uint32_t mode) {
    return (int8_t)GSinputGetLeftStickYData(device, mode);
}

int32_t colo_prompt_sprite(const void *window, const void *sprite, int32_t after) {
    return orre_rules_prompt_sprite(buffer_address(window, 8), buffer_address(sprite, 0x78), after);
}

uint32_t GSinputButtonsPressed(uint32_t device);
void *fightPokemonGetNicknamePtr(void *pokemon);
uint8_t figthPokemonGetLevel(void *pokemon);
uint32_t figthPokemonGetExp(void *pokemon);
uint32_t fightPokemonGetLevelToExp(void *pokemon, uint8_t level);
int32_t menuFaceLoadFromID(uint16_t face, void *callback, void *argument);
int32_t soundOpenPlayME(uint32_t id, uint32_t time, uint32_t volume);

uint16_t orre_rules_exp_pad_held(void) { return (uint16_t)GSinputButtonsPressed(1); }

uint32_t orre_rules_fightPokemonGetNicknamePtr(uint32_t pokemon) {
    return address_of(fightPokemonGetNicknamePtr(orre_rules_online_memory(pokemon)));
}

uint32_t orre_rules_figthPokemonGetLevel(uint32_t pokemon) {
    return figthPokemonGetLevel(orre_rules_online_memory(pokemon));
}

uint32_t orre_rules_figthPokemonGetExp(uint32_t pokemon) {
    return figthPokemonGetExp(orre_rules_online_memory(pokemon));
}

uint32_t orre_rules_fightPokemonGetLevelToExp(uint32_t pokemon, uint32_t level) {
    return fightPokemonGetLevelToExp(orre_rules_online_memory(pokemon), (uint8_t)level);
}

int32_t orre_rules_menuFaceLoadFromID(uint16_t face, uint32_t callback, uint32_t argument) {
    return menuFaceLoadFromID(face, callback ? orre_rules_online_memory(callback) : NULL,
                             argument ? orre_rules_online_memory(argument) : NULL);
}

void orre_rules_soundOpenPlayME(uint32_t id, uint32_t time, uint32_t volume) {
    (void)soundOpenPlayME(id, time, volume);
}

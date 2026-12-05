#if defined(__APPLE__) && !defined(_DARWIN_C_SOURCE)
#define _DARWIN_C_SOURCE
#endif
#include "runtime_core.h"
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <inttypes.h>
#include <string.h>
#else
#include <dlfcn.h>
#endif
#include <stdio.h>
#include <stdlib.h>

void savedataCreate(void *save, void *name);
void *savedataGetStatus(void *save, uint32_t field);
void *GSthreadGetCurrentThread(void);
int32_t colo_netcoop_rand(void);
int32_t orre_rules_online_rand(void);
int32_t orre_rules_online_team_rand(void);
int orre_rules_online_title(void);

static int32_t draw_session_random(void *context, OrreBattleRandomStream stream) {
    (void)context;
    switch (stream) {
    case ORRE_BATTLE_RANDOM_COOP:
        return colo_netcoop_rand();
    case ORRE_BATTLE_RANDOM_VERSUS:
        return orre_rules_online_rand();
    case ORRE_BATTLE_RANDOM_TEAM_BUILD:
        return orre_rules_online_team_rand();
    }
    abort();
}

int colo_online_title(void) {
    orre_battle_set_random_source(draw_session_random, NULL);
    return orre_rules_online_title();
}

static void *optional_guest_pointer(uint32_t address) {
    if (!address) return NULL;
    OrreRuntime *runtime = orre_runtime_current();
    void *pointer = runtime ? orre_guest_pointer(runtime->window, address, 1) : NULL;
    if (!pointer) abort();
    return pointer;
}

void *orre_rules_online_memory(uint32_t address) {
    void *pointer = optional_guest_pointer(address);
    if (!pointer) abort();
    return pointer;
}

static uint32_t guest_address(const void *pointer, size_t size) {
    if (!pointer) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, pointer, size, &address)) abort();
    return address;
}

uint32_t orre_rules_online_savedata_status(uint32_t save, uint32_t field) {
    // XDのセーブ本体と拡張印を保存するreserve 1の範囲。
    size_t size = field == 0 ? 0x27fd0 : field == 0x11 ? 0x400 : 1;
    return guest_address(savedataGetStatus(optional_guest_pointer(save), field), size);
}

void orre_rules_online_create_save(uint32_t save, uint32_t name) {
    savedataCreate(optional_guest_pointer(save), optional_guest_pointer(name));
}

uint32_t orre_rules_coop_create_save(uint32_t save, uint32_t name) {
    orre_rules_online_create_save(save, name);
    return orre_rules_online_savedata_status(save, 0);
}

uint64_t colo_time_ticks(void) {
    return orre_runtime_ticks(orre_runtime_current());
}

uint32_t orre_rules_coop_current_thread(void) {
    return guest_address(GSthreadGetCurrentThread(), 1);
}

#ifdef _WIN32
static void *online_code_image(uint64_t address) {
    MEMORY_BASIC_INFORMATION page;
    if (!VirtualQuery((const void *)(uintptr_t)address, &page, sizeof page) ||
        page.State != MEM_COMMIT || page.Type != MEM_IMAGE ||
        (page.Protect & PAGE_GUARD)) return NULL;
    switch (page.Protect & 0xff) {
    case PAGE_EXECUTE:
    case PAGE_EXECUTE_READ:
    case PAGE_EXECUTE_READWRITE:
    case PAGE_EXECUTE_WRITECOPY:
        return page.AllocationBase;
    default:
        return NULL;
    }
}

int orre_rules_online_is_code(uint64_t address) {
    return online_code_image(address) != NULL;
}

void orre_rules_online_describe_code(uint64_t address, char *output, size_t capacity) {
    void *image = online_code_image(address);
    if (!image) {
        snprintf(output, capacity, "?");
        return;
    }
    char path[MAX_PATH];
    const DWORD length = GetModuleFileNameA(image, path, sizeof path);
    const char *name = length && length < sizeof path ? path : "?";
    const char *basename = strrchr(name, '\\');
    snprintf(output, capacity, "%s+0x%" PRIx64, basename ? basename + 1 : name,
             address - (uint64_t)(uintptr_t)image);
}
#else
static const char *online_code_symbol(uint64_t address) {
    Dl_info info;
    return dladdr((const void *)(uintptr_t)address, &info) && info.dli_saddr ? info.dli_sname : NULL;
}

int orre_rules_online_is_code(uint64_t address) {
    return online_code_symbol(address) != NULL;
}

void orre_rules_online_describe_code(uint64_t address, char *output, size_t capacity) {
    const char *name = online_code_symbol(address);
    snprintf(output, capacity, "%s", name ? name : "?");
}
#endif

uint32_t orre_rules_online_rule(void);
int32_t orre_rules_online_hp_numbers(uint32_t battler);
void orre_rules_online_status_given(uint32_t battler, uint32_t status);
int32_t orre_rules_online_counts_status(uint32_t pokemon, uint32_t status);
uint8_t GSfloorPush(uint32_t);
void menuCBBios_InitTrainerFromHero(void *, void *, uint16_t);
uint8_t fightTrainerDB_GetKindDataId(uint16_t);
int32_t menuCB_InitBattle(void *);
uint8_t fightEncountDataBiosGetFightKind(void *);
void *fightEncountDataBiosGetPtr(uint16_t);
void menuCB_FlashStart(uint8_t);
int32_t winMsgOpen(int8_t, void *, _Bool, _Bool);
void heroCreate(void *, uint32_t, uint8_t);
uint32_t gamedataGetStatus(void *, uint32_t);
void pokemonCreate(void *, uint16_t, uint8_t, void *);
void pokemonResetBasisStatus(void *);
uint8_t heroAddPokemon(void *, void *);
uint32_t pokemonCreateRndFit(void *, int8_t, int8_t, int8_t, uint32_t);
int32_t heroCatchPokemon(void *, void *, uint32_t, uint32_t, uint8_t);
void pokemonWazaInit(void *, uint16_t);
void pokemonWazaCreate(void *, uint16_t, uint16_t);
void *itemDataBiosGetPtr(uint16_t);
void *fightKindDataBiosGetPtr(uint16_t);

void *colo_online_rule(void) {
    return optional_guest_pointer(orre_rules_online_rule());
}

int32_t colo_online_hp_numbers(void *battler) {
    return orre_rules_online_hp_numbers(guest_address(battler, 1));
}

void colo_online_status_given(void *battler, uint32_t status) {
    orre_rules_online_status_given(guest_address(battler, 1), status);
}

int32_t colo_online_counts_status(void *pokemon, uint32_t status) {
    return orre_rules_online_counts_status(guest_address(pokemon, 1), status);
}

void orre_rules_GSfloorPush(uint32_t floor) {
    (void)GSfloorPush(floor);
}

void orre_rules_menuCBBios_InitTrainerFromHero(uint32_t trainer, uint32_t hero, uint32_t id) {
    menuCBBios_InitTrainerFromHero(optional_guest_pointer(trainer), optional_guest_pointer(hero), (uint16_t)id);
}

uint8_t orre_rules_fightTrainerDB_GetKindDataId(uint32_t id) {
    return fightTrainerDB_GetKindDataId((uint16_t)id);
}

int32_t orre_rules_menuCB_InitBattle(uint32_t work) {
    return menuCB_InitBattle(optional_guest_pointer(work));
}

uint8_t orre_rules_fightEncountDataBiosGetFightKind(uint32_t data) {
    return fightEncountDataBiosGetFightKind(optional_guest_pointer(data));
}

uint32_t orre_rules_fightEncountDataBiosGetPtr(uint32_t id) {
    return guest_address(fightEncountDataBiosGetPtr((uint16_t)id), 1);
}

void orre_rules_menuCB_FlashStart(uint32_t mode) {
    menuCB_FlashStart((uint8_t)mode);
}

int32_t orre_rules_winMsgOpen(uint32_t type, uint32_t message, uint32_t flag_a, uint32_t flag_b) {
    // 待機画面が渡すのは原作のメッセージ番号で、原作は下位32ビットを取り出す。
    return winMsgOpen((int8_t)type, (void *)(uintptr_t)message, (_Bool)flag_a, (_Bool)flag_b);
}

void orre_rules_heroCreate(uint32_t hero, uint32_t name, uint32_t gender) {
    heroCreate(optional_guest_pointer(hero), name, (uint8_t)gender);
}

uint32_t orre_rules_gamedataGetStatus(uint32_t data, uint32_t field) {
    return gamedataGetStatus(optional_guest_pointer(data), field);
}

void orre_rules_pokemonCreate(uint32_t pokemon, uint32_t species, uint32_t level, uint32_t attest) {
    pokemonCreate(optional_guest_pointer(pokemon), (uint16_t)species, (uint8_t)level, optional_guest_pointer(attest));
}

void orre_rules_pokemonResetBasisStatus(uint32_t pokemon) {
    pokemonResetBasisStatus(optional_guest_pointer(pokemon));
}

uint8_t orre_rules_heroAddPokemon(uint32_t hero, uint32_t pokemon) {
    return heroAddPokemon(optional_guest_pointer(hero), optional_guest_pointer(pokemon));
}

uint32_t orre_rules_pokemonCreateRndFit(uint32_t pokemon, int32_t gender, int32_t nature, int32_t rare, uint32_t trainer) {
    return pokemonCreateRndFit(optional_guest_pointer(pokemon), (int8_t)gender, (int8_t)nature, (int8_t)rare, trainer);
}

int32_t orre_rules_heroCatchPokemon(uint32_t hero, uint32_t pokemon, uint32_t a, uint32_t b, uint32_t allow_box) {
    return heroCatchPokemon(optional_guest_pointer(hero), optional_guest_pointer(pokemon), a, b, (uint8_t)allow_box);
}

void orre_rules_pokemonWazaInit(uint32_t pokemon, uint32_t slot) {
    pokemonWazaInit(optional_guest_pointer(pokemon), (uint16_t)slot);
}

void orre_rules_pokemonWazaCreate(uint32_t pokemon, uint32_t slot, uint32_t move) {
    pokemonWazaCreate(optional_guest_pointer(pokemon), (uint16_t)slot, (uint16_t)move);
}

uint32_t orre_rules_online_item_data(uint32_t item) {
    return guest_address(itemDataBiosGetPtr((uint16_t)item), 1);
}

uint32_t orre_rules_fightKindDataBiosGetPtr(uint32_t id) {
    return guest_address(fightKindDataBiosGetPtr((uint16_t)id), 1);
}

void orre_rules_colo_online_action_local(uint32_t trainer);
uint32_t orre_rules_colo_online_action_remote(uint32_t trainer, uint32_t side);
void orre_rules_colo_online_irekae_local(uint32_t trainer, int32_t result);
int32_t orre_rules_colo_online_irekae_remote(uint32_t trainer);
void orre_rules_colo_online_note_action(uint32_t battler, int32_t a, int32_t kind, int32_t c,
                                        uint32_t data, int32_t buff);
void orre_rules_colo_online_note_waza(uint32_t battler, int32_t a, int32_t kind, int32_t c, uint32_t data,
                                      int32_t move, uint32_t target, uint32_t slot, uint32_t automatic);

void colo_online_action_local(void *trainer) {
    orre_rules_colo_online_action_local(guest_address(trainer, 1));
}

uint32_t colo_online_action_remote(void *trainer, uint32_t side) {
    return orre_rules_colo_online_action_remote(guest_address(trainer, 1), side);
}

void colo_online_irekae_local(void *trainer, int32_t result) {
    orre_rules_colo_online_irekae_local(guest_address(trainer, 1), result);
}

int32_t colo_online_irekae_remote(void *trainer) {
    return orre_rules_colo_online_irekae_remote(guest_address(trainer, 1));
}

void colo_online_note_action(void *battler, int32_t a, int32_t kind, int32_t c, void *data, int32_t buff) {
    orre_rules_colo_online_note_action(guest_address(battler, 1), a, kind, c, guest_address(data, 1), buff);
}

void colo_online_note_waza(void *battler, int32_t a, int32_t kind, int32_t c, void *data,
                           int32_t move, uint32_t target, uint32_t slot, uint32_t automatic) {
    orre_rules_colo_online_note_waza(guest_address(battler, 1), a, kind, c, guest_address(data, 1),
                                     move, target, slot, automatic);
}

void fightFloorSetTuusinErrorFightResult(void *);
uint8_t fightOutPokemonCheckFightActionSelect(void *, uint8_t);
void *fightOutPokemonCreateFightAction(void *, int32_t, int32_t, int32_t, void *, int32_t);
void *fightOutPokemonCreateFightActionAttackWaza(void *, int32_t, int32_t, int32_t, void *, int32_t,
                                                uint16_t, int8_t, uint8_t);
void fightOutPokemonInitFightActionBuff(void *);
_Bool fightPokemonCheckFightOut(void *);
int16_t fightPokemon_GetEntryId(void *);
void *fightTrainerCheckFightPokemonFightOut(void *, void *);
void *fightTrainer_GetFightPokemonPtr(void *, uint16_t);
uint32_t orre_rules_fightSeqSelectDefensePokemonPtr(uint32_t, uint16_t, uint32_t, uint32_t,
                                                    uint8_t, uint8_t, int8_t);
void winMsgCloseFight(_Bool);
int32_t winMsgOpenFightNoWait(void *, _Bool, _Bool);

void orre_rules_fightFloorSetTuusinErrorFightResult(uint32_t floor) {
    fightFloorSetTuusinErrorFightResult(optional_guest_pointer(floor));
}

uint8_t orre_rules_fightOutPokemonCheckFightActionSelect(uint32_t battler, uint8_t create) {
    return fightOutPokemonCheckFightActionSelect(optional_guest_pointer(battler), create);
}

uint32_t orre_rules_fightOutPokemonCreateFightAction(uint32_t battler, int32_t a, int32_t kind, int32_t c,
                                                    uint32_t data, int32_t buff) {
    return guest_address(fightOutPokemonCreateFightAction(optional_guest_pointer(battler), a, kind, c,
                         optional_guest_pointer(data), buff), 1);
}

uint32_t orre_rules_fightOutPokemonCreateFightActionAttackWaza(uint32_t battler, int32_t a, int32_t kind, int32_t c,
                                                              uint32_t data, int32_t move, uint16_t target,
                                                              int8_t slot, uint8_t automatic) {
    return guest_address(fightOutPokemonCreateFightActionAttackWaza(optional_guest_pointer(battler), a, kind, c,
                         optional_guest_pointer(data), move, target, slot, automatic), 1);
}

void orre_rules_fightOutPokemonInitFightActionBuff(uint32_t battler) {
    fightOutPokemonInitFightActionBuff(optional_guest_pointer(battler));
}

uint8_t orre_rules_fightPokemonCheckFightOut(uint32_t pokemon) {
    return fightPokemonCheckFightOut(optional_guest_pointer(pokemon));
}

int16_t orre_rules_fightPokemon_GetEntryId(uint32_t pokemon) {
    return fightPokemon_GetEntryId(optional_guest_pointer(pokemon));
}

uint32_t orre_rules_fightTrainerCheckFightPokemonFightOut(uint32_t trainer, uint32_t pokemon) {
    return guest_address(fightTrainerCheckFightPokemonFightOut(optional_guest_pointer(trainer),
                                                              optional_guest_pointer(pokemon)), 1);
}

uint32_t orre_rules_fightTrainer_GetFightPokemonPtr(uint32_t trainer, uint32_t slot) {
    return guest_address(fightTrainer_GetFightPokemonPtr(optional_guest_pointer(trainer), (uint16_t)slot), 1);
}

uint32_t orre_rules_online_select_defender(uint32_t battler, uint32_t move, uint32_t side,
                                          uint32_t selected, int32_t random, int32_t special, int32_t range) {
    return orre_rules_fightSeqSelectDefensePokemonPtr(battler, (uint16_t)move, side, selected,
                                                      (uint8_t)random, (uint8_t)special, (int8_t)range);
}

void orre_rules_winMsgCloseFight(int32_t confirm) {
    winMsgCloseFight((_Bool)confirm);
}

void orre_rules_winMsgOpenFightNoWait(uint32_t message, int32_t a, int32_t b) {
    // winMsgOpenFightNoWait はメッセージ番号を原作の32ビット引数から再取得する。
    (void)winMsgOpenFightNoWait((void *)(uintptr_t)message, (_Bool)a, (_Bool)b);
}

int8_t orre_rules_fightFloorGetNowKaisuuJoutaiDataId(uint32_t, uint16_t);
int32_t orre_rules_fightFloorGetNowTenkouDataId(uint32_t, uint32_t);
uint32_t orre_rules_fightOutPokemonGetCountAsJoutaiDataId(uint32_t, uint16_t);
uint32_t orre_rules_fightSideGetNowKaisuuJoutaiDataId(uint32_t, uint16_t);
uint32_t pokemonGetJoutaiDataId(void *);

int8_t orre_rules_digest_fightFloorGetNowKaisuuJoutaiDataId(uint32_t floor, uint32_t condition) {
    return orre_rules_fightFloorGetNowKaisuuJoutaiDataId(floor, (uint16_t)condition);
}

uint8_t orre_rules_digest_fightFloorGetNowTenkouDataId(uint32_t floor, uint32_t abilities) {
    return (uint8_t)orre_rules_fightFloorGetNowTenkouDataId(floor, abilities);
}

int32_t orre_rules_digest_fightOutPokemonGetCountAsJoutaiDataId(uint32_t battler, uint32_t condition) {
    return (int32_t)orre_rules_fightOutPokemonGetCountAsJoutaiDataId(battler, (uint16_t)condition);
}

int32_t orre_rules_digest_fightSideGetNowKaisuuJoutaiDataId(uint32_t side, uint32_t condition) {
    return (int32_t)orre_rules_fightSideGetNowKaisuuJoutaiDataId(side, (uint16_t)condition);
}

uint32_t orre_rules_pokemonGetJoutaiDataId(uint32_t pokemon) {
    return pokemonGetJoutaiDataId(optional_guest_pointer(pokemon));
}

#define DIGEST_STATUS(type, name) \
    type name(void *, uint16_t); \
    type orre_rules_##name(uint32_t object, uint32_t condition) { \
        return name(optional_guest_pointer(object), (uint16_t)condition); \
    }
DIGEST_STATUS(int8_t, fightFloorGetKaisuuJoutaiDataId)
DIGEST_STATUS(uint8_t, fightFloorIsJoutaiDataId)
DIGEST_STATUS(uint16_t, fightOutPokemonGetIdBuffJoutaiDataId)
DIGEST_STATUS(int32_t, fightOutPokemonGetKaisuuJoutaiDataId)
DIGEST_STATUS(int32_t, fightOutPokemonGetNowKaisuuJoutaiDataId)
DIGEST_STATUS(int32_t, fightSideGetKaisuuJoutaiDataId)
DIGEST_STATUS(int32_t, pokemonGetCountAsJoutaiDataId)
DIGEST_STATUS(int32_t, pokemonGetKaisuuJoutaiDataId)
DIGEST_STATUS(int32_t, pokemonGetNowKaisuuJoutaiDataId)
#undef DIGEST_STATUS

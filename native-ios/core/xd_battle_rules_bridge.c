#include "runtime_core.h"
#include <stdlib.h>

static uint32_t battler_address(const void *battler) {
    if (!battler) return 0;
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address;
    if (!runtime || !orre_guest_checked(runtime->window, battler, 1, &address)) abort();
    return address;
}

static void *guest_battler(uint32_t address) {
    if (!address) return NULL;
    OrreRuntime *runtime = orre_runtime_current();
    void *pointer = runtime ? orre_guest_pointer(runtime->window, address, 1) : NULL;
    if (!pointer) abort();
    return pointer;
}

uint32_t orre_rules_low_alloc(uint32_t length) {
    OrreRuntime *runtime = orre_runtime_current();
    uint32_t address = runtime ? orre_guest_low_alloc(runtime->window, length) : 0;
    if (!address) abort();
    return address;
}

static unsigned char *rule_bytes(uint32_t address, size_t length) {
    OrreRuntime *runtime = orre_runtime_current();
    unsigned char *bytes = runtime ? orre_guest_pointer(runtime->window, address, length) : NULL;
    if (!bytes) abort();
    return bytes;
}

void orre_rules_write32(uint32_t address, uint32_t value) { orre_write_be32(rule_bytes(address, 4), value); }
void orre_rules_write16(uint32_t address, uint16_t value) {
    unsigned char *bytes = rule_bytes(address, 2);
    bytes[0] = (unsigned char)(value >> 8);
    bytes[1] = (unsigned char)value;
}
void orre_rules_write8(uint32_t address, uint8_t value) { *rule_bytes(address, 1) = value; }
uint32_t orre_rules_read32(uint32_t address) { return orre_read_be32(rule_bytes(address, 4)); }
uint16_t orre_rules_read16(uint32_t address) {
    const unsigned char *bytes = rule_bytes(address, 2);
    return (uint16_t)((uint16_t)bytes[0] << 8 | bytes[1]);
}
uint8_t orre_rules_read8(uint32_t address) { return *rule_bytes(address, 1); }
void *orre_rules_item_row_buffer(uint32_t address) { return rule_bytes(address, 0x28); }

uint32_t orre_rules_colo_gen4_ability_row(uint16_t);
uint32_t orre_rules_colo_gen4_item_row(uint16_t);
uint32_t orre_rules_colo_effect_script(uint32_t);
void orre_rules_clear_memory(void);
void orre_rules_colo_gen4_battle_start(void);
void orre_rules_colo_gen4_sync(void);
void *itemDataBiosGetPtr(uint16_t);
static int selecting_original_item;

static void prepare_rule_memory(void) {
    static uint64_t cached_generation;
    OrreRuntime *runtime = orre_runtime_current();
    if (!runtime) abort();
    if (cached_generation != runtime->generation) {
        orre_rules_clear_memory();
        orre_rules_colo_gen4_battle_start();
        cached_generation = runtime->generation;
    }
}

void orre_rules_colo_ws_extended(void);

void colo_ws_extended(void) {
    prepare_rule_memory();
    orre_rules_colo_ws_extended();
}

uint32_t colo_gen4_ability_row(uint32_t ability) {
    prepare_rule_memory();
    return orre_rules_colo_gen4_ability_row((uint16_t)ability);
}

void colo_gen4_battle_start(void) {
    prepare_rule_memory();
    orre_rules_colo_gen4_battle_start();
    orre_rules_colo_gen4_sync();
}

int32_t orre_rules_colo_gen4_resist_berry_hit(uint32_t, uint32_t, int32_t, uint32_t);
void *GSmsgOpen(void *group);
uint8_t fightOutPokemonIsGcHeroFightOutPokemon(void *battler);
uint16_t pokemon_GetHp(void *pokemon);
uint32_t orre_rules_fightTargetGetPtrAsNowFightType(uint32_t kind, uint32_t address);

int32_t colo_gen4_resist_berry_hit(void *battler, uint32_t role, int32_t damage, uint32_t flags) {
    prepare_rule_memory();
    orre_rules_colo_gen4_sync();
    return orre_rules_colo_gen4_resist_berry_hit(battler_address(battler), role, damage, flags);
}

uint32_t orre_rules_GSmsgOpen(uint32_t group) {
    return battler_address(GSmsgOpen(rule_bytes(group, 1)));
}

uint8_t orre_rules_fightOutPokemonIsGcHeroFightOutPokemon(uint32_t battler) {
    return fightOutPokemonIsGcHeroFightOutPokemon(rule_bytes(battler, 1));
}

uint16_t orre_rules_pokemon_GetHp(uint32_t pokemon) {
    return pokemon_GetHp(rule_bytes(pokemon, 1));
}

uint32_t orre_rules_cheat_battle_target(uint16_t kind, uint32_t battler) {
    return orre_rules_fightTargetGetPtrAsNowFightType(kind, battler);
}

void *colo_gen4_item_row(uint16_t number) {
    if (selecting_original_item) return NULL;
    prepare_rule_memory();
    const uint32_t address = orre_rules_colo_gen4_item_row(number);
    return address ? orre_rules_item_row_buffer(address) : NULL;
}

void *colo_effect_script(uint32_t effect) {
    prepare_rule_memory();
    const uint32_t address = orre_rules_colo_effect_script(effect);
    return address ? rule_bytes(address, 1) : NULL;
}

uint32_t orre_rules_itemDataBiosGetPtr(uint16_t number) {
    // ひな形を読むときは、原作の検索から拡張行の生成へ再入させない。
    selecting_original_item = 1;
    void *row = itemDataBiosGetPtr(number);
    selecting_original_item = 0;
    return battler_address(row);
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

int32_t orre_rules_colo_gen4_magic_guard(uint32_t);
uint32_t orre_rules_colo_gen4_type_used(uint32_t, uint32_t);
uint32_t orre_rules_colo_gen4_type_ability(uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_item_suppressed(uint32_t);
uint32_t orre_rules_colo_gen4_yawn_ability(uint32_t, uint32_t);
void orre_rules_colo_gen4_psych_up(uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_weight_power(uint32_t);

int32_t colo_gen4_magic_guard(void *battler) {
    return orre_rules_colo_gen4_magic_guard(battler_address(battler));
}

uint32_t colo_gen4_type_used(void *battler, uint32_t type) {
    return orre_rules_colo_gen4_type_used(battler_address(battler), type);
}

uint32_t colo_gen4_type_ability(void *battler, uint32_t ability) {
    return orre_rules_colo_gen4_type_ability(battler_address(battler), ability);
}

int32_t colo_gen4_item_suppressed(void *battler) {
    return orre_rules_colo_gen4_item_suppressed(battler_address(battler));
}

uint32_t colo_gen4_yawn_ability(void *unused, uint32_t ability) {
    (void)unused;
    return orre_rules_colo_gen4_yawn_ability(0, ability);
}

void colo_gen4_psych_up(void *attacker, void *defender) {
    orre_rules_colo_gen4_psych_up(battler_address(attacker), battler_address(defender));
}

int32_t colo_gen4_weight_power(void *battler) {
    return orre_rules_colo_gen4_weight_power(battler_address(battler));
}

uint32_t orre_rules_colo_gen4_ability(uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_thaws_target(uint32_t, uint32_t, uint32_t, int32_t);
int32_t orre_rules_colo_gen4_pinch(uint32_t, uint32_t, int32_t);
void orre_rules_colo_gen4_hp_set(uint32_t, int32_t, int32_t, uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_item_move_blocked(uint32_t, uint32_t, int32_t);

uint32_t colo_gen4_ability(void *battler, uint32_t ability) {
    return orre_rules_colo_gen4_ability(battler_address(battler), ability);
}

int32_t colo_gen4_thaws_target(void *defender, void *attacker, uint32_t move, int32_t original) {
    return orre_rules_colo_gen4_thaws_target(battler_address(defender), battler_address(attacker), move, original);
}

int32_t colo_gen4_pinch(void *battler, uint32_t held_effect, int32_t threshold) {
    return orre_rules_colo_gen4_pinch(battler_address(battler), held_effect, threshold);
}

void colo_gen4_hp_set(void *target, int32_t before, int32_t after, void *dealer, uint32_t flags) {
    orre_rules_colo_gen4_hp_set(battler_address(target), before, after, battler_address(dealer), flags);
}

int32_t colo_gen4_item_move_blocked(void *attacker, void *defender, int32_t move_kind) {
    return orre_rules_colo_gen4_item_move_blocked(battler_address(attacker), battler_address(defender), move_kind);
}

#define BATTLER_TEST(name) \
    int32_t orre_rules_##name(uint32_t); \
    int32_t name(void *battler) { return orre_rules_##name(battler_address(battler)); }
BATTLER_TEST(colo_gen4_skill_link)
BATTLER_TEST(colo_gen4_mold_breaker)
BATTLER_TEST(colo_gen4_focus_sash)
BATTLER_TEST(colo_gen4_choice)
#undef BATTLER_TEST

void orre_rules_colo_gen4_focus_sash_used(uint32_t);
int32_t orre_rules_colo_gen4_berry_hp(uint32_t, int32_t);
uint32_t orre_rules_colo_gen4_type_hit(uint32_t, uint32_t, uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_levitates(uint32_t, uint32_t);
uint32_t orre_rules_colo_gen4_effect_ability(uint32_t, uint32_t, uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_special_accuracy(uint32_t, uint32_t, uint32_t);
uint32_t orre_rules_colo_gen4_accuracy(uint32_t, uint32_t, uint32_t, uint32_t);
uint32_t orre_rules_colo_gen4_type(uint32_t, uint32_t);

void colo_gen4_focus_sash_used(void *battler) {
    orre_rules_colo_gen4_focus_sash_used(battler_address(battler));
}

int32_t colo_gen4_berry_hp(void *battler, int32_t amount) {
    return orre_rules_colo_gen4_berry_hp(battler_address(battler), amount);
}

uint32_t colo_gen4_type_hit(void *attacker, void *defender, uint32_t move_type, uint32_t defender_type) {
    return orre_rules_colo_gen4_type_hit(battler_address(attacker), battler_address(defender), move_type, defender_type);
}

int32_t colo_gen4_levitates(void *battler, uint32_t ability) {
    return orre_rules_colo_gen4_levitates(battler_address(battler), ability);
}

uint32_t colo_gen4_effect_ability(void *attacker, void *defender, uint32_t effect, uint32_t ability) {
    return orre_rules_colo_gen4_effect_ability(battler_address(attacker), battler_address(defender), effect, ability);
}

int32_t colo_gen4_special_accuracy(void *attacker, void *defender, uint32_t move) {
    return orre_rules_colo_gen4_special_accuracy(battler_address(attacker), battler_address(defender), move);
}

uint32_t colo_gen4_accuracy(void *attacker, void *defender, uint32_t move, uint32_t type) {
    return orre_rules_colo_gen4_accuracy(battler_address(attacker), battler_address(defender), move, type);
}

uint32_t colo_gen4_type(void *battler, uint32_t type) {
    return orre_rules_colo_gen4_type(battler_address(battler), type);
}

void orre_rules_colo_gen4_move_starts(uint32_t, uint32_t);
void orre_rules_colo_gen4_move_proceeds(uint32_t);
void orre_rules_colo_gen4_substitute_hit(uint32_t, uint32_t);
void orre_rules_colo_gen4_after_move_items(uint32_t);

void colo_gen4_move_starts(void *unused, uint32_t move) {
    (void)unused;
    prepare_rule_memory();
    orre_rules_colo_gen4_move_starts(0, move);
}

void colo_gen4_move_proceeds(void *attacker) {
    orre_rules_colo_gen4_move_proceeds(battler_address(attacker));
}

void colo_gen4_substitute_hit(void *defender, uint32_t damage) {
    orre_rules_colo_gen4_substitute_hit(battler_address(defender), damage);
}

void colo_gen4_after_move_items(void *attacker) {
    orre_rules_colo_gen4_after_move_items(battler_address(attacker));
}

void orre_rules_colo_gen4_bound(uint32_t);
int32_t orre_rules_colo_gen4_trapped(uint32_t, uint32_t);

void colo_gen4_bound(void *target) {
    orre_rules_colo_gen4_bound(battler_address(target));
}

int32_t colo_gen4_trapped(void *battler, void *cause_slot) {
    return orre_rules_colo_gen4_trapped(battler_address(battler), battler_address(cause_slot));
}

int32_t orre_rules_colo_gen4_absorb(uint32_t, uint32_t, uint32_t);
uint32_t orre_rules_colo_gen4_flinched(uint32_t, uint32_t);

int32_t colo_gen4_absorb(void *attacker, void *defender, uint32_t move) {
    prepare_rule_memory();
    return orre_rules_colo_gen4_absorb(battler_address(attacker), battler_address(defender), move);
}

void *colo_gen4_flinched(void *battler, void *script) {
    prepare_rule_memory();
    const uint32_t address = orre_rules_colo_gen4_flinched(battler_address(battler), battler_address(script));
    return address ? rule_bytes(address, 1) : NULL;
}

uint32_t orre_rules_colo_gen4_cant_use(uint32_t, uint32_t);
uint32_t orre_rules_colo_gen4_weather_script(uint32_t);
uint32_t orre_rules_colo_gen4_script_ability(uint32_t, uint32_t, uint32_t);

void *colo_gen4_cant_use(void *battler, uint32_t move) {
    prepare_rule_memory();
    return guest_battler(orre_rules_colo_gen4_cant_use(battler_address(battler), move));
}

void *colo_gen4_weather_script(void *script) {
    prepare_rule_memory();
    return guest_battler(orre_rules_colo_gen4_weather_script(battler_address(script)));
}

uint32_t colo_gen4_script_ability(void *battler, uint32_t role, uint32_t ability) {
    return orre_rules_colo_gen4_script_ability(battler_address(battler), role, ability);
}

#define BATTLER_SCRIPT(name) \
    uint32_t orre_rules_##name(uint32_t, uint32_t); \
    void *name(void *battler, void *script) { \
        prepare_rule_memory(); \
        return guest_battler(orre_rules_##name(battler_address(battler), battler_address(script))); \
    }
BATTLER_SCRIPT(colo_gen4_ingrain)
BATTLER_SCRIPT(colo_gen4_wish)
BATTLER_SCRIPT(colo_gen4_present)
BATTLER_SCRIPT(colo_gen4_leech_seed)
BATTLER_SCRIPT(colo_gen4_turn_hurt)
#undef BATTLER_SCRIPT

void orre_rules_colo_gen4_turn_end_battler(uint32_t, uint32_t);
void orre_rules_colo_gen4_condition_started(uint32_t, uint32_t);
void orre_rules_colo_gen4_joutai_written(uint32_t, uint32_t);
void orre_rules_colo_gen4_rapid_spin(uint32_t);
int32_t orre_rules_colo_gen4_entry_hazards(uint32_t, uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_ohko(uint32_t, uint32_t, uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_compare_speed(uint32_t, uint32_t, uint32_t);

void colo_gen4_turn_end_battler(void *battler, uint32_t stage) {
    prepare_rule_memory();
    orre_rules_colo_gen4_turn_end_battler(battler_address(battler), stage);
}

void colo_gen4_condition_started(void *side, uint32_t condition) {
    orre_rules_colo_gen4_condition_started(battler_address(side), condition);
}

void colo_gen4_joutai_written(void *battler, uint32_t condition) {
    orre_rules_colo_gen4_joutai_written(battler_address(battler), condition);
}

void colo_gen4_rapid_spin(void *battler) {
    prepare_rule_memory();
    orre_rules_colo_gen4_rapid_spin(battler_address(battler));
}

int32_t colo_gen4_entry_hazards(void *battler, void *side, uint32_t operand) {
    prepare_rule_memory();
    return orre_rules_colo_gen4_entry_hazards(battler_address(battler), battler_address(side), operand);
}

int32_t colo_gen4_ohko(void *attacker, void *defender, uint32_t move, uint32_t locked_on) {
    return orre_rules_colo_gen4_ohko(battler_address(attacker), battler_address(defender), move, locked_on);
}

int32_t colo_gen4_compare_speed(void *first, void *second, uint32_t use_priority) {
    return orre_rules_colo_gen4_compare_speed(battler_address(first), battler_address(second), use_priority);
}

void orre_rules_colo_gen4_after_type(uint32_t);
int32_t orre_rules_colo_gen4_future_damage(uint32_t, uint32_t, uint32_t, uint32_t, uint32_t, uint32_t);
int32_t orre_rules_colo_gen4_beat_up(uint32_t, uint32_t, int32_t, uint32_t);
uint32_t orre_rules_colo_gen4_vanished(uint32_t);
uint32_t orre_rules_colo_gen4_metronome(uint32_t);
uint32_t orre_rules_colo_gen4_redirect(uint32_t, uint32_t, uint32_t, uint32_t);
uint32_t orre_rules_colo_gen4_spread_next(uint32_t, uint32_t, uint32_t, uint32_t);

void colo_gen4_after_type(void *move) {
    orre_rules_colo_gen4_after_type(battler_address(move));
}

int32_t colo_gen4_future_damage(void *attacker, void *defender, void *side,
                               uint32_t move, uint32_t power, uint32_t type) {
    return orre_rules_colo_gen4_future_damage(battler_address(attacker), battler_address(defender),
                                             battler_address(side), move, power, type);
}

int32_t colo_gen4_beat_up(void *attacker, void *move, int32_t damage, uint32_t roll) {
    return orre_rules_colo_gen4_beat_up(battler_address(attacker), battler_address(move), damage, roll);
}

uint32_t colo_gen4_vanished(void *battler) {
    return orre_rules_colo_gen4_vanished(battler_address(battler));
}

uint32_t colo_gen4_metronome(void *attacker) {
    return orre_rules_colo_gen4_metronome(battler_address(attacker));
}

void *colo_gen4_redirect(void *attacker, uint32_t move, void *follow, void *target) {
    prepare_rule_memory();
    return guest_battler(orre_rules_colo_gen4_redirect(battler_address(attacker), move,
                                                     battler_address(follow), battler_address(target)));
}

void *colo_gen4_spread_next(void *attacker, void *defender, uint32_t range, uint32_t effect) {
    return guest_battler(orre_rules_colo_gen4_spread_next(battler_address(attacker), battler_address(defender),
                                                        range, effect));
}

int32_t orre_rules_colo_gen4_after_damage(uint32_t, uint32_t);

int32_t colo_gen4_after_damage(void *attacker, void *defender) {
    prepare_rule_memory();
    return orre_rules_colo_gen4_after_damage(battler_address(attacker), battler_address(defender));
}

#define HIT_CALLBACK(name) \
    void orre_rules_##name(uint32_t, uint32_t); \
    void name(void *attacker, void *defender) { \
        prepare_rule_memory(); \
        orre_rules_##name(battler_address(attacker), battler_address(defender)); \
    }
HIT_CALLBACK(colo_gen4_items_on_hit)
HIT_CALLBACK(colo_gen4_after_move_held_items)
HIT_CALLBACK(colo_gen4_destiny_knot)
#undef HIT_CALLBACK

uint32_t wazaCheckDarkWaza(uint16_t);
uint8_t waza_GetZokuseiKindData(uint16_t);
uint8_t zokuseiBiosGetWazaKind(uint16_t);
uint8_t fightOutPokemonIsZokuseiDataId(void *, uint16_t);
uint16_t fightOutPokemonGetTokuseiDataId(void *);
uint8_t fightFloorGetNowTenkouDataId(void *, uint8_t);
uint8_t fightOutPokemonIsJoutaiDataId(void *, uint16_t);
void fightOutPokemonWriteJoutaiDataId(void *, uint16_t, uint32_t);
uint16_t figthOutPokemonGetPokemonDataId(void *);
uint32_t pokemonGetStatus(void *, uint16_t, uint16_t, uint16_t);
void pokemonSetStatus(void *, uint16_t, uint16_t, uint16_t, uint32_t);
uint32_t wazaGetStatus(void *, uint16_t, uint16_t, uint32_t);
uint16_t fightOutPokemonGetSoubiItemDataId(void *);
void *fightOutPokemonGetPokemonPtr(void *);
uint8_t figthOutPokemonGetLevel(void *);
uint16_t fightOutPokemonGetSoubiItemSoubiDataId(void *);
uint32_t figthOutPokemonGetSoubiItemBuff(void *);
uint16_t fightOutPokemonGetZokuseiDataId(void *, uint8_t);
uint8_t fightOutPokemonIsJoutaiNormal(void *);
uint8_t fightOutPokemonBiosGetFightActionFlag(void *);
uint32_t fightFloorSetStatus(void *, uint16_t, uint16_t, uint16_t, uint32_t);
_Bool fightOutPokemonCheckFightOut(void *);
uint16_t fightOutPokemonDoItemSoubi(void *, uint16_t, uint8_t, uint8_t);
uint8_t fightOutPokemonIsUseHensinBuff(void *);
void fightOutPokemonSetHensinPokemonStatusId(void *, uint16_t, uint32_t, uint8_t);
void fightSeq_CallWazaSeq(void *);
void *fightTargetGetPtrAsNowFightType(uint16_t, void *);
uint32_t fightFloorGetStatus(void *, uint16_t, uint16_t, uint16_t);
uint16_t fightOutPokemonGetUseWazaDataId(void *);
void wazaSetStatus(void *, uint16_t, uint16_t, uint32_t, uint32_t);
_Bool fightWazaIsHit(void *);
void *fightFloorGetValidFightSidePtr(void *, uint16_t);
void *fightSideGetValidFightTrainerPtr(void *, uint16_t);
void *fightTrainerGetValidFightOutPokemonPtr(void *, uint16_t);
void fightOutPokemonSetKaisuuJoutaiDataId(void *, uint16_t, uint8_t);
uint8_t fightOutPokemonGetWazaZokuseiDataId(void *);

uint32_t orre_rules_wazaCheckDarkWaza(uint32_t move) { return wazaCheckDarkWaza((uint16_t)move); }
uint8_t orre_rules_waza_GetZokuseiKindData(uint32_t move) { return waza_GetZokuseiKindData((uint16_t)move); }
uint8_t orre_rules_zokuseiBiosGetWazaKind(uint32_t type) { return zokuseiBiosGetWazaKind((uint16_t)type); }

uint8_t orre_rules_fightOutPokemonIsZokuseiDataId(uint32_t address, uint32_t type) {
    return fightOutPokemonIsZokuseiDataId(guest_battler(address), (uint16_t)type);
}

uint16_t orre_rules_fightOutPokemonGetTokuseiDataId(uint32_t address) {
    return fightOutPokemonGetTokuseiDataId(guest_battler(address));
}

int32_t orre_rules_fightFloorGetNowTenkouDataId(uint32_t floor, uint32_t check_ability) {
    return fightFloorGetNowTenkouDataId(guest_battler(floor), (uint8_t)check_ability);
}

uint8_t orre_rules_fightOutPokemonIsJoutaiDataId(uint32_t address, uint32_t condition) {
    return fightOutPokemonIsJoutaiDataId(guest_battler(address), (uint16_t)condition);
}

void orre_rules_fightOutPokemonWriteJoutaiDataId(uint32_t address, uint16_t condition, uint32_t value) {
    fightOutPokemonWriteJoutaiDataId(guest_battler(address), condition, value);
}

uint16_t orre_rules_figthOutPokemonGetPokemonDataId(uint32_t address) {
    return figthOutPokemonGetPokemonDataId(guest_battler(address));
}

uint32_t orre_rules_pokemonGetStatus(uint32_t address, uint32_t id, uint32_t field, uint32_t sub) {
    return pokemonGetStatus(guest_battler(address), (uint16_t)id, (uint16_t)field, (uint16_t)sub);
}

void orre_rules_pokemonSetStatus(uint32_t address, uint32_t id, uint32_t field, uint32_t sub, uint32_t value) {
    pokemonSetStatus(guest_battler(address), (uint16_t)id, (uint16_t)field, (uint16_t)sub, value);
}

uint32_t orre_rules_wazaGetStatus(uint32_t address, uint32_t id, uint32_t field, uint32_t sub) {
    return wazaGetStatus(guest_battler(address), (uint16_t)id, (uint16_t)field, sub);
}

uint16_t orre_rules_fightOutPokemonGetSoubiItemDataId(uint32_t address) {
    return fightOutPokemonGetSoubiItemDataId(guest_battler(address));
}

uint32_t orre_rules_fightOutPokemonGetPokemonPtr(uint32_t address) {
    return battler_address(fightOutPokemonGetPokemonPtr(guest_battler(address)));
}

uint8_t orre_rules_figthOutPokemonGetLevel(uint32_t address) {
    return figthOutPokemonGetLevel(guest_battler(address));
}

uint16_t orre_rules_fightOutPokemonGetSoubiItemSoubiDataId(uint32_t address) {
    return fightOutPokemonGetSoubiItemSoubiDataId(guest_battler(address));
}

uint16_t orre_rules_figthOutPokemonGetSoubiItemBuff(uint32_t address) {
    return (uint16_t)figthOutPokemonGetSoubiItemBuff(guest_battler(address));
}

uint16_t orre_rules_fightOutPokemonGetZokuseiDataId(uint32_t address, uint8_t slot) {
    return fightOutPokemonGetZokuseiDataId(guest_battler(address), slot);
}

uint8_t orre_rules_fightOutPokemonIsJoutaiNormal(uint32_t address) {
    return fightOutPokemonIsJoutaiNormal(guest_battler(address));
}

uint8_t orre_rules_fightOutPokemonBiosGetFightActionFlag(uint32_t address) {
    return fightOutPokemonBiosGetFightActionFlag(guest_battler(address));
}

void orre_rules_fightFloorSetStatus(uint32_t floor, uint32_t id, uint32_t field, uint32_t sub, uint32_t value) {
    (void)fightFloorSetStatus(guest_battler(floor), (uint16_t)id, (uint16_t)field, (uint16_t)sub, value);
}

uint8_t orre_rules_fightOutPokemonCheckFightOut(uint32_t address) {
    return fightOutPokemonCheckFightOut(guest_battler(address));
}

void orre_rules_fightOutPokemonDoItemSoubi(uint32_t address, uint32_t item, uint32_t a, uint32_t b) {
    (void)fightOutPokemonDoItemSoubi(guest_battler(address), (uint16_t)item, (uint8_t)a, (uint8_t)b);
}

uint8_t orre_rules_fightOutPokemonIsUseHensinBuff(uint32_t address) {
    return fightOutPokemonIsUseHensinBuff(guest_battler(address));
}

void orre_rules_fightOutPokemonSetHensinPokemonStatusId(uint32_t address, uint32_t id, uint32_t value, uint32_t flag) {
    fightOutPokemonSetHensinPokemonStatusId(guest_battler(address), (uint16_t)id, value, (uint8_t)flag);
}

void orre_rules_fightSeq_CallWazaSeq(uint32_t script) {
    fightSeq_CallWazaSeq(rule_bytes(script, 1));
}

uint32_t orre_rules_fightTargetGetPtrAsNowFightType(uint32_t kind, uint32_t address) {
    switch (kind) {
    case 2: case 0xe: /* 場に出ているポケモンから所属側または相方を得る。 */
    case 0xc: case 0xd: /* 所属側から場に出ているポケモンを得る。 */
        return battler_address(fightTargetGetPtrAsNowFightType((uint16_t)kind, guest_battler(address)));
    case 0x11: case 0x12: /* 現在の攻撃側と防御側は第2引数を使わない。 */
        if (!address) return battler_address(fightTargetGetPtrAsNowFightType((uint16_t)kind, NULL));
        break;
    }
    abort();
}

uint32_t orre_rules_fightFloorGetStatus(uint32_t floor, uint32_t id, uint32_t field, uint32_t sub) {
    return fightFloorGetStatus(guest_battler(floor), (uint16_t)id, (uint16_t)field, (uint16_t)sub);
}

uint16_t orre_rules_fightOutPokemonGetUseWazaDataId(uint32_t address) {
    return fightOutPokemonGetUseWazaDataId(guest_battler(address));
}

void orre_rules_wazaSetStatus(uint32_t address, uint32_t id, uint32_t field, uint32_t sub, uint32_t value) {
    wazaSetStatus(guest_battler(address), (uint16_t)id, (uint16_t)field, sub, value);
}

uint8_t orre_rules_fightWazaIsHit(uint32_t address) {
    return fightWazaIsHit(guest_battler(address));
}

uint32_t orre_rules_fightFloorGetValidFightSidePtr(uint32_t floor, uint32_t side) {
    return battler_address(fightFloorGetValidFightSidePtr(guest_battler(floor), (uint16_t)side));
}

uint32_t orre_rules_fightSideGetValidFightTrainerPtr(uint32_t side, uint32_t trainer) {
    return battler_address(fightSideGetValidFightTrainerPtr(guest_battler(side), (uint16_t)trainer));
}

uint32_t orre_rules_fightTrainerGetValidFightOutPokemonPtr(uint32_t trainer, uint32_t slot) {
    return battler_address(fightTrainerGetValidFightOutPokemonPtr(guest_battler(trainer), (uint16_t)slot));
}

void orre_rules_fightOutPokemonSetKaisuuJoutaiDataId(uint32_t address, uint16_t condition, uint8_t turns) {
    fightOutPokemonSetKaisuuJoutaiDataId(guest_battler(address), condition, turns);
}

uint8_t orre_rules_fightOutPokemonGetWazaZokuseiDataId(uint32_t address) {
    return fightOutPokemonGetWazaZokuseiDataId(guest_battler(address));
}

#define GAME_BATTLER_CALLBACK(type, name) \
    type name(void *); \
    type orre_rules_##name(uint32_t address) { return name(guest_battler(address)); }
GAME_BATTLER_CALLBACK(uint16_t, fightOutPokemonGetCmpNimblenessWazaDataId)
GAME_BATTLER_CALLBACK(uint32_t, pokemonTokuseiDataBiosGetName)
GAME_BATTLER_CALLBACK(uint32_t, fightOutPokemonGetJoutaiMigawariHp)
GAME_BATTLER_CALLBACK(uint32_t, pokemonGetJoutaiMsgId)
GAME_BATTLER_CALLBACK(uint32_t, fightTrainerGetNamePtr)
#undef GAME_BATTLER_CALLBACK

#define GAME_BATTLER_ACTION(name) \
    void name(void *); \
    void orre_rules_##name(uint32_t address) { name(guest_battler(address)); }
GAME_BATTLER_ACTION(fightOutPokemonInitJoutaiKie)
GAME_BATTLER_ACTION(fightOutPokemonInitJoutaiKeep)
GAME_BATTLER_ACTION(pokemonInitJoutai)
#undef GAME_BATTLER_ACTION

void fightOutPokemonInitJoutaiDataId(void *, uint16_t);
void msgctrlSetValue(uint32_t, uint32_t);
void *GSmsgGetGSchar(uint32_t);
uint32_t pokemonTokuseiDataBiosGetPtr(uint16_t);
uint8_t fightSideIsJoutaiDataId(void *, uint16_t);
uint32_t fightAbicntDoKakeWaru(uint16_t, uint32_t);
uint8_t fightSeqSoubiItemCheckTurn(void *, uint8_t);
void fightSideInitJoutaiDataId(void *, uint16_t);
void fightOutPokemonSetVisibility(void *, uint8_t);
void Sequence_ResetStatus(void *, uint8_t);
void fightWazaSetUseWazaStatus(void *, uint16_t);
void *fightSeqSelectDefensePokemonPtr(void *, uint16_t, uint32_t, void *, uint8_t, uint8_t, int8_t);
_Bool fightTrainerCheckDoFight(void *);
void fightOutPokemonResetSeqStatus(void *, uint16_t);
void *fightFloorGetFightOutPokemonPtrToFightTrainerPtr(void *, void *);
uint32_t fightSeqFightOutPokemonTokuseiCheckWazaHitAfter(void *, void *);
void *fightPokemonGetPokemonPtr(void *);
uint8_t pokemonWazaGetMaxPP(void *, uint16_t);
uint32_t fightOutPokemonGetCountAsJoutaiDataId(void *, uint16_t);

void orre_rules_fightOutPokemonInitJoutaiDataId(uint32_t address, uint16_t condition) {
    fightOutPokemonInitJoutaiDataId(guest_battler(address), condition);
}

void orre_rules_msgctrlSetValue(uint32_t slot, uint32_t value) {
    msgctrlSetValue(slot, value);
}

uint32_t orre_rules_GSmsgGetGSchar(uint32_t key) {
    return battler_address(GSmsgGetGSchar(key));
}

uint32_t orre_rules_pokemonTokuseiDataBiosGetPtr(uint32_t ability) {
    return pokemonTokuseiDataBiosGetPtr((uint16_t)ability);
}

uint8_t orre_rules_fightSideIsJoutaiDataId(uint32_t side, uint32_t condition) {
    return fightSideIsJoutaiDataId(guest_battler(side), (uint16_t)condition);
}

uint32_t orre_rules_fightAbicntDoKakeWaru(uint16_t stage, uint32_t value) {
    return fightAbicntDoKakeWaru(stage, value);
}

uint8_t orre_rules_fightSeqSoubiItemCheckTurn(uint32_t address, uint8_t mode) {
    return fightSeqSoubiItemCheckTurn(guest_battler(address), mode);
}

void orre_rules_fightSideInitJoutaiDataId(uint32_t side, uint32_t condition) {
    fightSideInitJoutaiDataId(guest_battler(side), (uint16_t)condition);
}

void orre_rules_fightOutPokemonSetVisibility(uint32_t address, uint32_t visible) {
    fightOutPokemonSetVisibility(guest_battler(address), (uint8_t)visible);
}

void orre_rules_Sequence_ResetStatus(uint32_t address, uint8_t mode) {
    Sequence_ResetStatus(guest_battler(address), mode);
}

void orre_rules_fightWazaSetUseWazaStatus(uint32_t address, uint32_t move) {
    fightWazaSetUseWazaStatus(guest_battler(address), (uint16_t)move);
}

uint32_t orre_rules_fightSeqSelectDefensePokemonPtr(uint32_t attacker, uint16_t move, uint32_t type,
                                                    uint32_t selected, uint8_t random, uint8_t special,
                                                    int8_t range_override) {
    return battler_address(fightSeqSelectDefensePokemonPtr(guest_battler(attacker), move, type,
                           guest_battler(selected), random, special, range_override));
}

uint8_t orre_rules_fightTrainerCheckDoFight(uint32_t trainer) {
    return fightTrainerCheckDoFight(guest_battler(trainer));
}

void orre_rules_fightOutPokemonResetSeqStatus(uint32_t address, uint32_t value) {
    fightOutPokemonResetSeqStatus(guest_battler(address), (uint16_t)value);
}

uint32_t orre_rules_fightFloorGetFightOutPokemonPtrToFightTrainerPtr(uint32_t floor, uint32_t address) {
    return battler_address(fightFloorGetFightOutPokemonPtrToFightTrainerPtr(guest_battler(floor),
                                                                          guest_battler(address)));
}

uint32_t orre_rules_fightSeqFightOutPokemonTokuseiCheckWazaHitAfter(uint32_t attacker, uint32_t defender) {
    return fightSeqFightOutPokemonTokuseiCheckWazaHitAfter(guest_battler(attacker), guest_battler(defender));
}

uint32_t orre_rules_fightPokemonGetPokemonPtr(uint32_t address) {
    return battler_address(fightPokemonGetPokemonPtr(guest_battler(address)));
}

uint8_t orre_rules_pokemonWazaGetMaxPP(uint32_t address, uint16_t slot) {
    return pokemonWazaGetMaxPP(guest_battler(address), slot);
}

uint32_t orre_rules_fightOutPokemonGetCountAsJoutaiDataId(uint32_t address, uint16_t condition) {
    return fightOutPokemonGetCountAsJoutaiDataId(guest_battler(address), condition);
}

uint8_t fightFloorCheckWriteJoutaiDataId(void *, uint16_t);
int8_t fightFloorGetNowKaisuuJoutaiDataId(void *, uint16_t);
void fightFloorSetNowKaisuuJoutaiDataId(void *, uint16_t, int8_t);
uint8_t fightSideCheckWriteJoutaiDataId(void *, uint16_t);
uint32_t fightSideGetCountAsJoutaiDataId(void *, uint16_t);
uint32_t fightSideGetNowKaisuuJoutaiDataId(void *, uint16_t);
void fightSideSetNowKaisuuJoutaiDataId(void *, uint16_t, uint16_t);
int32_t fightSideGetStatus(void *, uint32_t, uint16_t, uint32_t);
void fightSideSetStatus(void *, uint32_t, uint16_t, uint32_t, uint32_t);
void fightWazaBiosCopy(void *, void *);
void fightWazaInitJoutai(void *);

uint8_t orre_rules_fightFloorCheckWriteJoutaiDataId(uint32_t floor, uint16_t condition) {
    return fightFloorCheckWriteJoutaiDataId(guest_battler(floor), condition);
}

int8_t orre_rules_fightFloorGetNowKaisuuJoutaiDataId(uint32_t floor, uint16_t condition) {
    // 固定版でも -1 を番兵値として扱うため、符号付き8ビットのまま渡す。
    return fightFloorGetNowKaisuuJoutaiDataId(guest_battler(floor), condition);
}

void orre_rules_fightFloorSetNowKaisuuJoutaiDataId(uint32_t floor, uint32_t condition, uint32_t turns) {
    fightFloorSetNowKaisuuJoutaiDataId(guest_battler(floor), (uint16_t)condition, (int8_t)turns);
}

uint8_t orre_rules_fightSideCheckWriteJoutaiDataId(uint32_t side, uint16_t condition) {
    return fightSideCheckWriteJoutaiDataId(guest_battler(side), condition);
}

uint32_t orre_rules_fightSideGetCountAsJoutaiDataId(uint32_t side, uint32_t condition) {
    return fightSideGetCountAsJoutaiDataId(guest_battler(side), (uint16_t)condition);
}

uint32_t orre_rules_fightSideGetNowKaisuuJoutaiDataId(uint32_t side, uint16_t condition) {
    return fightSideGetNowKaisuuJoutaiDataId(guest_battler(side), condition);
}

void orre_rules_fightSideSetNowKaisuuJoutaiDataId(uint32_t side, uint32_t condition, uint32_t turns) {
    fightSideSetNowKaisuuJoutaiDataId(guest_battler(side), (uint16_t)condition, (uint16_t)turns);
}

int32_t orre_rules_fightSideGetStatus(uint32_t side, uint32_t index, uint32_t field, uint32_t param) {
    return fightSideGetStatus(guest_battler(side), index, (uint16_t)field, param);
}

void orre_rules_fightSideSetStatus(uint32_t side, uint32_t index, uint32_t field, uint32_t param, uint32_t value) {
    fightSideSetStatus(guest_battler(side), index, (uint16_t)field, param, value);
}

void orre_rules_fightWazaBiosCopy(uint32_t destination, uint32_t source) {
    fightWazaBiosCopy(guest_battler(destination), guest_battler(source));
}

void orre_rules_fightWazaInitJoutai(uint32_t move) {
    fightWazaInitJoutai(guest_battler(move));
}

uint16_t fightFloorCheckFightOutPokemonPtrAryJoutaiDataId(void *, uint16_t);
uint16_t fightFloorCheckFightOutPokemonPtrAryPokemonTokuseiDataId(void *, uint16_t, uint8_t, void *);
uint16_t fightFloorGetValidFightOutPokemonCount(void *, uint8_t, void *, uint8_t);
void pokemonGetMezamerupower(void *, void *, void *);
_Bool tenkouDataBiosGetSolarFlag(uint16_t);

uint16_t orre_rules_fightFloorCheckFightOutPokemonPtrAryJoutaiDataId(uint32_t floor, uint16_t condition) {
    return fightFloorCheckFightOutPokemonPtrAryJoutaiDataId(guest_battler(floor), condition);
}

uint16_t orre_rules_fightFloorCheckFightOutPokemonPtrAryPokemonTokuseiDataId(uint32_t floor, uint32_t ability,
                                                                          uint32_t mode, uint32_t battler) {
    return fightFloorCheckFightOutPokemonPtrAryPokemonTokuseiDataId(guest_battler(floor), (uint16_t)ability,
                                                                    (uint8_t)mode, guest_battler(battler));
}

uint16_t orre_rules_fightFloorGetValidFightOutPokemonCount(uint32_t floor, uint8_t mode,
                                                          uint32_t battler, uint8_t fight_out) {
    return fightFloorGetValidFightOutPokemonCount(guest_battler(floor), mode, guest_battler(battler), fight_out);
}

void orre_rules_pokemonGetMezamerupower(uint32_t pokemon, uint32_t power, uint32_t type) {
    pokemonGetMezamerupower(guest_battler(pokemon),
                           power ? rule_bytes(power, 2) : NULL,
                           type ? rule_bytes(type, 2) : NULL);
}

uint8_t orre_rules_tenkouDataBiosGetSolarFlag(uint32_t weather) {
    return tenkouDataBiosGetSolarFlag((uint16_t)weather);
}

void *fightOutPokemonGetNicknamePtr(void *);
uint8_t fightOutPokemonGetSex(void *);
uint16_t fightTargetGetTragetPtrToRelativeHostSideFightTargetId(void *, uint16_t);

uint32_t orre_rules_fightOutPokemonGetNicknamePtr(uint32_t battler) {
    return battler_address(fightOutPokemonGetNicknamePtr(guest_battler(battler)));
}

uint8_t orre_rules_fightOutPokemonGetSex(uint32_t battler) {
    return fightOutPokemonGetSex(guest_battler(battler));
}

uint16_t orre_rules_fightTargetGetTragetPtrToRelativeHostSideFightTargetId(uint32_t target, uint32_t type) {
    return fightTargetGetTragetPtrToRelativeHostSideFightTargetId(guest_battler(target), (uint16_t)type);
}

void orre_rules_colo_gen4_cherrim_appear(uint32_t battler);
uint32_t orre_rules_colo_gen4_cherrim_form(uint32_t battler);
uint32_t orre_rules_colo_gen4_form_model(uint32_t battler, uint32_t species, uint32_t model);
int32_t orre_rules_colo_gen4_switch_in(uint32_t battler);

void colo_gen4_cherrim_appear(void *battler) {
    orre_rules_colo_gen4_cherrim_appear(battler_address(battler));
}

uint32_t colo_gen4_cherrim_form(void *battler) {
    return orre_rules_colo_gen4_cherrim_form(battler_address(battler));
}

uint32_t colo_gen4_form_model(void *battler, uint32_t species, uint32_t model) {
    return orre_rules_colo_gen4_form_model(battler_address(battler), species, model);
}

int32_t colo_gen4_switch_in(void *battler) {
    return orre_rules_colo_gen4_switch_in(battler_address(battler));
}

void colo_xd_cherrim_check(void *);
void colo_xd_intimidate(void *);
void fightSeqFightOutPokemonTokuseiCheckAppear(void *);
void fightOutPokemonSetTokuseiDataId(void *, uint16_t);
void fightFloorInitJoutaiDataId(void *, uint16_t);
void fightFloorWriteJoutaiDataId(void *, uint16_t, uint16_t);

void orre_rules_colo_xd_cherrim_check(uint32_t battler) {
    colo_xd_cherrim_check(guest_battler(battler));
}

void orre_rules_colo_xd_intimidate(uint32_t battler) {
    colo_xd_intimidate(guest_battler(battler));
}

void orre_rules_fightSeqFightOutPokemonTokuseiCheckAppear(uint32_t battler) {
    fightSeqFightOutPokemonTokuseiCheckAppear(guest_battler(battler));
}

void orre_rules_fightOutPokemonSetTokuseiDataId(uint32_t battler, uint32_t ability) {
    fightOutPokemonSetTokuseiDataId(guest_battler(battler), (uint16_t)ability);
}

void orre_rules_fightFloorInitJoutaiDataId(uint32_t floor, uint32_t condition) {
    fightFloorInitJoutaiDataId(guest_battler(floor), (uint16_t)condition);
}

void orre_rules_fightFloorWriteJoutaiDataId(uint32_t floor, uint32_t condition, uint32_t value) {
    fightFloorWriteJoutaiDataId(guest_battler(floor), (uint16_t)condition, (uint16_t)value);
}

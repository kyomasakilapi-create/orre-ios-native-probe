"""固定版の世代ルールから、接続済みの呼び出しとその依存だけを取り出す。"""
import re


GEN4_FUNCTIONS = frozenset('''
    colo_gen4_rules colo_gen4_battle_start colo_gen4_switched_in colo_gen4_loafs
    colo_gen4_skips_wonder_guard colo_gen4_thaws colo_gen4_unusable_message
    colo_gen4_rain_dish_later colo_gen4_game_hold colo_gen4_pp_range
    colo_gen4_status_ignores_types colo_gen4_move_unusable
    colo_gen4_magic_guard colo_gen4_type_used colo_gen4_type_ability colo_gen4_item_suppressed
    colo_gen4_yawn_ability colo_gen4_psych_up colo_gen4_weight_power
    colo_gen4_ability colo_gen4_thaws_target colo_gen4_pinch colo_gen4_hp_set colo_gen4_item_move_blocked
    colo_gen4_skill_link colo_gen4_mold_breaker colo_gen4_focus_sash colo_gen4_focus_sash_used
    colo_gen4_choice colo_gen4_berry_hp colo_gen4_type_hit colo_gen4_levitates colo_gen4_result_message
    colo_gen4_effect_ability colo_gen4_special_accuracy
    colo_gen4_accuracy colo_gen4_type
    colo_gen4_ability_row colo_gen4_item_row colo_effect_script
    colo_gen4_move_starts colo_gen4_move_proceeds colo_gen4_substitute_hit colo_gen4_announced
    colo_gen4_after_move_items colo_gen4_move_ends
    colo_gen4_bound colo_gen4_trapped
    colo_gen4_absorb colo_gen4_flinched
    colo_gen4_critical_hit colo_gen4_script_ability colo_gen4_cant_use
    colo_gen4_ingrain colo_gen4_wish colo_gen4_present colo_gen4_leech_seed colo_gen4_weather_script
    colo_ws_extended
    colo_gen4_turn_over colo_gen4_turn_end_sides colo_gen4_turn_end_field colo_gen4_turn_end_trick_room
    colo_gen4_turn_end_battler colo_gen4_condition_started colo_gen4_hail_lasts colo_gen4_turn_hurt
    colo_gen4_entry_hazards colo_gen4_rapid_spin colo_gen4_joutai_written
    colo_gen4_ohko colo_gen4_self_hit colo_gen4_compare_speed
    colo_gen4_cmd05 colo_gen4_after_type colo_gen4_skip_stab colo_gen4_skip_roll
    colo_gen4_crit_check colo_gen4_future_damage colo_gen4_beat_up colo_gen4_vanished
    colo_gen4_redirect colo_gen4_spread_next colo_gen4_metronome
    colo_gen4_after_damage colo_gen4_items_on_hit colo_gen4_after_move_held_items colo_gen4_destiny_knot
    colo_gen4_resist_berry_hit colo_xd_damage_log
    colo_gen4_cherrim_appear colo_gen4_cherrim_form colo_gen4_form_model colo_gen4_switch_in
'''.split())
MECHANICS_FUNCTIONS = frozenset(('colo_move_category', 'colo_mechanics_special_defense'))
RULE_FUNCTIONS = GEN4_FUNCTIONS | MECHANICS_FUNCTIONS

GEN4_POINTER_ARGUMENTS = GEN4_FUNCTIONS & frozenset('''
    colo_gen4_switched_in colo_gen4_loafs colo_gen4_move_unusable colo_gen4_magic_guard
    colo_gen4_type_used colo_gen4_type_ability colo_gen4_item_suppressed colo_gen4_yawn_ability
    colo_gen4_psych_up colo_gen4_weight_power
    colo_gen4_ability colo_gen4_thaws_target colo_gen4_pinch colo_gen4_hp_set colo_gen4_item_move_blocked
    colo_gen4_skill_link colo_gen4_mold_breaker colo_gen4_focus_sash colo_gen4_focus_sash_used
    colo_gen4_choice colo_gen4_berry_hp colo_gen4_type_hit colo_gen4_levitates
    colo_gen4_effect_ability colo_gen4_special_accuracy
    colo_gen4_accuracy colo_gen4_type
    colo_gen4_move_starts colo_gen4_move_proceeds colo_gen4_substitute_hit
    colo_gen4_after_move_items
    colo_gen4_bound colo_gen4_trapped
    colo_gen4_absorb colo_gen4_flinched
    colo_gen4_script_ability colo_gen4_cant_use colo_gen4_ingrain colo_gen4_wish
    colo_gen4_present colo_gen4_leech_seed colo_gen4_weather_script
    colo_gen4_turn_end_battler colo_gen4_condition_started colo_gen4_turn_hurt colo_gen4_entry_hazards
    colo_gen4_rapid_spin colo_gen4_joutai_written colo_gen4_ohko colo_gen4_compare_speed
    colo_gen4_after_type colo_gen4_future_damage colo_gen4_beat_up colo_gen4_vanished
    colo_gen4_redirect colo_gen4_spread_next colo_gen4_metronome
    colo_gen4_after_damage colo_gen4_items_on_hit colo_gen4_after_move_held_items colo_gen4_destiny_knot
    colo_gen4_resist_berry_hit
    colo_gen4_cherrim_appear colo_gen4_cherrim_form colo_gen4_form_model colo_gen4_switch_in
'''.split())
ROW_ADAPTERS = frozenset(('colo_gen4_ability_row', 'colo_gen4_item_row'))
GEN4_ADAPTERS = GEN4_POINTER_ARGUMENTS | ROW_ADAPTERS | {'colo_effect_script', 'colo_gen4_battle_start', 'colo_ws_extended'}
GEN4_CALLBACKS = frozenset('''
    fightOutPokemonGetTokuseiDataId fightFloorGetNowTenkouDataId fightOutPokemonIsJoutaiDataId
    fightOutPokemonWriteJoutaiDataId figthOutPokemonGetPokemonDataId pokemonGetStatus
    pokemonSetStatus wazaGetStatus fightOutPokemonGetSoubiItemDataId
    fightOutPokemonGetPokemonPtr figthOutPokemonGetLevel fightOutPokemonGetSoubiItemSoubiDataId
    figthOutPokemonGetSoubiItemBuff fightOutPokemonGetZokuseiDataId fightOutPokemonIsJoutaiNormal
    fightOutPokemonBiosGetFightActionFlag
    itemDataBiosGetPtr
    fightFloorSetStatus fightOutPokemonCheckFightOut fightOutPokemonDoItemSoubi
    fightOutPokemonIsUseHensinBuff fightOutPokemonSetHensinPokemonStatusId
    fightSeq_CallWazaSeq fightTargetGetPtrAsNowFightType
    fightFloorGetStatus fightOutPokemonGetUseWazaDataId wazaSetStatus fightWazaIsHit
    fightFloorGetValidFightSidePtr fightSideGetValidFightTrainerPtr fightTrainerGetValidFightOutPokemonPtr
    fightOutPokemonSetKaisuuJoutaiDataId
    fightOutPokemonGetWazaZokuseiDataId
    fightOutPokemonGetCmpNimblenessWazaDataId fightOutPokemonInitJoutaiDataId
    msgctrlSetValue GSmsgGetGSchar pokemonTokuseiDataBiosGetName pokemonTokuseiDataBiosGetPtr
    fightSideIsJoutaiDataId fightOutPokemonGetJoutaiMigawariHp fightAbicntDoKakeWaru
    fightSeqSoubiItemCheckTurn fightSideInitJoutaiDataId fightOutPokemonInitJoutaiKie
    fightOutPokemonSetVisibility Sequence_ResetStatus fightOutPokemonInitJoutaiKeep
    fightWazaSetUseWazaStatus fightSeqSelectDefensePokemonPtr fightTrainerCheckDoFight
    pokemonGetJoutaiMsgId pokemonInitJoutai fightOutPokemonResetSeqStatus
    fightFloorGetFightOutPokemonPtrToFightTrainerPtr fightTrainerGetNamePtr
    fightSeqFightOutPokemonTokuseiCheckWazaHitAfter fightPokemonGetPokemonPtr
    pokemonWazaGetMaxPP fightOutPokemonGetCountAsJoutaiDataId
    fightFloorCheckWriteJoutaiDataId fightFloorGetNowKaisuuJoutaiDataId fightFloorSetNowKaisuuJoutaiDataId
    fightSideCheckWriteJoutaiDataId fightSideGetCountAsJoutaiDataId fightSideGetNowKaisuuJoutaiDataId
    fightSideSetNowKaisuuJoutaiDataId fightSideGetStatus fightSideSetStatus fightWazaBiosCopy fightWazaInitJoutai
    fightFloorCheckFightOutPokemonPtrAryJoutaiDataId fightFloorCheckFightOutPokemonPtrAryPokemonTokuseiDataId
    fightFloorGetValidFightOutPokemonCount pokemonGetMezamerupower tenkouDataBiosGetSolarFlag wazaCheckDarkWaza
    fightOutPokemonGetNicknamePtr fightOutPokemonGetSex fightTargetGetTragetPtrToRelativeHostSideFightTargetId
    GSmsgOpen
    colo_xd_cherrim_check colo_xd_intimidate fightOutPokemonSetTokuseiDataId
    fightFloorInitJoutaiDataId fightFloorWriteJoutaiDataId fightSeqFightOutPokemonTokuseiCheckAppear
'''.split())
MECHANICS_CALLBACKS = frozenset(('wazaCheckDarkWaza', 'waza_GetZokuseiKindData', 'zokuseiBiosGetWazaKind',
                                 'fightOutPokemonIsZokuseiDataId'))
GAME_CALLBACKS = GEN4_CALLBACKS | MECHANICS_CALLBACKS | {'HSD_Rand', 'fightOutPokemonIsGcHeroFightOutPokemon', 'pokemon_GetHp'}

FUNCTION = re.compile(r'^define ([^@\n]+)@(\w+)\(', re.M)
EXTERNAL_CALL = re.compile(r'^declare [^@\n]+@([\w.]+)\(', re.M)


def add_memory_reset(text):
    stores = []
    for name in sorted(ROW_ADAPTERS):
        stores.append(cache_reset(text, f'orre_rules_{name}.rows', r'i32 0\b'))
    for name in ('ws_area', 'ws_used', 'hurt_by.saved', 'used_type.out', 'msg_group'):
        stores.append(cache_reset(text, name, r'i32 0\b'))
    stores.append(cache_reset(text, 'pending', r'(?:i1 false|i32 0)\b'))
    for name in ('game_scripts', 'effect_scripts'):
        stores.append(cache_reset(text, name, r'\[\d+ x i32\] zeroinitializer'))
    return text + '\ndefine void @orre_rules_clear_memory() {\n' + ''.join(stores) + '  ret void\n}\n'


def cache_reset(text, name, layout):
    declarations = re.findall(r'^@' + re.escape(name) + r' = internal [^\n]*\bglobal (' + layout + ')', text, re.M)
    if len(declarations) != 1:
        raise ValueError(f'固定版のゲストメモリーのキャッシュが一致しません: {name}')
    return f'  store {declarations[0]}, ptr @{name}, align 4\n'


def select_rules(text, exports):
    definitions = {match[2] for match in FUNCTION.finditer(text)}
    if not exports <= definitions or 'module asm ' in text or '@llvm.used' in text or '@llvm.compiler.used' in text:
        raise ValueError('固定版の戦闘ルールの関数構成が一致しません')

    def restrict(match):
        attributes, name = match.groups()
        if name in exports or attributes.startswith(('internal ', 'private ')):
            return match[0]
        return 'define internal ' + attributes.removeprefix('dso_local ') + '@' + name + '('

    return FUNCTION.sub(restrict, text)


def check_selected_rules(text, exports, imports):
    public = {m[2] for m in FUNCTION.finditer(text) if not m[1].startswith(('internal ', 'private '))}
    external = {n for n in EXTERNAL_CALL.findall(text) if not n.startswith('llvm.')}
    external.update(re.findall(r'^@([\w.]+) = external\b', text, re.M))
    if public != exports or external - imports:
        raise ValueError(f'戦闘ルールの依存が一致しません: 公開差分 {sorted(public ^ exports)}、外部 {sorted(external - imports)}')

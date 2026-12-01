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
    colo_gen4_ability_row colo_gen4_item_row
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
'''.split())
ROW_ADAPTERS = frozenset(('colo_gen4_ability_row', 'colo_gen4_item_row'))
GEN4_ADAPTERS = GEN4_POINTER_ARGUMENTS | ROW_ADAPTERS
GEN4_CALLBACKS = frozenset('''
    fightOutPokemonGetTokuseiDataId fightFloorGetNowTenkouDataId fightOutPokemonIsJoutaiDataId
    fightOutPokemonWriteJoutaiDataId figthOutPokemonGetPokemonDataId pokemonGetStatus
    pokemonSetStatus wazaGetStatus fightOutPokemonGetSoubiItemDataId
    fightOutPokemonGetPokemonPtr figthOutPokemonGetLevel fightOutPokemonGetSoubiItemSoubiDataId
    figthOutPokemonGetSoubiItemBuff fightOutPokemonGetZokuseiDataId fightOutPokemonIsJoutaiNormal
    fightOutPokemonBiosGetFightActionFlag
    itemDataBiosGetPtr
'''.split())
MECHANICS_CALLBACKS = frozenset(('wazaCheckDarkWaza', 'waza_GetZokuseiKindData', 'zokuseiBiosGetWazaKind',
                                 'fightOutPokemonIsZokuseiDataId'))
GAME_CALLBACKS = GEN4_CALLBACKS | MECHANICS_CALLBACKS

FUNCTION = re.compile(r'^define ([^@\n]+)@(\w+)\(', re.M)
EXTERNAL_CALL = re.compile(r'^declare [^@\n]+@([\w.]+)\(', re.M)


def add_row_reset(text):
    stores = []
    for name in sorted(ROW_ADAPTERS):
        cache = f'@orre_rules_{name}.rows'
        declarations = re.findall(r'^' + re.escape(cache) + r' = internal [^\n]*\bglobal i32 0\b', text, re.M)
        if len(declarations) != 1:
            raise ValueError(f'固定版のデータ行キャッシュが一致しません: {name}')
        stores.append(f'  store i32 0, ptr {cache}, align 4\n')
    return text + '\ndefine void @orre_rules_clear_rows() {\n' + ''.join(stores) + '  ret void\n}\n'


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

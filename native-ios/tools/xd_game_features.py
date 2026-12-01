"""固定版のTMメニューと初期経験値の提供元を選ぶ。"""
import hashlib
import json

TM_FUNCTIONS = frozenset('colo_tm_move_names colo_tm_list_name colo_tm_tab colo_xd_starter_exp'.split())
SHADOW_FUNCTIONS = frozenset('''
    colo_xd_shadow_story colo_xd_shadow_side colo_xd_shadow_rare colo_xd_shiny_check
    colo_cheat_always_snag colo_cheat_snag_any
'''.split())
SAVE_STAMP_FUNCTIONS = frozenset(('colo_randomizer_xd_pack', 'colo_randomizer_xd_unpack'))
QUICK_MENU_FUNCTIONS = frozenset('colo_pick_cursor colo_pick_cursor_at colo_pick_stick colo_prompt_sprite colo_quick_moves_vs'.split())
EXP_PANEL_EXPORTS = frozenset('colo_exp_panel_begin colo_exp_panel_note colo_exp_panel_show'.split())
EXP_PANEL_RENAMES = {name: name.replace('colo_', 'orre_rules_', 1) for name in EXP_PANEL_EXPORTS}
FEATURE_FUNCTIONS = TM_FUNCTIONS | SHADOW_FUNCTIONS | SAVE_STAMP_FUNCTIONS | QUICK_MENU_FUNCTIONS
FEATURE_CALLBACKS = frozenset('''
    itemDataBiosGetKind itemDataBiosGetDoc itemDataBiosGetName itemDataBiosGetWazaMachineNo
    itemDataBiosGetWazaIDByWazaMachineNo wazaDataBiosGetPtr wazaDataBiosGetName
    GStextureLoad GSmsgGetRect GSmsgPrint2 menuSubCalcColor winSpriteGetLayerID
    GSresGetResourceAllGroup GSresRegisterResource winSpriteDrawTexture
    pokemonDB_GetGrowDataId pokemonGrowDataBiosGetPtr pokemonGrowDataBiosGetExp
    heroGetStatus darkPokemonGetDarkPokemon darkPokemonBiosGetRnd
    GSinputGetLeftStickXData GSinputGetLeftStickYData menuPlaySe
    fightMainWaitFrame fightPokemonGetNicknamePtr figthPokemonGetLevel figthPokemonGetExp
    fightPokemonGetLevelToExp menuFaceLoadFromID menuFaceSearchEnable menuFaceGetTexID soundOpenPlayME
'''.split())

TM_ADAPTERS = frozenset('''
    itemDataBiosGetKind itemDataBiosGetDoc itemDataBiosGetName itemDataBiosGetWazaMachineNo
    wazaDataBiosGetPtr wazaDataBiosGetName GStextureLoad menuSubCalcColor winSpriteGetLayerID
'''.split())
MENU_ADAPTERS = frozenset('GSresGetResourceAllGroup GSresRegisterResource winSpriteDrawTexture'.split())
STARTER_ADAPTERS = frozenset('pokemonDB_GetGrowDataId pokemonGrowDataBiosGetPtr pokemonGrowDataBiosGetExp'.split())

FEATURE_UNITS = {
    'tmnames.c': (
        {'colo_tm_move_names', 'colo_tm_list_name', 'orre_rules_tm_tab'},
        {'colo_xd_texture_alloc', 'colo_xd_menu_texture', 'getenv', 'strcmp', 'memset', 'GSmsgGetRect', 'GSmsgPrint2',
         'itemDataBiosGetWazaIDByWazaMachineNo', 'orre_rules_online_item_data', 'orre_rules_online_memory',
         'orre_rules_write8', 'orre_rules_write16', 'orre_rules_write32'} |
        {'orre_rules_' + name for name in TM_ADAPTERS},
        {**{name: 'orre_rules_' + name for name in TM_ADAPTERS},
         'itemDataBiosGetPtr': 'orre_rules_online_item_data', 'colo_tm_tab': 'orre_rules_tm_tab'},
    ),
    'xd/menutex.c': (
        {'colo_xd_texture_alloc', 'colo_xd_menu_texture', 'colo_xd_menu_texture_rgba'},
        {'colo_log', 'memset', 'memcpy', '__memcpy_chk', 'orre_rules_low_alloc', 'orre_rules_online_memory',
         'orre_rules_write8', 'orre_rules_write16', 'orre_rules_write32'} |
        {'orre_rules_' + name for name in MENU_ADAPTERS},
        {name: 'orre_rules_' + name for name in MENU_ADAPTERS},
    ),
    'quickmoves.c': (
        (QUICK_MENU_FUNCTIONS - {'colo_prompt_sprite'}) | {'orre_rules_prompt_sprite', 'orre_rules_quick_menu_tick'},
        {'GXPC_ButtonPrompt', 'VIGetRetraceCount', 'colo_log', 'colo_online_pick_cursor', 'colo_xd_texture_alloc',
         'colo_xd_menu_texture_rgba', 'getenv', 'memcpy', '__memcpy_chk', 'menuPlaySe', 'orre_rules_GStextureLoad',
         'orre_rules_stick_x', 'orre_rules_stick_y', 'orre_rules_online_memory', 'orre_rules_read8',
         'orre_rules_read16', 'orre_rules_read32', 'orre_rules_write8', 'orre_rules_write16', 'orre_rules_write32'},
        {'GStextureLoad': 'orre_rules_GStextureLoad', 'colo_prompt_sprite': 'orre_rules_prompt_sprite',
         'GSinputGetLeftStickXData': 'orre_rules_stick_x', 'GSinputGetLeftStickYData': 'orre_rules_stick_y'},
    ),
    'exppanel.c': (
        set(EXP_PANEL_RENAMES.values()),
        {'GXPC_GamePanel', 'GXPC_GamePanelSize', 'GXPC_GamePanelTop', '__assert_rtn', 'colo_log', 'colo_inter_ttf', 'fightMainWaitFrame',
         'free', 'getenv', 'malloc', 'memcpy', 'menuFaceGetTexID', 'menuFaceSearchEnable', 'snprintf',
         'orre_rules_exp_pad_held', 'orre_rules_fightPokemonGetPokemonPtr', 'orre_rules_pokemonGetStatus',
         'orre_rules_GSresGetResourceAllGroup', 'orre_rules_fightPokemonGetNicknamePtr', 'orre_rules_figthPokemonGetLevel',
         'orre_rules_figthPokemonGetExp', 'orre_rules_fightPokemonGetLevelToExp', 'orre_rules_menuFaceLoadFromID',
         'orre_rules_soundOpenPlayME', 'orre_rules_read8', 'orre_rules_read16', 'orre_rules_read32'},
        {**EXP_PANEL_RENAMES, **{name: 'orre_rules_' + name for name in (
            'GSresGetResourceAllGroup', 'fightPokemonGetPokemonPtr', 'pokemonGetStatus', 'fightPokemonGetNicknamePtr',
            'figthPokemonGetLevel', 'figthPokemonGetExp', 'fightPokemonGetLevelToExp', 'menuFaceLoadFromID', 'soundOpenPlayME')}},
    ),
    'starters.c': (
        {'colo_xd_starter_exp'}, {'colo_log', 'getenv'} | {'orre_rules_' + name for name in STARTER_ADAPTERS},
        {name: 'orre_rules_' + name for name in STARTER_ADAPTERS},
    ),
    'xd/player.c': (
        {'colo_xd_player_pack', 'colo_xd_player_unpack'},
        {'memcpy', 'memset', 'orre_rules_online_memory', 'orre_rules_online_savedata_status',
         'orre_rules_read8', 'orre_rules_read32'},
        {'savedataGetStatus': 'orre_rules_online_savedata_status'},
    ),
    'xd/shadowtrade.c': (
        {'orre_rules_shadow_side', 'colo_xd_shadow_story', 'colo_shadowtrade_received',
         'colo_xd_shadow_pack', 'colo_xd_shadow_unpack'},
        {'orre_rules_shadow_side_table', 'orre_rules_darkPokemonGetDarkPokemon', 'orre_rules_read8', 'orre_rules_read32',
         'orre_rules_online_memory', 'memcpy', 'memset'},
        {'colo_xd_shadow_side': 'orre_rules_shadow_side', 'darkPokemonGetDarkPokemon': 'orre_rules_darkPokemonGetDarkPokemon',
         'colo_st_side': 'orre_rules_shadow_side_table'},
    ),
    'xd/cheathooks.c': (
        {'colo_cheat_always_snag', 'colo_cheat_snag_any', 'colo_cheat_battle_damage'},
        {'colo_cheat', 'colo_cheats_logging', 'colo_log', 'orre_rules_cheat_battle_target',
         'orre_rules_fightOutPokemonGetPokemonPtr', 'orre_rules_fightOutPokemonIsGcHeroFightOutPokemon',
         'orre_rules_pokemon_GetHp'},
        {'fightTargetGetPtrAsNowFightType': 'orre_rules_cheat_battle_target',
         **{name: 'orre_rules_' + name for name in ('fightOutPokemonGetPokemonPtr',
                                                   'fightOutPokemonIsGcHeroFightOutPokemon', 'pokemon_GetHp')}},
    ),
    'cheats.c': (
        {'colo_cheat', 'colo_cheats_logging'},
        {'colo_online_enabled', 'colo_log', 'getenv', 'snprintf', 'strtok', 'strchr', 'strcmp', 'strtol', 'atoi'}, {},
    ),
}


def quick_menu_provider(source, output):
    text = source.read_text(encoding='utf-8')
    # 原作の menuDaemon 自体は関数表に残し、その入口から固定版のフレームを進める。
    helper = '\nvoid orre_rules_quick_menu_tick(void) { ++daemon_frames; }'
    point = 'static u32 daemon_frames;'
    if text.count(point) != 1:
        raise ValueError('固定版のメニューフレームの状態が一致しません')
    line = text.index('\n', text.index(point))
    output.write_text(text[:line] + helper + text[line:], encoding='utf-8')
    return output


def exp_panel_provider(source, output):
    text = source.read_text(encoding='utf-8')
    original = 'extern volatile u16 colo_pad_now;'
    if text.count(original) != 1:
        raise ValueError('固定版の経験値パネルのコントローラー読出しが一致しません')
    text = text.replace(original, 'extern u16 orre_rules_exp_pad_held(void);\n'
                                 '#define colo_pad_now orre_rules_exp_pad_held()')
    output.write_text(text, encoding='utf-8')
    return output


def inter_font_provider(font, output):
    # 固定版に同梱された公式Inter 4.1（OFL）を、CIで読み取り専用に埋め込む。
    if hashlib.sha256(font.read_bytes()).hexdigest() != '78a843fade9d4612a5567302fb595b56976eb5fcebf4fea5a5912d638bafcde3':
        raise ValueError('Inter SemiBoldの固定SHA-256が一致しません')
    output.write_text('\n'.join((
        '.section __TEXT,__const', '.p2align 4', '.globl _colo_inter_ttf', '_colo_inter_ttf:',
        '.incbin ' + json.dumps(str(font), ensure_ascii=False), '',
    )), encoding='utf-8')
    return output

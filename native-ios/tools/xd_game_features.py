"""固定版のTMメニューと初期経験値の提供元を選ぶ。"""

FEATURE_FUNCTIONS = frozenset('colo_tm_move_names colo_tm_list_name colo_tm_tab colo_xd_starter_exp'.split())
FEATURE_CALLBACKS = frozenset('''
    itemDataBiosGetKind itemDataBiosGetDoc itemDataBiosGetName itemDataBiosGetWazaMachineNo
    itemDataBiosGetWazaIDByWazaMachineNo wazaDataBiosGetPtr wazaDataBiosGetName
    GStextureLoad GSmsgGetRect GSmsgPrint2 menuSubCalcColor winSpriteGetLayerID
    GSresGetResourceAllGroup GSresRegisterResource winSpriteDrawTexture
    pokemonDB_GetGrowDataId pokemonGrowDataBiosGetPtr pokemonGrowDataBiosGetExp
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
        {'colo_xd_texture_alloc', 'colo_xd_menu_texture'},
        {'colo_log', 'memset', 'memcpy', '__memcpy_chk', 'orre_rules_low_alloc', 'orre_rules_online_memory',
         'orre_rules_write8', 'orre_rules_write16', 'orre_rules_write32'} |
        {'orre_rules_' + name for name in MENU_ADAPTERS},
        {name: 'orre_rules_' + name for name in MENU_ADAPTERS},
    ),
    'starters.c': (
        {'colo_xd_starter_exp'}, {'colo_log', 'getenv'} | {'orre_rules_' + name for name in STARTER_ADAPTERS},
        {name: 'orre_rules_' + name for name in STARTER_ADAPTERS},
    ),
}

"""XDの主人公・対戦トレーナーと日本語等の任意資源を固定版へつなぐ。"""

PLAYER_FUNCTIONS = frozenset('''
    colo_player_object colo_xd_hero_camera_scale colo_xd_player_choose colo_trainer_model colo_trainer_sequence
'''.split())

PLAYER_ADAPTERS = {
    **{name: 'orre_rules_' + name for name in (
        'menuDataBiosGetPtr', 'menuModelLoad', 'menuModelSetMotion', 'menuSeBiosGetPtr', 'menuSeBiosGetSndId',
        'menuSubDrawTile', 'menuSubOpenYesNo', 'windowGetKeyInfo', 'winMsgClose', 'GSmsgOpen')},
    'GSsndPlayNow': 'orre_rules_player_GSsndPlayNow',
    'winMsgOpen': 'orre_rules_player_winMsgOpen',
    'colo_xd_player_choose': 'orre_rules_player_choose',
}
TRAINER_ADAPTERS = {
    'colo_trainer_model': 'orre_rules_trainer_model',
    'colo_trainer_sequence': 'orre_rules_trainer_sequence',
    'Sequence_LoadTrainer': 'orre_rules_Sequence_LoadTrainer',
    'Sequence_SetVisibility': 'orre_rules_Sequence_SetVisibility',
}
PLAYER_CALLBACKS = (PLAYER_ADAPTERS.keys() | TRAINER_ADAPTERS.keys() |
                    {'spriteSetOffset', 'spriteClearEnv', 'spriteSetEnv', 'spriteClearScissor'}) - PLAYER_FUNCTIONS

PLAYER_UNIT = (
    {'colo_xd_player_pack', 'colo_xd_player_unpack', 'colo_xd_player_draw', 'colo_xd_player_created',
     'colo_xd_player_hero', 'colo_xd_player_open', 'colo_xd_player_model', 'colo_player_object',
     'colo_xd_hero_camera_scale', 'orre_rules_player_choose'},
    {'GSthreadSwitch', 'GSmsgGetRect', 'GSmsgPrint2', 'bcmp', 'calloc', 'colo_disc_read', 'colo_disc_rebuild',
     'colo_fst_entry', 'colo_log', 'colo_online_enabled', 'colo_vi_frame_share', 'colo_xd_serve_pkx',
     'fclose', 'fopen', 'fread', 'free', 'fseek', 'ftell', 'getenv', 'malloc', 'realloc', 'memcpy', 'memcmp',
     'memset', '__memcpy_chk', 'snprintf', 'spriteClearEnv', 'spriteClearScissor', 'spriteSetEnv', 'spriteSetOffset',
     'strcasecmp', 'strcmp', 'orre_rules_low_alloc', 'orre_rules_online_memory', 'orre_rules_online_savedata_status',
     'orre_rules_read8', 'orre_rules_read16', 'orre_rules_read32', 'orre_rules_write8', 'orre_rules_write16',
     'orre_rules_write32'} | set(PLAYER_ADAPTERS.values()),
    {**PLAYER_ADAPTERS, 'savedataGetStatus': 'orre_rules_online_savedata_status'},
)

PLAYER_UNITS = {
    'xd/player.c': PLAYER_UNIT,
    'coop.c': (
        {'colo_coop_partner_hero'}, {'colo_log', 'colo_xd_player_hero', 'getenv', 'strcasecmp', 'strcmp', 'strtol', 'atoi'}, {},
    ),
    'language.c': (
        {'colo_language_open', 'colo_language_font_open'},
        {'bcmp', 'calloc', 'colo_disc_overlay', 'colo_disc_read', 'colo_fst_count', 'colo_fst_entry', 'colo_fst_name',
         'colo_log', 'fclose', 'fopen', 'fread', 'free', 'fseek', 'ftell', 'getenv', 'malloc', 'memchr', 'memcpy',
         'memset', '__memcpy_chk', 'memcmp', 'qsort', 'realloc', 'snprintf', 'stat', 'strchr', 'strlen', 'strncmp', 'atoi',
         'strrchr', 'strtol', 'strtoul', 'colo_hdfont_add_bank', 'orre_rules_low_alloc', 'orre_rules_online_memory',
         'orre_rules_read16', 'orre_rules_read32', 'orre_rules_write8', 'orre_rules_write16', 'orre_rules_write32'}, {},
    ),
}


def coop_player_provider(source, output):
    text = source.read_text(encoding='utf-8')
    original = 'extern u32 colo_player_hero(u32 id);\n            hero = colo_player_hero(WES_FIELD) == WES_FIELD ? 3 : 0;'
    if text.count(original) != 1:
        raise ValueError('固定版の協力側の主人公選択が一致しません')
    text = text.replace(original, 'extern int colo_xd_player_hero(void);\n'
                        '            hero = colo_xd_player_hero() == 0 ? 3 : 0;')
    output.write_text(text, encoding='utf-8')
    return output
